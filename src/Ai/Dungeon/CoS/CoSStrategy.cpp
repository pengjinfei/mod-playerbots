/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoSStrategy.h"
#include "CoSMultipliers.h"

void WotlkDungeonCoSStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    // Salramm the Fleshcrafter: no spread from his ghouls. Explode Ghoul (52480) is instant and kills a living ghoul,
    // so its damage is done before a corpse is there to step away from; stepping away from every corpse walked the
    // tank, Salramm with it, 150 yd up the street into the Infinite Corruptor and the group died (heroic, run 2551).

    // Chrono-Lord Epoch
    // Not sure if this actually works, I think I've seen him charge melee characters..?
    triggers.push_back(new TriggerNode("epoch ranged",
        { NextAction("epoch stack", ACTION_MOVE + 5) }));
}

void WotlkDungeonCoSStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new EpochMultiplier(botAI));
}
