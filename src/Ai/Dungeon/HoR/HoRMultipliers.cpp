/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoRMultipliers.h"
#include "HoRTriggers.h"
#include "Playerbots.h"
#include "Group.h"
#include <unordered_set>

float HoRHoldHeroismForBossMultiplier::GetValue(Action* action)
{
    std::string const name = action->getName();
    if (name != "heroism" && name != "bloodlust")
        return 1.0f;

    if (!bot->IsInCombat())
        return 1.0f;

    // Falric runs 4 waves of spirits (~230 s) before he engages: Heroism cast on the first wave was gone by
    // then, and the wipes ended with him at 0-2% under Hopelessness.
    return GetHoRWaveBossState(bot) == HoRWaveBossState::Waiting ? 0.0f : 1.0f;
}

float HoRTankKeepOffRangedMultiplier::GetValue(Action* action)
{
    if (action->getName() != "reach melee" || !PlayerbotAI::IsTank(bot) || !bot->IsInCombat())
        return 1.0f;

    Group* group = bot->GetGroup();
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!group || !target || !GetHoREscape(bot).leader || !HoRWallSummonsEngaged(bot))
        return 1.0f;

    // Taunts and ranged pulls bring it over instead.
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (member && member != bot && member->IsAlive() &&
            (PlayerbotAI::IsRanged(member) || PlayerbotAI::IsHeal(member)) &&
            member->GetExactDist2d(target) < HOR_CLEAVE_JUMP_CLEAR)
            return 0.0f;
    }
    return 1.0f;
}

float HoRHoldThreatForTankMultiplier::GetValue(Action* action)
{
    static std::unordered_set<std::string> const areaSpells = {
        "blizzard", "flamestrike", "living bomb", "living bomb on attacker", "blast wave", "dragon's breath",
        "arcane explosion", "cone of cold", "chain lightning", "thunderstorm", "fire nova", "fan of knives"};
    static std::unordered_set<std::string> const interrupts = {
        "wind shear", "kick", "counterspell", "hor interrupt volley"};
    if (PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot) || !bot->IsInCombat())
        return 1.0f;
    bool const area = areaSpells.count(action->getName());
    if (!area && (action->getThreatType() != Action::ActionThreatType::Single || interrupts.count(action->getName())))
        return 1.0f;
    std::vector<uint32> entries;
    if (GetHoREscape(bot).leader)
        entries = { NPC_RISEN_WITCH_DOCTOR, NPC_LUMBERING_ABOMINATION, NPC_RAGING_GHOUL };
    else if (GetHoRWaveBossState(bot) != HoRWaveBossState::None)
        entries = { NPC_WAVE_MAGE, NPC_WAVE_FOOTMAN, NPC_WAVE_PRIEST, NPC_WAVE_RIFLEMAN, NPC_WAVE_MERCENARY };
    else
        return 1.0f;

    Player* tank = nullptr;
    if (Group* group = bot->GetGroup())
        for (GroupReference* ref = group->GetFirstMember(); ref && !tank; ref = ref->next())
            if (Player* member = ref->GetSource(); member && member->IsAlive() && PlayerbotAI::IsTank(member))
                tank = member;
    if (!tank)
        return 1.0f;

    // An area spell needs room for all of itself: checked as it starts, one Flamestrike from nothing or one Blizzard
    // channel from 75% of the tank's threat took two footmen off him (hor ai219 realm 4).
    float const room = area ? HOR_AREA_THREAT_ROOM : 0.0f;
    auto const pulling = [&](Unit const* add)
    { return add->GetThreatMgr().GetThreat(bot) + room >= 0.8f * add->GetThreatMgr().GetThreat(tank); };
    if (!area)
    {
        Unit* target = AI_VALUE(Unit*, "current target");
        Group* group = bot->GetGroup();
        if (!target || !target->IsInCombat() || (group && group->GetTargetIcon(7) == target->GetGUID()) ||
            std::find(entries.begin(), entries.end(), target->GetEntry()) == entries.end())
            return 1.0f;
        return pulling(target) ? 0.0f : 1.0f;
    }

    for (uint32 entry : entries)
    {
        std::list<Creature*> adds;
        bot->GetCreatureListWithEntryInGrid(adds, entry, 40.0f);
        for (Creature* add : adds)
            // Wave spirits stand immune to players in the hall until their wave.
            if (add->IsAlive() && add->IsInCombat() && !add->IsImmuneToPC() && pulling(add))
                return 0.0f;
    }
    return 1.0f;
}

float HoRMeleeKeepOutOfCleaveMultiplier::GetValue(Action* action)
{
    if (action->getName() != "reach melee" || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsRanged(bot) ||
        PlayerbotAI::IsHeal(bot) || !bot->IsInCombat())
        return 1.0f;

    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target || !GetHoREscape(bot).leader || !HoRWallSummonsEngaged(bot))
        return 1.0f;

    // An abomination on somebody else: "hor abomination behind" walks to its back, round the fronts.
    std::vector<HoRCleave> const cleaves = GetHoRCleaves(bot);
    for (HoRCleave const& cleave : cleaves)
        if (cleave.abomination == target)
            return 0.0f;
    return HoRInCleaveJump(cleaves, *target) ? 0.0f : 1.0f;
}
