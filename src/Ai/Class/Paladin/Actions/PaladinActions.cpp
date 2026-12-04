/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "PaladinActions.h"

#include <algorithm>
#include <optional>
#include <string_view>

#include "AiFactory.h"
#include "Creature.h"
#include "Event.h"
#include "GenericBuffUtils.h"
#include "Log.h"
#include "MoveSpline.h"
#include "PaladinGreaterBlessingAction.h"
#include "PaladinHelper.h"
#include "Playerbots.h"
#include "ServerFacade.h"
#include "SharedDefines.h"
#include "Spell.h"
#include "SpellMgr.h"
#include "Timer.h"

bool CastConsecrationAction::isUseful()
{
    if (!CastSpellAction::isUseful())
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(AI_VALUE2(uint32, "spell id", spell));
    if (!spellInfo)
        return false;
    float const radius = spellInfo->Effects[EFFECT_0].CalcRadius(bot);
    if (radius <= 0.0f)
        return false;

    Unit* currentTarget = AI_VALUE(Unit*, "current target");
    auto const canHit = [this, radius, currentTarget](Unit* enemy)
    {
        return enemy && enemy->IsAlive() && bot->IsInMap(enemy) && bot->InSamePhase(enemy) &&
               (enemy == currentTarget || enemy->IsInCombat()) && bot->GetExactDist(enemy) <= radius &&
               bot->IsValidAttackTarget(enemy) && bot->IsWithinLOSInMap(enemy) && CanStartAttack(enemy);
    };
    auto const finish = [this, radius, currentTarget](Unit const* enemy)
    {
        if (ai::paladin::IsTribunalTauntTraceEnabled(bot))
            LOG_TRACE("playerbots.tribunaltaunt",
                      "tribunal-consecration-range app_ms={} instance={} paladin={} useful={} radius={:.3f} "
                      "enemy={} current={} target_value=\"{}\"",
                      getMSTime(), bot->GetInstanceId(), bot->GetGUID().ToString(), enemy != nullptr, radius,
                      enemy ? enemy->GetGUID().ToString() : "none",
                      currentTarget ? currentTarget->GetGUID().ToString() : "none", GetTargetName());
        return enemy != nullptr;
    };

    if (canHit(currentTarget))
        return finish(currentTarget);
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
        if (Unit* enemy = botAI->GetUnit(guid); canHit(enemy))
            return finish(enemy);
    return finish(nullptr);
}

static bool IsBlessingTargetCandidate(Player* bot, Player* player)
{
    if (!player || !player->IsAlive() || player->GetMapId() != bot->GetMapId())
        return false;

    if (player->IsGameMaster())
        return false;

    return bot->GetDistance(player) < sPlayerbotAIConfig.SpellDistance * 2 &&
           bot->IsWithinLOS(player->GetPositionX(), player->GetPositionY(),
                            player->GetPositionZ());
}

static bool HasBlessingAura(
    PlayerbotAI* botAI, Unit* target, std::initializer_list<char const*> auraNames)
{
    for (char const* auraName : auraNames)
    {
        if (botAI->HasAura(auraName, target))
            return true;
    }

    return false;
}

static bool IsGreaterBlessingMode(Player* bot)
{
    return ai::gbless::IsEligibleGroupForAutoBlessings(bot->GetGroup());
}

template <typename Predicate>
static Unit* FindBlessingTarget(
    Player* bot, PlayerbotAI* botAI, Predicate&& predicate)
{
    std::vector<Player*> masters;
    std::vector<Player*> healers;
    std::vector<Player*> tanks;
    std::vector<Player*> others;

    Player* master = botAI->GetMaster();
    auto addPlayer = [&](Player* player)
    {
        if (!IsBlessingTargetCandidate(bot, player))
            return;

        if (player == master)
            masters.push_back(player);
        else if (PlayerbotAI::IsHeal(player))
            healers.push_back(player);
        else if (PlayerbotAI::IsTank(player))
            tanks.push_back(player);
        else
            others.push_back(player);
    };

    if (Group* group = bot->GetGroup())
    {
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            addPlayer(ref->GetSource());
    }
    else
    {
        addPlayer(bot);
    }

    std::vector<std::vector<Player*>*> orderedLists = {
        &masters, &healers, &tanks, &others };
    for (std::vector<Player*>* players : orderedLists)
    {
        for (Player* player : *players)
        {
            if (predicate(player))
                return player;
        }
    }

    return nullptr;
}

