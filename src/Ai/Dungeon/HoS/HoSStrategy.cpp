/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoSStrategy.h"
#include "HoSMultipliers.h"
#include "HoSTriggers.h"
#include "Playerbots.h"

void WotlkDungeonHoSStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    // Krystallus
    // TODO: I think bots need to dismiss pets on this, or they nuke players they are standing close to
    triggers.push_back(new TriggerNode("ground slam"));
    // Ground Slam knocked the priest below the ledge, out of sight of the tank; spread never climbed back and the
    // tank died unhealed while the priest stood at full mana (run 2523). Walk back into sight between slams.
    triggers.push_back(new TriggerNode("krystallus healer reach tank",
        { NextAction("krystallus healer reach tank", ACTION_RAID + 4) }));

    // Over the spread at rest (ACTION_NORMAL + 1); under it when stoned, where the trigger does not fire anyway.
    triggers.push_back(
        new TriggerNode("krystallus reach healer", { NextAction("krystallus reach healer", ACTION_HIGH + 4) }));

    // Tribunal of Ages
    // Over Lightning Bolt and Lava Burst; each action exists only for its class (shaman, rogue), and only they fire it.
    triggers.push_back(
        new TriggerNode("maiden self heal", { NextAction("lesser healing wave", ACTION_CRITICAL_HEAL + 5) }));
    triggers.push_back(new TriggerNode("maiden self heal", { NextAction("evasion", ACTION_EMERGENCY + 1) }));
    // Over "avoid aoe" (ACTION_EMERGENCY).
    triggers.push_back(
        new TriggerNode("maiden tank shock", { NextAction("maiden tank into storm", ACTION_EMERGENCY + 2) }));
    // Dark Rune Theurgists: off the line of a Forked Lightning being cast. Over the healing and damage rotations.
    triggers.push_back(
        new TriggerNode("theurgist cone", { NextAction("theurgist cone step aside", ACTION_RAID + 3) }));
    triggers.push_back(new TriggerNode("construct short circuit",
                                       { NextAction("construct short circuit step", ACTION_RAID + 3) }));
    triggers.push_back(new TriggerNode("tribunal interrupt stormcaller",
                                       { NextAction("tribunal interrupt stormcaller", ACTION_INTERRUPT + 5) }));
    // Over set behind (ACTION_MOVE + 7), which took the rogue into the storm behind her.
    triggers.push_back(
        new TriggerNode("maiden melee in storm", { NextAction("maiden melee out of storm", ACTION_MOVE + 9) }));
    triggers.push_back(
        new TriggerNode("tribunal switch to protector", {NextAction("tank assist", ACTION_INTERRUPT + 4)}));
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

    triggers.push_back(
        new TriggerNode("tribunal loose wave channel", { NextAction("cancel channel", ACTION_RAID + 3) }));
    // Over "set behind" (ACTION_MOVE + 7), which took the rogue back into the front of the next one.
    triggers.push_back(
        new TriggerNode("tribunal melee front", { NextAction("tribunal melee out of cleave", ACTION_RAID + 2) }));
    triggers.push_back(
        new TriggerNode("tribunal tank anchor", { NextAction("tribunal return to hold", ACTION_MOVE + 6) }));
    // Over damage spells (Flamestrike 23), under a critical heal (30): a healer just past the leash heals first.
    triggers.push_back(
        new TriggerNode("tribunal ranged anchor", { NextAction("tribunal return to hold", ACTION_HIGH + 5) }));
    triggers.push_back(new TriggerNode("tribunal ranged cleave",
                                       { NextAction("tribunal step out of cleave", ACTION_HIGH + 6) }));
    triggers.push_back(
        new TriggerNode("tribunal dark matter", { NextAction("tribunal flee dark matter", ACTION_EMERGENCY + 9) }));

    // Sjonnir The Ironshaper
    triggers.push_back(new TriggerNode("sjonnir lightning shield",
                                       { NextAction("stop for lightning shield", ACTION_EMERGENCY + 2) }));
    triggers.push_back(new TriggerNode("lightning ring",
        { NextAction("avoid lightning ring", ACTION_RAID + 5) }));
}

void WotlkDungeonHoSStrategy::AppendTargetExclusions(GuidSet& exclusions, TargetValueExclusionType type)
{
    // Not a stormcaller up the stairs that this bot may not go for: holding one as its target the tank stood 15 s at
    // the foot hitting nothing while three protectors came down on the others (h20, h25 realm 5). Same for the damage
    // dealers once the tank has touched anything else, so not onto a wave just landing: seven in ten of the rogue's
    // idle ticks (hos hpass72), 23 s of them in the minute of a wipe with four mobs on the tank (realm 2).
    Player* bot = botAI->GetBot();
    bool const tank = PlayerbotAI::IsTank(bot);
    if (type != (tank ? TargetValueExclusionType::TankTarget : TargetValueExclusionType::DpsTarget) ||
        bot->GetMapId() != MAP_HALLS_OF_STONE)
        return;
    Unit* mainTank = botAI->GetAiObjectContext()->GetValue<Unit*>("main tank")->Get();
    GuidSet upStairs;
    bool alternative = tank;
    for (ObjectGuid const& guid : botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get())
        if (Unit* unit = botAI->GetUnit(guid); unit && unit->IsAlive())
        {
            if (HoSTribunal::StormcallerUpStairs(unit, tank ? HoSTribunal::StairsFootForTank(botAI)
                                                            : HoSTribunal::StairsFootForDps(botAI, unit)))
                upStairs.insert(guid);
            else if (!tank)
                alternative = alternative || (mainTank && unit->GetThreatMgr().GetThreat(mainTank) > 0.0f);
        }
    if (alternative)
        exclusions.insert(upStairs.begin(), upStairs.end());
}

void WotlkDungeonHoSStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new KrystallusMultiplier(botAI));
    multipliers.push_back(new TribunalMultiplier(botAI));
    multipliers.push_back(new SjonnirMultiplier(botAI));
    multipliers.push_back(new MaidenMultiplier(botAI));
    multipliers.push_back(new TheurgistMultiplier(botAI));
}
