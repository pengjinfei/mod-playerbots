/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "UPStrategy.h"
#include "ChooseTargetActions.h"
#include "UPMultipliers.h"

void WotlkDungeonUPStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    // Skadi the Ruthless
    triggers.push_back(new TriggerNode("skadi landed",
        { NextAction("skadi tank landed", ACTION_RAID + 7) }));
    triggers.push_back(new TriggerNode("skadi tank pull next",
        { NextAction("skadi tank pull next", ACTION_RAID + 1) }));
    triggers.push_back(new TriggerNode("skadi harpoon pickup",
        { NextAction("skadi harpoon pickup", ACTION_RAID + 2) }));
    triggers.push_back(new TriggerNode("skadi harpoon launch",
        { NextAction("skadi harpoon launch", ACTION_RAID + 3) }));
    triggers.push_back(new TriggerNode("svala channeler no cover",
        { NextAction("svala channeler stop", ACTION_RAID + 5) }));
    triggers.push_back(new TriggerNode("svala ritual heal spot",
        { NextAction("svala ritual heal spot", ACTION_RAID + 1) }));
    triggers.push_back(new TriggerNode("skadi hold back",
        { NextAction("skadi hold back", ACTION_RAID + 3) }));
    triggers.push_back(new TriggerNode("skadi tank pack",
        { NextAction("consecration", ACTION_RAID + 2) }));
    triggers.push_back(new TriggerNode("skadi breath side",
        { NextAction("skadi breath side", ACTION_RAID + 6) }));
    triggers.push_back(new TriggerNode("freezing cloud",
        { NextAction("avoid freezing cloud", ACTION_RAID + 5) }));
    triggers.push_back(new TriggerNode("skadi whirlwind",
        { NextAction("avoid skadi whirlwind", ACTION_RAID + 4) }));

    // Bloodthirsty Tundra Wolf
    triggers.push_back(new TriggerNode("wolf fixate",
        { NextAction("wolf fixate stun", ACTION_RAID + 6), NextAction("wolf fixate protect", ACTION_RAID + 5) }));
    triggers.push_back(new TriggerNode("wolf fixate on priest",
        { NextAction("pain suppression", ACTION_RAID + 6) }));
    triggers.push_back(new TriggerNode("wolf fixate on rogue",
        { NextAction("evasion", ACTION_RAID + 5) }));
    triggers.push_back(new TriggerNode("wolf fixate on priest hurt",
        { NextAction("flash heal", ACTION_RAID + 5) }));

    // Ymirjar Berserkers: the shaman's Tremor Totem against Terrify
    triggers.push_back(new TriggerNode("ymirjar berserker tremor",
        { NextAction("tremor totem", ACTION_RAID + 1) }));

    // King Ymiron
    triggers.push_back(new TriggerNode("ymiron bane",
        { NextAction("ymiron bane stop attack", ACTION_RAID + 5) }));
    triggers.push_back(new TriggerNode("ymiron bane step out",
        { NextAction("ymiron bane step out", ACTION_RAID + 4),
          // Cornered between the tank and the wall, a rogue took three reflects in 0.15 s (hfull1115 realm 1).
          // It goes out in most Banes he is in reach of, not only the cornered ones: 90 s cooldown, a Bane every 18 s.
          NextAction("cloak of shadows", ACTION_RAID + 3) }));
}

void WotlkDungeonUPStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new SkadiMultiplier(botAI));
    multipliers.push_back(new SvalaMultiplier(botAI));
    multipliers.push_back(new YmironMultiplier(botAI));
    multipliers.push_back(new BerserkerTremorMultiplier(botAI));
}