static inline bool IsTankRole(Player* player)
{
    if (!player)
        return false;

    if (player->HasTankSpec())
        return true;

    if (PlayerbotAI* otherAI = GET_PLAYERBOT_AI(player))
    {
        if (otherAI->HasStrategy("prot", BOT_STATE_NON_COMBAT) ||
            otherAI->HasStrategy("prot", BOT_STATE_COMBAT)     ||
            otherAI->HasStrategy("tank", BOT_STATE_NON_COMBAT) ||
            otherAI->HasStrategy("tank", BOT_STATE_COMBAT)     ||
            otherAI->HasStrategy("tank face", BOT_STATE_NON_COMBAT) ||
            otherAI->HasStrategy("tank face", BOT_STATE_COMBAT)     ||
            otherAI->HasStrategy("bear", BOT_STATE_NON_COMBAT) ||
            otherAI->HasStrategy("bear", BOT_STATE_COMBAT))
            return true;
    }

    return false;
}

static inline bool IsOnlyPaladinInGroup(Player* bot)
{
    if (!bot)
        return false;

    Group* group = bot->GetGroup();
    if (!group)
        return true;

    uint32 paladins = 0u;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* player = ref->GetSource();
        if (!player || !player->IsInWorld()) continue;
        if (player->getClass() == CLASS_PALADIN) ++paladins;
    }

    return paladins == 1u;
}

inline std::string const GetActualBlessingOfMight(Unit* target)
{
    if (!target->ToPlayer())
        return "blessing of might";

    uint8 tab = AiFactory::GetPlayerSpecTab(target->ToPlayer());
    switch (target->getClass())
    {
        case CLASS_MAGE:
        case CLASS_PRIEST:
        case CLASS_WARLOCK:
            return "blessing of wisdom";
            break;
        case CLASS_SHAMAN:
            if (tab == SHAMAN_TAB_ELEMENTAL || tab == SHAMAN_TAB_RESTORATION)
                return "blessing of wisdom";
            break;
        case CLASS_DRUID:
            if (tab == DRUID_TAB_RESTORATION || tab == DRUID_TAB_BALANCE)
                return "blessing of wisdom";
            break;
        case CLASS_PALADIN:
            if (tab == PALADIN_TAB_HOLY)
                return "blessing of wisdom";
            break;
    }

    return "blessing of might";
}

inline std::string const GetActualBlessingOfWisdom(Unit* target)
{
    if (!target->ToPlayer())
        return "blessing of might";

    uint8 tab = AiFactory::GetPlayerSpecTab(target->ToPlayer());
    switch (target->getClass())
    {
        case CLASS_WARRIOR:
        case CLASS_ROGUE:
        case CLASS_DEATH_KNIGHT:
        case CLASS_HUNTER:
            return "blessing of might";
            break;
        case CLASS_SHAMAN:
            if (tab == SHAMAN_TAB_ENHANCEMENT)
                return "blessing of might";
            break;
        case CLASS_DRUID:
            if (tab == DRUID_TAB_FERAL)
                return "blessing of might";
            break;
        case CLASS_PALADIN:
            if (tab == PALADIN_TAB_PROTECTION || tab == PALADIN_TAB_RETRIBUTION)
                return "blessing of might";
            break;
    }

    return "blessing of wisdom";
}

inline std::string const GetActualBlessingOfSanctuary(Unit* target, Player* bot)
{
    if (!bot->HasSpell(ai::paladin::SPELL_BLESSING_OF_SANCTUARY))
        return "";

    Player* targetPlayer = target->ToPlayer();
    if (!targetPlayer)
        return "";

    if (auto* botAI = GET_PLAYERBOT_AI(bot))
    {
        if (Unit* mainTank =
            botAI->GetAiObjectContext()->GetValue<Unit*>("main tank")->Get())
        {
            if (mainTank == target)
                return "blessing of sanctuary";
        }
    }

    if (targetPlayer->HasTankSpec())
        return "blessing of sanctuary";

    return "";
}

