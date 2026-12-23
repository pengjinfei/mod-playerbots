/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HealthTriggers.h"
#include "PartyMemberToHeal.h"
#include "Playerbots.h"
#include "SpellInfo.h"
#include "SpellMgr.h"

bool HealthInRangeTrigger::IsActive()
{
    return ValueInRangeTrigger::IsActive() && !AI_VALUE2(bool, "dead", GetTargetName());
}

float HealthInRangeTrigger::GetValue() { return AI_VALUE2(uint8, "health", GetTargetName()); }

// The member chosen by effective health is also judged by it: a marked member at 56% is one bite from death.
float PartyMemberLowHealthTrigger::GetValue()
{
    Unit* target = GetTarget();
    return target ? EffectiveHealthPct(target) : HealthInRangeTrigger::GetValue();
}

namespace
{
    // 队里的治疗蓝低于此值（或已阵亡）才接手，别抢正常治疗的活
    constexpr uint8 kOffhealHealerManaPct = 20;
    // 目标血量低于此值才值得花一发治疗
    constexpr uint8 kOffhealTargetHealthPct = 65;
    // 自己蓝低于此值就别补，留给输出
    constexpr uint8 kOffhealSelfManaPct = 25;
}

std::string const OffhealSpellName(Player* bot)
{
    switch (bot->getClass())
    {
        case CLASS_SHAMAN:  return "healing wave";    // 每点法力治疗量最高
        case CLASS_PALADIN: return "holy light";
        case CLASS_DRUID:   return "healing touch";
        case CLASS_PRIEST:  return "greater heal";
        default:            return "";
    }
}

bool PartyNeedsOffhealTrigger::IsActive()
{
    if (!bot->IsAlive() || !bot->IsInCombat())
        return false;

    // 治疗自己不需要这条；坦克跑去补治疗等于丢仇恨。
    if (PlayerbotAI::IsHeal(bot) || PlayerbotAI::IsTank(bot))
        return false;

    std::string const spell = OffhealSpellName(bot);
    if (spell.empty())
        return false;

    if (AI_VALUE2(uint8, "mana", "self target") < kOffhealSelfManaPct)
        return false;

    Group* group = bot->GetGroup();
    if (!group)
        return false;

    // 队里还有能打的治疗就不接手（阵亡或没蓝都算"不能打"）；本来就没有治疗的队伍不算补位
    bool healerDown = false;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == bot || !PlayerbotAI::IsHeal(member))
            continue;

        if (member->IsAlive() && member->GetPowerPct(POWER_MANA) >= kOffhealHealerManaPct)
            return false;
        healerDown = true;
    }
    if (!healerDown)
        return false;

    Unit* target = AI_VALUE(Unit*, "party member to heal");
    // shortcut: a pet picked over a hurt player means no offheal, give this trigger its own target if groups have pets.
    if (!target || !target->IsPlayer() || !target->IsAlive() || target->GetHealthPct() > kOffhealTargetHealthPct)
        return false;

    // CanCastSpell lets a wrong form and a target out of range pass, and the cast then stops the bot's walk for nothing.
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(AI_VALUE2(uint32, "spell id", spell));
    return spellInfo && spellInfo->CheckShapeshift(bot->GetShapeshiftForm()) == SPELL_CAST_OK &&
           bot->IsWithinCombatRange(target, spellInfo->GetMaxRange(true)) && botAI->CanCastSpell(spell, target);
}

bool PartyMemberDeadTrigger::IsActive() { return GetTarget(); }

bool CombatPartyMemberDeadTrigger::IsActive() { return GetTarget(); }

bool DeadTrigger::IsActive() { return AI_VALUE2(bool, "dead", GetTargetName()); }

bool AoeHealTrigger::IsActive() { return AI_VALUE2(uint8, "aoe heal", type) >= count; }

bool HealerLowManaTrigger::IsActive()
{
    Unit* target = GetTarget();
    if (!target)
        return false;

    return target->GetPowerPct(POWER_MANA) < sPlayerbotAIConfig.LowMana;
}

bool AoeInGroupTrigger::IsActive()
{
    int32 member = botAI->GetNearGroupMemberCount();
    if (member < 5)
        return false;
    int threshold = member * 0.5;
    if (member <= 5)
        threshold = 3;
    else if (member <= 10)
        threshold = std::min(threshold, 5);
    else if (member <= 25)
        threshold = std::min(threshold, 10);
    else
        threshold = std::min(threshold, 15);

    return AI_VALUE2(uint8, "aoe heal", type) >= threshold;
}

bool LowHealthAttackedTrigger::IsActive() { return LowHealthTrigger::IsActive() && !bot->getAttackers().empty(); }
