/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "PartyMemberToHeal.h"
#include "BattlegroundEY.h"
#include "BattlegroundWS.h"
#include "Playerbots.h"
#include "ServerFacade.h"

namespace
{
bool CannotBeHealed(Unit* unit)
{
    return unit && unit->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_HEALING_PCT) <= -100;
}
}  // namespace

class IsTargetOfHealingSpell : public SpellEntryPredicate
{
public:
    bool Check(SpellInfo const* spellInfo) override
    {
        for (uint8 i = 0; i < 3; ++i)
        {
            if (spellInfo->Effects[i].Effect == SPELL_EFFECT_HEAL ||
                spellInfo->Effects[i].Effect == SPELL_EFFECT_HEAL_MAX_HEALTH ||
                spellInfo->Effects[i].Effect == SPELL_EFFECT_HEAL_MECHANICAL)
                return true;
        }

        return false;
    }
};

// A member who takes at least double damage (the Black Knight's Marked For Death, +200%) is as close to death as its
// health divided by that factor: Trial of the Champion toc-1208b lost four ranged to it, each marked, at 56-70% while
// the healer, with mana to spare, shielded members at 64-83%; one bite on the marked is 7-11k of their 17k.
float EffectiveHealthPct(Unit const* unit)
{
    float const health = unit->GetHealthPct();
    if (health >= sPlayerbotAIConfig.AlmostFullHealth)
        return health;
    float const taken =
        unit->GetTotalAuraMultiplierByMiscMask(SPELL_AURA_MOD_DAMAGE_PERCENT_TAKEN, SPELL_SCHOOL_MASK_ALL);
    return taken >= 2.0f ? health / taken : health;
}

namespace
{
// 治疗把自己排在最后是会死的。因格瓦尔 2026-09-15 十场实测：治疗在 50% 血以下停留 **94 秒**，
// 其中只有 **12 秒**收到过任何治疗（含 HoT 跳动）；七次阵亡里，死前 12 秒收到的治疗是 0–4 次。
// 不是没蓝（死时法力 11k/16.7k），是取值层的排序：probeValue = 血量% + 到自己的距离/10，
// 自己的距离项恒为 0，而坦克隔着 25 码也只加 2.5——坦克 46+2.5=48.5 长期以微弱优势压过自己 49+0=49，
// 于是治疗永远是"第二低"，永远轮不到自己。而它唯一的自保动作是 criticalHealth(25%) 的痛苦压制，
// 一记 Dreadful Roar 就是血池的 25–40%，从 49% 直接到死，那条线根本来不及。
//
// 真人治疗的做法是：自己掉到中等血量就先把自己垫起来，除非队友已经危险。这里按同一条规则收口：
// 自己是治疗、血量低于 mediumHealth，且当前选中的目标**并不危险**（高于 lowHealth）时，先治自己。
// 队友一旦低于 lowHealth 就重新压过自己，不会出现"治疗光顾自己让坦克死"的反向问题。
Unit* PreferSelfWhenHealerIsWounded(Player* bot, Unit* target)
{
    if (!PlayerbotAI::IsHeal(bot) || !bot->IsAlive())
        return target;

    if (bot->GetHealthPct() >= sPlayerbotAIConfig.MediumHealth)
        return target;

    if (target && target != bot && EffectiveHealthPct(target) <= sPlayerbotAIConfig.LowHealth)
        return target;

    return bot;
}
}  // namespace