Unit* CastBlessingOfMightOnPartyAction::GetTarget()
{
    if (IsGreaterBlessingMode(bot))
        return nullptr;

    return FindBlessingTarget(bot, botAI, [&](Player* player)
    {
        return !HasBlessingAura(botAI, player,
            { "blessing of might", "greater blessing of might",
              "blessing of wisdom", "greater blessing of wisdom",
              "blessing of sanctuary", "greater blessing of sanctuary" });
    });
}

bool CastBlessingOfMightAction::Execute(Event /*event*/)
{
    Unit* target = GetTarget();
    if (!target)
        return false;

    std::string castName = GetActualBlessingOfMight(target);
    return botAI->CastSpell(castName, target);
}

Value<Unit*>* CastBlessingOfMightOnPartyAction::GetTargetValue()
{
    return context->GetValue<Unit*>(
    "party member without aura",
    "blessing of might,greater blessing of might,blessing of wisdom,"
    "greater blessing of wisdom,blessing of sanctuary,"
    "greater blessing of sanctuary"
    );
}

bool CastBlessingOfMightOnPartyAction::Execute(Event /*event*/)
{
    if (IsGreaterBlessingMode(bot))
        return false;

    Unit* target = GetTarget();
    if (!target)
        return false;

    std::string castName = GetActualBlessingOfMight(target);
    return botAI->CastSpell(castName, target);
}

bool CastBlessingOfWisdomAction::Execute(Event /*event*/)
{
    Unit* target = GetTarget();
    if (!target)
        return false;

    std::string castName = GetActualBlessingOfWisdom(target);
    return botAI->CastSpell(castName, target);
}

Unit* CastBlessingOfWisdomOnPartyAction::GetTarget()
{
    if (IsGreaterBlessingMode(bot))
        return nullptr;

    return FindBlessingTarget(bot, botAI, [&](Player* player)
    {
        if (botAI->HasStrategy("bwisdom", BOT_STATE_NON_COMBAT) && IsTankRole(player))
            return false;

        return !HasBlessingAura(botAI, player,
            { "blessing of might", "greater blessing of might",
              "blessing of wisdom", "greater blessing of wisdom",
              "blessing of sanctuary", "greater blessing of sanctuary" });
    });
}

Value<Unit*>* CastBlessingOfWisdomOnPartyAction::GetTargetValue()
{
    return context->GetValue<Unit*>(
    "party member without aura",
    "blessing of wisdom,greater blessing of wisdom,blessing of might,greater blessing of might,"
    "blessing of sanctuary,greater blessing of sanctuary"
    );
}

bool CastBlessingOfWisdomOnPartyAction::Execute(Event /*event*/)
{
    if (IsGreaterBlessingMode(bot))
        return false;

    Unit* target = GetTarget();
    if (!target)
        return false;

    Player* targetPlayer = target->ToPlayer();

    if (Group* group = bot->GetGroup())
        if (targetPlayer && !group->IsMember(targetPlayer->GetGUID()))
            return false;

    if (botAI->HasStrategy("bwisdom", BOT_STATE_NON_COMBAT) &&
        targetPlayer && IsTankRole(targetPlayer))
        return false;

    std::string castName = GetActualBlessingOfWisdom(target);
    if (castName.empty())
        return false;

    return botAI->CastSpell(castName, target);
}

Value<Unit*>* CastBlessingOfSanctuaryOnPartyAction::GetTargetValue()
{
    return context->GetValue<Unit*>(
        "party member without aura",
        "blessing of sanctuary,greater blessing of sanctuary"
    );
}

