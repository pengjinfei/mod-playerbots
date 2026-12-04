/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoSStrategy.h"
#include "HoSMultipliers.h"

void WotlkDungeonHoSStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    // Maiden of Grief
    // TODO: Jump into damage during shock of sorrow?

    // Krystallus
    // TODO: I think bots need to dismiss pets on this, or they nuke players they are standing close to
    triggers.push_back(new TriggerNode("ground slam"));
    // Ground Slam knocked the priest below the ledge, out of sight of the tank; spread never climbed back and the
    // tank died unhealed while the priest stood at full mana (run 2523). Walk back into sight between slams.
    triggers.push_back(new TriggerNode("krystallus healer reach tank",
        { NextAction("krystallus healer reach tank", ACTION_RAID + 4) }));

    // Tribunal of Ages
    triggers.push_back(new TriggerNode("tribunal pickup protector", {NextAction("tribunal pickup protector", 54.0f)}));

    triggers.push_back(new TriggerNode("tribunal healer avoid smash", {NextAction("flee", ACTION_MOVE + 9)}));

    // Keep the heal approach available when dropping a DPS target leaves the healer in the non-combat engine.
    triggers.push_back(
        new TriggerNode("tribunal healer reach tank", {NextAction("reach party member to heal", ACTION_RAID + 4)}));

    // Ranged DPS whose attacker list was emptied by LOS filtering walks back toward
    // the main tank; it does not pick a target or change threat.
    triggers.push_back(new TriggerNode("tribunal ranged los regain",
        { NextAction("tribunal ranged los regain", ACTION_RAID + 4) }));

    // Telemetry only (never active): ranged DPS target/LOS sample once per second.
    triggers.push_back(new TriggerNode("tribunal ranged idle probe",
        { NextAction("tribunal flee searing gaze", ACTION_EMERGENCY + 10) }));

    // Searing Gaze creates a short-lived ground trigger at a selected player's
    // position. Leave it rather than changing targets or tank threat.
    triggers.push_back(new TriggerNode("tribunal searing gaze",
        { NextAction("tribunal flee searing gaze", ACTION_EMERGENCY + 10) }));

    // Sjonnir The Ironshaper
    // Possibly tank in place in the middle of the room, assign a dps to adds?
    triggers.push_back(new TriggerNode("lightning ring",
        { NextAction("avoid lightning ring", ACTION_RAID + 5) }));
}

void WotlkDungeonHoSStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new KrystallusMultiplier(botAI));
    multipliers.push_back(new TribunalMultiplier(botAI));
    multipliers.push_back(new SjonnirMultiplier(botAI));
}
