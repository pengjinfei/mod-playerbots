/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoRStrategy.h"

#include <algorithm>
#include <utility>

#include "HoRMultipliers.h"
#include "HoRTriggers.h"
#include "Playerbots.h"

void WotlkDungeonHoRStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode("hor wave boss boost",
        { NextAction("heroism", ACTION_RAID + 1), NextAction("bloodlust", ACTION_RAID + 1) }));
    // Above the heals (they cannot land through the plinth anyway), under avoid aoe (ACTION_EMERGENCY).
    triggers.push_back(new TriggerNode("hor wave stack", { NextAction("hor wave stack", ACTION_RAID + 2) }));
    triggers.push_back(new TriggerNode("hor escape keep up",
        { NextAction("hor escape keep up", ACTION_RAID + 4) }));
    triggers.push_back(new TriggerNode("hor escape formation",
        { NextAction("hor escape formation", ACTION_RAID + 3) }));
    // Over the wave stack (62).
    triggers.push_back(new TriggerNode("hor meleed ranged",
        { NextAction("hor ranged to tank", ACTION_RAID + 3.5f) }));
    // Over the melee rotation and reach melee; under the escape's keep up and formation (melee leave those once
    // engaged).
    triggers.push_back(new TriggerNode("hor abomination front",
        { NextAction("hor abomination behind", ACTION_RAID + 2) }));
    triggers.push_back(new TriggerNode("hor tank surrounded",
        { NextAction("hor tank gather", ACTION_RAID + 2) }));
    // Instant, no global cooldown: over the rotation, under the volley interrupt and every move.
    triggers.push_back(new TriggerNode("hor caster unmarked",
        { NextAction("hor mark caster", ACTION_INTERRUPT + 4) }));
    triggers.push_back(new TriggerNode("hor witch doctor volley",
        { NextAction("hor interrupt volley", ACTION_INTERRUPT + 5) }));
}

// Escape walls: a melee whose target has no side out of the abominations' fronts takes one of them from behind instead,
// as players do. Waiting for a side to open up it stood idle some 38 s a run, with a back free 85% of that (hor lpass75).
void WotlkDungeonHoRStrategy::AppendTargetExclusions(GuidSet& exclusions, TargetValueExclusionType type)
{
    Player* bot = botAI->GetBot();
    if (type != TargetValueExclusionType::DpsTarget || !bot->IsInCombat() || PlayerbotAI::IsTank(bot) ||
        PlayerbotAI::IsRanged(bot) || PlayerbotAI::IsHeal(bot))
        return;
    // Given up only after a second without a side: a third of the waits were over by then, and a switch costs the combo
    // points.
    constexpr uint32 GIVE_UP_MS = 1000;
    ObjectGuid const blocked = std::exchange(_blocked, ObjectGuid::Empty);
    HoREscape const escape = GetHoREscape(bot);
    if (!escape.leader)
        return;

    std::vector<Cleave> const cleaves = GetHoRCleaves(bot);
    auto const anyFree = [&](std::vector<Position> const& spots)
    {
        return std::any_of(spots.begin(), spots.end(), [&](Position const& spot)
                           { return !InCleaveJump(cleaves, spot) && InHoRMeleeBounds(escape, cleaves, spot); });
    };
    AiObjectContext* context = botAI->GetAiObjectContext();
    GuidVector const attackers = context->GetValue<GuidVector>("attackers")->Get();
    GuidSet backs;
    for (Cleave const& cleave : cleaves)
        if (std::find(attackers.begin(), attackers.end(), cleave.attacker->GetGUID()) != attackers.end() &&
            anyFree(GetBackSpots(bot, cleave)))
            backs.insert(cleave.attacker->GetGUID());
    if (backs.empty())
        return;

    Unit* current = context->GetValue<Unit*>("current target")->Get();
    bool const safe = !InCleaveJump(cleaves, *bot);
    // Once at a back it stays there: the sides of the others open and close with every step they take.
    bool const atBack = current && safe && backs.count(current->GetGUID()) && bot->IsWithinMeleeRange(current);
    for (ObjectGuid const& guid : attackers)
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || backs.count(guid) || (safe && bot->IsWithinMeleeRange(unit)))
            continue;
        bool const cleaving = std::any_of(cleaves.begin(), cleaves.end(),
                                          [&](Cleave const& cleave) { return cleave.attacker == unit; });
        if (!cleaving && (!InCleaveJump(cleaves, *unit) || (!atBack && anyFree(GetSideSpots(bot, unit)))))
            continue;
        if (unit == current)
        {
            _blocked = guid;
            if (blocked != guid)
                _blockedSince = getMSTime();
            if (getMSTimeDiff(_blockedSince, getMSTime()) < GIVE_UP_MS)
                continue;
            if (!sPlayerbotAIConfig.LogInGroupOnly)
                LOG_DEBUG("playerbots", "hor-melee-retarget bot={} from={} backs={}", bot->GetName(),
                          unit->GetEntry(), backs.size());
        }
        exclusions.insert(guid);
    }
}

void WotlkDungeonHoRStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new HoRHoldHeroismForBossMultiplier(botAI));
    multipliers.push_back(new HoRTankKeepOffRangedMultiplier(botAI));
    multipliers.push_back(new HoRMeleeKeepOutOfCleaveMultiplier(botAI));
    multipliers.push_back(new HoRHoldThreatForTankMultiplier(botAI));
}