bool CastBlessingOfSanctuaryOnPartyAction::Execute(Event /*event*/)
{
    if (IsGreaterBlessingMode(bot))
        return false;

    if (!bot->HasSpell(ai::paladin::SPELL_BLESSING_OF_SANCTUARY))
        return false;

    Unit* target = GetTarget();
    if (!target)
        target = bot;

    Player* targetPlayer = target ? target->ToPlayer() : nullptr;

    const auto HasSanctAura = [&](Unit* unit) -> bool {
        return botAI->HasAura("blessing of sanctuary", unit) ||
               botAI->HasAura("greater blessing of sanctuary", unit);
    };

    if (Group* group = bot->GetGroup())
    {
        if (targetPlayer && !group->IsMember(targetPlayer->GetGUID()))
        {
            target = bot;
            targetPlayer = bot->ToPlayer();
        }
    }

    if (Player* self = bot->ToPlayer())
    {
        bool selfHasSanct = HasSanctAura(self);
        bool needSelf = IsTankRole(self) && !selfHasSanct;

        if (needSelf)
        {
            target = self;
            targetPlayer = self;
        }
    }

    bool targetOk = false;
    if (targetPlayer)
    {
        bool hasSanct = HasSanctAura(targetPlayer);
        targetOk = IsTankRole(targetPlayer) && !hasSanct;
    }

    if (!targetOk)
    {
        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* player = ref->GetSource();
                if (!player) continue;
                if (!player->IsInWorld() || !player->IsAlive()) continue;
                if (!IsTankRole(player)) continue;

                bool hasSanct = HasSanctAura(player);
                if (!hasSanct)
                {
                    target = player;
                    targetPlayer = player;
                    targetOk = true;
                    break;
                }
            }
        }
    }

    if (GetActualBlessingOfSanctuary(target, bot).empty())
    {
        if (targetPlayer)
        {
            if (IsTankRole(targetPlayer))
                return botAI->CastSpell("blessing of sanctuary", target);
            else
                return false;
        }
        else
            return false;
    }

    return botAI->CastSpell("blessing of sanctuary", target);
}

Unit* CastBlessingOfSanctuaryOnPartyAction::GetTarget()
{
    if (IsGreaterBlessingMode(bot))
        return nullptr;

    if (!bot->HasSpell(ai::paladin::SPELL_BLESSING_OF_SANCTUARY))
        return nullptr;

    return FindBlessingTarget(bot, botAI, [&](Player* player)
    {
        return IsTankRole(player) &&
               !HasBlessingAura(botAI, player,
                   { "blessing of sanctuary", "greater blessing of sanctuary" });
    });
}

Value<Unit*>* CastBlessingOfKingsOnPartyAction::GetTargetValue()
{
    return context->GetValue<Unit*>(
        "party member without aura",
        "blessing of kings,greater blessing of kings,"
        "blessing of sanctuary,greater blessing of sanctuary"
    );
}

Unit* CastBlessingOfKingsOnPartyAction::GetTarget()
{
    if (IsGreaterBlessingMode(bot))
        return nullptr;

    const bool hasBwisdom = botAI->HasStrategy("bwisdom", BOT_STATE_NON_COMBAT);
    const bool hasBkings = botAI->HasStrategy("bkings", BOT_STATE_NON_COMBAT);
    const bool onlyPaladinInGroup = IsOnlyPaladinInGroup(bot);

    return FindBlessingTarget(bot, botAI, [&](Player* player)
    {
        const bool isTank = IsTankRole(player);
        const bool hasKingsOrSanct = HasBlessingAura(botAI, player,
            { "blessing of kings", "greater blessing of kings",
              "blessing of sanctuary", "greater blessing of sanctuary" });

        if (hasKingsOrSanct)
            return false;

        if (hasBwisdom)
            return isTank;

        if (hasBkings)
        {
            if (isTank)
                return false;

            if (onlyPaladinInGroup && player == bot)
                return false;
        }

        return true;
    });
}