Unit* PartyMemberToHeal::Calculate()
{
    IsTargetOfHealingSpell predicate;

    Group* group = bot->GetGroup();
    Battleground* bg = bot->GetBattleground();
    bool isWarsong = bg && bg->GetBgTypeID(true) == BATTLEGROUND_WS;
    ObjectGuid carrierGuid;
    if (isWarsong && bg->GetStatus() == STATUS_IN_PROGRESS && PlayerbotAI::IsHeal(bot))
        carrierGuid = static_cast<BattlegroundWS*>(bg)->GetFlagPickerGUID(bg->GetOtherTeamId(bot->GetTeamId()));
    if (!group)
        return bot;

    bool isRaid = group->isRaidGroup();
    MinValueCalculator calc(100);
    // When there is no qualified target to heal, then heal the unhealable target anyway. This allows application of
    // shields. To prevent actual heals on the target, use a multiplier in the raid strategy.
    MinValueCalculator lastResort(100);
    auto const probe = [&](float probeValue, Unit* unit)
    {
        if (probeValue >= calc.minValue || !unit->IsInMap(bot))
            return;

        bool const isLastResort = IsLastResort(unit);
        if (isLastResort && (calc.param || probeValue >= lastResort.minValue))
            return;

        if (Check(unit))
            (isLastResort ? lastResort : calc).probe(probeValue, unit);
    };

    // Not when this value would pass the healer over: shielded already, or no healing lands on it.
    auto const preferSelf = [&](Unit* target)
    { return Check(bot) && !IsLastResort(bot) ? PreferSelfWhenHealerIsWounded(bot, target) : target; };

    // If focus heal targets strategy is active, only heal those targets
    if (botAI->HasStrategy("focus heal targets", BOT_STATE_COMBAT))
    {
        std::list<ObjectGuid> const focusHealTargets =
            AI_VALUE(std::list<ObjectGuid>, "focus heal targets");

        for (ObjectGuid const& focusHealTarget : focusHealTargets)
        {
            Player* player = ObjectAccessor::FindPlayer(focusHealTarget);
            if (!player || !player->IsInWorld() || !player->IsAlive() || !player->IsInSameGroupWith(bot))
                continue;

            float health = player->GetHealthPct();
            if (isRaid || health < sPlayerbotAIConfig.MediumHealth ||
                !IsTargetOfSpellCast(player, predicate))
            {
                float probeValue = 100.0f;
                if (player->GetDistance2d(bot) > sPlayerbotAIConfig.HealDistance)
                    probeValue = health + 30.0f;
                else
                    probeValue = health + player->GetDistance2d(bot) / 10.0f;

                probe(probeValue, player);
            }
        }

        return preferSelf(static_cast<Unit*>(calc.param ? calc.param : lastResort.param));
    }

    for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
    {
        Player* player = gref->GetSource();
        if (!player || player->IsGameMaster())
            continue;
        if (player && player->IsAlive())
        {
            float health = EffectiveHealthPct(player);
            if (isRaid || health < sPlayerbotAIConfig.MediumHealth || !IsTargetOfSpellCast(player, predicate))
            {
                float probeValue = 100.0f;
                if (player->GetDistance2d(bot) > sPlayerbotAIConfig.HealDistance)
                {
                    probeValue = health + 30.0f;
                }
                else
                {
                    probeValue = health + player->GetDistance2d(bot) / 10.0f;
                }
                constexpr float carrierPriority = 15.0f;
                if (!carrierGuid.IsEmpty() && player->GetGUID() == carrierGuid &&
                    player->GetHealthPct() < sPlayerbotAIConfig.MediumHealth &&
                    player->GetDistance2d(bot) <= sPlayerbotAIConfig.HealDistance && player->IsInWorld() &&
                    player->GetMap() == bot->GetMap())
                    probeValue -= carrierPriority;
                probe(probeValue, player);
            }
        }

        Pet* pet = player->GetPet();
        if (pet && pet->IsAlive())
        {
            float health = ((Unit*)pet)->GetHealthPct();
            float probeValue = 100.0f;
            if (isRaid || health < sPlayerbotAIConfig.MediumHealth)
                probeValue = health + 30.0f;
            probe(probeValue, pet);
        }
    }
    return preferSelf(static_cast<Unit*>(calc.param ? calc.param : lastResort.param));
}

bool PartyMemberToHeal::IsLastResort(Unit* unit) { return CannotBeHealed(unit); }

bool PartyMemberToHeal::Check(Unit* player)
{
    // return player && player != bot && player->GetMapId() == bot->GetMapId() && player->IsInWorld() &&
    //     ServerFacade::instance().GetDistance2d(bot, player) < (player->IsPlayer() && PlayerbotAI::IsTank((Player*)player) ? 50.0f
    //     : 40.0f);
    return player->GetMapId() == bot->GetMapId() && !player->IsCharmed() &&
           bot->GetDistance2d(player) < sPlayerbotAIConfig.HealDistance * 2 && bot->IsWithinLOSInMap(player);
}

bool PartyMemberToHealNoLos::Check(Unit* player)
{
    // 与基类同一套判据，去掉 IsWithinLOSInMap。距离仍然限制在治疗距离的两倍内。
    return player->GetMapId() == bot->GetMapId() && !player->IsCharmed() &&
           bot->GetDistance2d(player) < sPlayerbotAIConfig.HealDistance * 2;
}

bool PartyMemberToShield::Check(Unit* player)
{
    return PartyMemberToHeal::Check(player) &&
           !botAI->HasAnyAuraOf(player, "weakened soul", "power word: shield", nullptr);
}

bool PartyMemberToShield::IsLastResort(Unit* /*unit*/) { return false; }

Unit* HealerLowMana::Calculate()
{
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;

    MinValueCalculator calc(100);

    for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
    {
        Player* player = gref->GetSource();
        if (!player || player == bot)
            continue;
        if (player->IsGameMaster() || !player->IsAlive())
            continue;
        if (!PlayerbotAI::IsHeal(player))
            continue;

        float mana = player->GetPowerPct(POWER_MANA);
        if (mana < calc.minValue)
            calc.probe(mana, player);
    }

    return (Unit*)calc.param;
}

Unit* PartyMemberToProtect::Calculate()
{
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;

    constexpr float protectHealthPct = 30.0f;
    MinValueCalculator calc(protectHealthPct);

    for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
    {
        Player* player = gref->GetSource();
        if (!player || player == bot)
            continue;
        if (player->IsGameMaster() || !player->IsAlive())
            continue;
        if (player->HasAura(BG_WS_SPELL_WARSONG_FLAG) || player->HasAura(BG_WS_SPELL_SILVERWING_FLAG) ||
            player->HasAura(BG_EY_NETHERSTORM_FLAG_SPELL))
            continue;

        float health = player->GetHealthPct();
        if (health < calc.minValue && player->IsInMap(bot) && !player->getAttackers().empty() &&
            !PlayerbotAI::IsTank(player) && Check(player))
            calc.probe(health, player);
    }

    return static_cast<Unit*>(calc.param);
}
