/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoLStrategy.h"
#include "HoLMultipliers.h"

void WotlkDungeonHoLStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    // General Bjarngrim
    triggers.push_back(new TriggerNode("stormforged lieutenant",
        { NextAction("bjarngrim target", ACTION_RAID + 5) }));
    triggers.push_back(new TriggerNode("whirlwind",
        { NextAction("avoid whirlwind", ACTION_RAID + 4) }));

    triggers.push_back(new TriggerNode("slag pit catch up", {NextAction("slag pit catch up", ACTION_HIGH + 1)}));

    triggers.push_back(new TriggerNode(
        "slag burst", {NextAction("feint", ACTION_EMERGENCY + 1), NextAction("slag retreat", ACTION_MOVE + 8)}));
    triggers.push_back(new TriggerNode("steam flank", {NextAction("steam flank", ACTION_MOVE + 8)}));

    // Volkhan
    triggers.push_back(new TriggerNode("volkhan",
        { NextAction("volkhan target", ACTION_RAID + 5) }));

    // Ionar
    triggers.push_back(new TriggerNode("ionar disperse",
        { NextAction("disperse position", ACTION_MOVE + 5) }));
    triggers.push_back(new TriggerNode("ionar tank aggro",
        { NextAction("ionar tank position", ACTION_MOVE + 4) }));
    triggers.push_back(new TriggerNode("static overload",
        { NextAction("static overload spread", ACTION_MOVE + 3) }));
    triggers.push_back(new TriggerNode("ball lightning",
        { NextAction("ball lightning spread", ACTION_MOVE + 2) }));

    // Hall of the Watchers
    triggers.push_back(new TriggerNode("siegebreaker tremor totem",
        { NextAction("siegebreaker tremor totem", ACTION_HIGH + 5) }));

    // Loken
    triggers.push_back(new TriggerNode("lightning nova",
        { NextAction("avoid lightning nova", ACTION_MOVE + 5) }));
    triggers.push_back(new TriggerNode("loken ranged",
        { NextAction("loken stack", ACTION_MOVE + 4) }));
}

void WotlkDungeonHoLStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new BjarngrimMultiplier(botAI));
    multipliers.push_back(new VolkhanMultiplier(botAI));
    multipliers.push_back(new IonarMultiplier(botAI));
    multipliers.push_back(new LokenMultiplier(botAI));
    multipliers.push_back(new HoLMeleeApproachMultiplier(botAI));
    multipliers.push_back(new HoLThreatMultiplier(botAI));
    multipliers.push_back(new SiegebreakerTremorTotemMultiplier(botAI));
}