bool CastBlessingOfKingsOnPartyAction::Execute(Event /*event*/)
{
    if (IsGreaterBlessingMode(bot))
        return false;

    Unit* target = GetTarget();
    if (!target)
        return false;

    Group* group = bot->GetGroup();
    if (!group)
        return false;

    if (botAI->HasStrategy("bkings", BOT_STATE_NON_COMBAT) &&
        IsOnlyPaladinInGroup(bot))
    {
        if (target->GetGUID() == bot->GetGUID())
            return false;
    }

    Player* targetPlayer = target->ToPlayer();
    if (targetPlayer && !group->IsMember(targetPlayer->GetGUID()))
        return false;

    const bool hasBwisdom = botAI->HasStrategy("bwisdom", BOT_STATE_NON_COMBAT);
    const bool hasBkings = botAI->HasStrategy("bkings", BOT_STATE_NON_COMBAT);

    if (hasBwisdom && (!targetPlayer || !IsTankRole(targetPlayer)))
        return false;

    if (targetPlayer)
    {
        const bool isTank = IsTankRole(targetPlayer);
        const bool hasSanctFromMe =
            target->HasAura(ai::paladin::SPELL_BLESSING_OF_SANCTUARY, bot->GetGUID()) ||
            target->HasAura(ai::paladin::SPELL_GREATER_BLESSING_OF_SANCTUARY, bot->GetGUID());
        const bool hasSanctAny =
            botAI->HasAura("blessing of sanctuary", target) ||
            botAI->HasAura("greater blessing of sanctuary", target);

        if (isTank && hasSanctFromMe)
            return false;

        if (hasBkings && isTank && hasSanctAny)
            return false;
    }

    return botAI->CastSpell("blessing of kings", target);
}

bool CastSealSpellAction::isUseful()
{
    return AI_VALUE2(bool, "combat", "self target");
}

Value<Unit*>* CastTurnUndeadAction::GetTargetValue()
{
    return context->GetValue<Unit*>("cc target", getName());
}

Unit* CastHandOfFreedomOnPartyAction::GetTarget()
{
    bool const selfImpaired = botAI->IsMovementImpaired(bot);
    bool const hasSelfHand =
        selfImpaired && ai::paladin::HasAnyPaladinHandFromCaster(bot, bot);

    if (!bot->GetGroup())
    {
        if (selfImpaired && !hasSelfHand)
            return bot;

        return nullptr;
    }

    if (selfImpaired && !hasSelfHand)
        return bot;

    return CastBuffSpellAction::GetTarget();
}

Value<Unit*>* CastHandOfFreedomOnPartyAction::GetTargetValue()
{
    return context->GetValue<Unit*>("party member snared target");
}

bool CastHandOfFreedomOnPartyAction::isUseful()
{
    Unit* target = GetTarget();
    if (!target)
        return false;

    return CastBuffSpellAction::isUseful() &&
           !ai::paladin::HasAnyPaladinHandFromCaster(target, bot);
}

Unit* CastRighteousDefenseAction::GetTarget()
{
    Unit* current_target = AI_VALUE(Unit*, "current target");
    if (!current_target)
        return nullptr;

    return current_target->GetVictim();
}

namespace
{
    // 正义防御 31789 的施法距离
    constexpr float RIGHTEOUS_DEFENSE_RANGE = 30.0f;
    constexpr uint32 NPC_TRIBUNAL_PROTECTOR = 27983;
    constexpr uint32 SPELL_RIGHTEOUS_DEFENSE = 31789;
    constexpr uint32 SPELL_RIGHTEOUS_DEFENSE_EFFECT = 31790;
    constexpr uint32 SPELL_HAND_OF_RECKONING = 62124;
    constexpr uint32 TRIBUNAL_PICKUP_LOOKAHEAD_MS = 500;

    std::optional<Position> PositionAfter(Unit const* unit, int32 windowMs)
    {
        Movement::MoveSpline const& spline = *unit->movespline;
        if (unit->GetTransGUID())
            return std::nullopt;
        if (spline.Finalized())
            return unit->isMoving() ? std::nullopt : std::optional{unit->GetPosition()};
        if (!spline.Initialized() || spline.onTransport || spline.isCyclic() || spline.isFalling() ||
            unit->HasUnitState(UNIT_STATE_NOT_MOVE))
            return std::nullopt;

        Movement::MoveSpline projected = spline;
        projected.updateState(std::min(windowMs, spline.timeElapsed()));
        Movement::Location const point = projected.ComputePosition();
        return Position(point.x, point.y, point.z);
    }

