/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoRStrategy.h"
#include "HoRMultipliers.h"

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

void WotlkDungeonHoRStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new HoRHoldHeroismForBossMultiplier(botAI));
    multipliers.push_back(new HoRTankKeepOffRangedMultiplier(botAI));
    multipliers.push_back(new HoRMeleeKeepOutOfCleaveMultiplier(botAI));
    multipliers.push_back(new HoRHoldThreatForTankMultiplier(botAI));
}