    bool CanTauntApproachingProtector(Player* bot, Unit* guard, Unit* victim, int32 windowMs)
    {
        if (guard->GetEntry() != NPC_TRIBUNAL_PROTECTOR || !guard->isAttackReady() ||
            !guard->HasUnitState(UNIT_STATE_CHASE_MOVE) || guard->movespline->Finalized() ||
            ServerFacade::instance().GetChaseTarget(guard) != victim || !guard->IsInMap(victim) ||
            !guard->InSamePhase(victim) || guard->HasAura(SPELL_RIGHTEOUS_DEFENSE_EFFECT) ||
            guard->HasAura(SPELL_HAND_OF_RECKONING))
            return false;

        auto const guardNext = PositionAfter(guard, windowMs);
        auto const victimNext = PositionAfter(victim, windowMs);
        if (!guardNext || !victimNext)
            return false;

        // shortcut: project the active paths for one decision without predicting replans or movement leeway.
        float const nextDistance = guardNext->GetExactDist(*victimNext);
        if (nextDistance >= guard->GetMeleeRange(victim) || nextDistance >= guard->GetExactDist(victim))
            return false;

        auto const& attackers = victim->getAttackers();
        return attackers.contains(guard) && bot->IsValidAttackTarget(guard) &&
               std::count_if(attackers.begin(), attackers.end(),
                             [bot](Unit const* attacker) { return bot->IsValidAttackTarget(attacker); }) <= 3;
    }

    class RighteousDefenseProbe : public Spell
    {
    public:
        using Spell::Spell;

        SpellCastResult Check(Unit* victim)
        {
            SpellCastTargets targets;
            targets.SetUnitTarget(victim);
            InitExplicitTargets(targets);
            if (m_targets.GetUnitTarget() != victim)
                return SPELL_FAILED_BAD_TARGETS;

            // Run the real validation without prepare(), which schedules and may execute the cast.
            LoadScripts();
            m_powerCost = GetSpellInfo()->CalcPowerCost(GetCaster(), GetSpellSchoolMask(), this);
            return CheckCast(true);
        }
    };

    void TraceRighteousDefensePrehit(Player* bot, Creature* guard, Unit* victim, uint32 traceTime)
    {
        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(SPELL_RIGHTEOUS_DEFENSE);
        if (!spellInfo || bot->m_spellModTakingSpell)
            return;

        auto const& attackers = victim->getAttackers();
        auto const canTaunt = [bot](Unit const* attacker) { return bot->IsValidAttackTarget(attacker); };
        RighteousDefenseProbe probe(bot, spellInfo, TRIGGERED_NONE);
        SpellCastResult const result = probe.Check(victim);
        LOG_TRACE("playerbots.tribunaltaunt",
                  "tribunal-rd-prehit app_ms={} instance={} tank={} guard={} victim={} "
                  "center_dist={:.3f} melee_limit={:.3f} swing_ms={} strict_result={} known={} "
                  "lost_control={} channeling={} cd_ms={} gcd_ms={} effect_candidate={} effect_pool={}",
                  traceTime, bot->GetInstanceId(), bot->GetGUID().GetCounter(), guard->GetGUID().GetCounter(),
                  victim->GetGUID().GetCounter(), guard->GetExactDist(victim),
                  guard->GetMeleeRange(victim) + guard->GetLeewayBonusRange(victim), guard->getAttackTimer(BASE_ATTACK),
                  static_cast<uint32>(result), bot->HasSpell(SPELL_RIGHTEOUS_DEFENSE),
                  bot->HasUnitState(UNIT_STATE_LOST_CONTROL), bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL) != nullptr,
                  bot->GetSpellCooldownDelay(SPELL_RIGHTEOUS_DEFENSE),
                  bot->GetGlobalCooldownMgr().GetGlobalCooldown(spellInfo),
                  attackers.contains(guard) && canTaunt(guard),
                  std::count_if(attackers.begin(), attackers.end(), canTaunt));
    }
}

bool ai::paladin::IsTribunalTauntTraceEnabled(Player* bot)
{
    return bot->GetMapId() == 599 && bot->IsInCombat() &&
           sLog->ShouldLog("playerbots.tribunaltaunt", LOG_LEVEL_TRACE) && PlayerbotAI::IsTank(bot);
}

void ai::paladin::TraceTribunalTauntCast(Player* bot, Unit* target, uint32 spellId, bool possible, uint32 traceTime)
{
    LOG_TRACE("playerbots.tribunaltaunt",
              "tribunal-taunt-cast app_ms={} instance={} tank={} spell={} target={} possible={} "
              "cd_ms={} gcd_ms={} hor_cd_ms={} hor_gcd_ms={}",
              traceTime, bot->GetInstanceId(), bot->GetGUID().GetCounter(), spellId,
              target ? target->GetGUID().GetCounter() : 0, possible, bot->GetSpellCooldownDelay(spellId),
              bot->GetGlobalCooldownMgr().GetGlobalCooldown(sSpellMgr->GetSpellInfo(spellId)),
              bot->GetSpellCooldownDelay(SPELL_HAND_OF_RECKONING),
              bot->GetGlobalCooldownMgr().GetGlobalCooldown(sSpellMgr->GetSpellInfo(SPELL_HAND_OF_RECKONING)));
}

bool CastHandOfReckoningAction::isUseful()
{
    Unit* target = GetTarget();
    return target && target->GetVictim() != bot && CastSpellAction::isUseful();
}

bool CastHandOfReckoningAction::isPossible()
{
    bool const possible = CastSpellAction::isPossible();
    if (ai::paladin::IsTribunalTauntTraceEnabled(bot))
        if (Unit* target = GetTarget(); target && target->GetEntry() == NPC_TRIBUNAL_PROTECTOR)
            ai::paladin::TraceTribunalTauntCast(bot, target, SPELL_HAND_OF_RECKONING, possible, getMSTime());

    return possible;
}

Unit* ai::paladin::SelectMeleeAggroedPartyMember(PlayerbotAI* botAI, uint32 traceTime)
{
    Player* bot = botAI->GetBot();
    if (!bot || !bot->IsInCombat())
        return nullptr;

    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;

    AiObjectContext* context = botAI->GetAiObjectContext();
    Unit* currentTarget = AI_VALUE(Unit*, "current target");

    std::unordered_map<Unit*, uint32> pressure;
    int32 earlyWindowMs = 0;

    auto const reject = [&](Unit* attacker, Unit* victim) -> char const*
    {
        if (!attacker || !attacker->IsAlive())
            return "unavailable";

        // 当前目标掉仇恨由 "lose aggro" → 制裁之手 那条路管，这里不重复占冷却
        if (attacker == currentTarget)
            return "current_target";

        if (!victim || victim == bot || !victim->IsAlive())
            return "no_living_teammate";

        Player* member = victim->ToPlayer();
        if (!member || !group->IsMember(member->GetGUID()))
            return "outside_group";

        // 另一个坦克挨打是分工，不是需要救的队友：天启四骑士副坦每 8 秒嘲讽里文戴尔，主坦防骑约 1 秒后
        // 就对副坦放正义防御把他拽回来（run 1730 连续 5 次），全团因此一起吃两个前排的印记。
        if (PlayerbotAI::IsTank(member))
            return "other_tank";

        if (!attacker->IsWithinMeleeRange(victim) &&
            (!earlyWindowMs || !CanTauntApproachingProtector(bot, attacker, victim, earlyWindowMs)))
            return "outside_melee";

        if (!bot->IsWithinDistInMap(member, RIGHTEOUS_DEFENSE_RANGE))
            return "teammate_range";
        if (!bot->IsWithinLOSInMap(member))
            return "teammate_los";

        return nullptr;
    };

    GuidVector const attackers = AI_VALUE(GuidVector, "attackers");
    GuidVector candidates = attackers;
    // A new Tribunal protector wave picks a teammate before it reaches the tank's attackers list: three of them took
    // the shaman's 16k in two swings while listed as not attacking, Righteous Defense ready (run 2514).
    if (bot->GetMapId() == 599 && PlayerbotAI::IsTank(bot))
    {
        std::list<Creature*> guards;
        bot->GetCreatureListWithEntryInGrid(guards, NPC_TRIBUNAL_PROTECTOR, RIGHTEOUS_DEFENSE_RANGE + 10.0f);
        for (Creature* guard : guards)
            if (guard->IsAlive() && guard->IsInCombat() &&
                std::find(candidates.begin(), candidates.end(), guard->GetGUID()) == candidates.end())
                candidates.push_back(guard->GetGUID());
    }
    auto const countPressure = [&]
    {
        for (ObjectGuid const& guid : candidates)
        {
            Unit* attacker = botAI->GetUnit(guid);
            Unit* victim = attacker ? attacker->GetVictim() : nullptr;
            if (!reject(attacker, victim))
                ++pressure[victim];
        }
    };
    countPressure();
    if (pressure.empty() && !candidates.empty() && bot->GetMapId() == 599 && PlayerbotAI::IsTank(bot))
    {
        earlyWindowMs = static_cast<int32>(std::min(botAI->GetReactDelay(), TRIBUNAL_PICKUP_LOOKAHEAD_MS));
        if (earlyWindowMs)
            countPressure();
    }

    Unit* best = nullptr;
    uint32 bestCount = 0;
    for (auto const& itr : pressure)
    {
        Unit* member = itr.first;
        uint32 count = itr.second;
        if (count > bestCount || (count == bestCount && best && member->GetHealthPct() < best->GetHealthPct()))
        {
            best = member;
            bestCount = count;
        }
    }

    if (traceTime)
    {
        std::list<Creature*> guards;
        bot->GetCreatureListWithEntryInGrid(guards, NPC_TRIBUNAL_PROTECTOR, sPlayerbotAIConfig.SightDistance);
        for (Creature* guard : guards)
        {
            Unit* victim = guard->GetVictim();
            if (!guard->IsAlive() || !victim || !group->IsMember(victim->GetGUID()))
                continue;

            bool const listed = std::find(attackers.begin(), attackers.end(), guard->GetGUID()) != attackers.end();
            char const* reason = reject(guard, victim);
            bool const early = !reason && !guard->IsWithinMeleeRange(victim);
            auto const votes = pressure.find(victim);
            LOG_TRACE("playerbots.tribunaltaunt",
                      "tribunal-taunt-candidate app_ms={} instance={} tank={} guard={} victim={} current={} "
                      "listed={} gate={} pressure={} hp_pct={:.1f} chosen={} chosen_pressure={} chosen_hp_pct={:.1f} "
                      "guard_dist={:.2f} guard_los={} victim_dist={:.2f} victim_los={} rd_aura={} hor_aura={} early={}",
                      traceTime, bot->GetInstanceId(), bot->GetGUID().GetCounter(), guard->GetGUID().GetCounter(),
                      victim->GetGUID().GetCounter(), currentTarget ? currentTarget->GetGUID().GetCounter() : 0, listed,
                      reason ? reason : "eligible", votes == pressure.end() ? 0 : votes->second, victim->GetHealthPct(),
                      best ? best->GetGUID().GetCounter() : 0, bestCount, best ? best->GetHealthPct() : 0.0f,
                      bot->GetDistance(guard), bot->IsWithinLOSInMap(guard), bot->GetDistance(victim),
                      bot->IsWithinLOSInMap(victim), guard->HasAura(SPELL_RIGHTEOUS_DEFENSE_EFFECT, bot->GetGUID()),
                      guard->HasAura(SPELL_HAND_OF_RECKONING, bot->GetGUID()), early);
            if (early || (reason && std::string_view(reason) == "outside_melee"))
                TraceRighteousDefensePrehit(bot, guard, victim, traceTime);
        }
    }

    return best;
}

Unit* CastRighteousDefenseOnPartyAction::GetTarget()
{
    return ai::paladin::SelectMeleeAggroedPartyMember(botAI);
}

bool CastRighteousDefenseOnPartyAction::isUseful()
{
    return GetTarget() && CastSpellAction::isUseful();
}

bool CastDivineSacrificeAction::isUseful()
{
    return GetTarget() && (GetTarget() != nullptr) && CastSpellAction::isUseful() &&
           !botAI->HasAura("divine guardian", GetTarget(), false, false, -1, true);
}

bool CastCancelDivineSacrificeAction::Execute(Event /*event*/)
{
    botAI->RemoveAura("divine sacrifice");
    return true;
}

bool CastCancelDivineSacrificeAction::isUseful()
{
    return botAI->HasAura("divine sacrifice", GetTarget(), false, true, -1, true);
}
