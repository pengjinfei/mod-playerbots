/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "OCMultipliers.h"
#include "ChooseTargetActions.h"
#include "DungeonRunActions.h"
#include "EncounterHelpers.h"
#include "FollowActions.h"
#include "GenericSpellActions.h"
#include "LootAction.h"
#include "MovementActions.h"
#include "OCActions.h"
#include "OCTriggers.h"
#include "Playerbots.h"
#include "ReachTargetActions.h"
#include "ThreatHelpers.h"

float MountingDrakeMultiplier::GetValue(Action* action)
{
    // P.I.T.A bug where the bots will somehow interrupt their item spell use,
    // even though the 0.5 sec cast goes off, it puts the drake essence on 15 sec cd
    // and no drake comes down.
    // It seems like this is due to moving/other actions being processed during the 0.5 secs.
    // If we suppress everything, they seem to mount properly. A bit of a ham-fisted solution but it works
    if (bot->GetMapId() != OCULUS_MAP_ID || bot->GetVehicleBase()) { return 1.0f; }

    Player* master = botAI->GetMaster();
    bool const mounting = master ? master->GetVehicleBase() != nullptr : OccMasterlessWantsDrake(bot);
    if (!mounting) { return 1.0f; }

    if (!dynamic_cast<MountDrakeAction*>(action))
        return 0.0f;

    return 1.0f;
}

float OccFlyingMultiplier::GetValue(Action* action)
{
    if (bot->GetMapId() != OCULUS_MAP_ID || !bot->GetVehicleBase()) { return 1.0f; }

    // Suppresses FollowAction as well as some attack-based movements
    // The leader of a masterless dungeon run flies the route with its advance action.
    if (dynamic_cast<MovementAction*>(action) && !dynamic_cast<OccFlyDrakeAction*>(action) &&
        !dynamic_cast<AvoidPlanarAnomalyAction*>(action) && !dynamic_cast<DungeonRunAdvanceAction*>(action))
        return 0.0f;

    return 1.0f;
}

float UromMultiplier::GetValue(Action* action)
{
    // His corpse lies in his Frostbomb patches: looting walks back in as often as "leave frostbomb" walks out. The
    // patches are gone in a minute.
    if ((dynamic_cast<LootAction*>(action) || dynamic_cast<OpenLootAction*>(action)) && !bot->IsInCombat() &&
        !EncounterHelpers::GetDynamicObjectPositions(bot, 40.0f, SPELL_FROSTBOMB_UROM).empty())
        return 0.0f;
    // Out of a patch before anything is cast: a cast stops the walk out, and "leave frostbomb" is then refused until
    // the stopped walk's time is up. The priest and the shaman stood in them healing for 17 s (lv1 realm 6, hv1
    // realm 5), the others were out in 4 s.
    if (dynamic_cast<CastSpellAction*>(action) && !bot->IsInCombat() && bot->HasAura(SPELL_FROSTBOMB_UROM))
        return 0.0f;

    if (GetPhaseByCurrentPosition(bot) < 3)
    {
        Unit* target = action->GetTarget();
        // The pull still goes out: nothing else engages him there, and the route waits on each platform until he has
        // summoned and gone (oc_urom_smoke2: the leader's pulls were all made useless here).
        if (target && target->GetEntry() == NPC_MAGE_LORD_UROM && action->getName() != "pull action")
            return 0.0f;
    }

    Unit* boss = FindThreatTarget(bot, "mage-lord urom");
    if (!boss) { return 1.0f; }

    // REAL BOSS FIGHT
    if (boss->HasUnitState(UNIT_STATE_CASTING) &&
        boss->FindCurrentSpellBySpellId(SPELL_EMPOWERED_ARCANE_EXPLOSION))
    {
        if (dynamic_cast<MovementAction*>(action) && !dynamic_cast<AvoidArcaneExplosionAction*>(action))
            return 0.0f;
    }

    // Don't bother avoiding Frostbomb for melee
    if (PlayerbotAI::IsMelee(bot))
    {
        if (dynamic_cast<AvoidAoeAction*>(action))
            return 0.0f;
    }

    if (bot->HasAura(SPELL_TIME_BOMB))
    {
        if (dynamic_cast<MovementAction*>(action) && !dynamic_cast<TimeBombSpreadAction*>(action))
            return 0.0f;
    }

    return 1.0f;
}

uint8 UromMultiplier::GetPhaseByCurrentPosition(Unit* unit)
{
    // Distance to return a positive match for spawn platforms, tweak slightly if needed/
    // Make sure this doesn't get too large and reach the central ring as well
    float distance = 60.0f;

    for (uint8 i = 0; i < 3; ++i)
    {
        if (unit->GetDistance(uromCoords[i][0], uromCoords[i][1], uromCoords[i][2]) < distance)
            return i;
    }
    return 3;
}

float EregosMultiplier::GetValue(Action* action)
{
    Unit* boss = FindThreatTarget(bot, "ley-guardian eregos");
    if (!boss) { return 1.0f; }

    if (boss->HasAura(SPELL_PLANAR_SHIFT) && dynamic_cast<OccDrakeAttackAction*>(action))
        return 0.0f;

    // Casting or channeling from a drake stops it; while an anomaly is close, flying away comes first.
    Unit* vehicleBase = bot->GetVehicleBase();
    if (vehicleBase && dynamic_cast<OccDrakeAttackAction*>(action) &&
        vehicleBase->FindNearestCreature(NPC_PLANAR_ANOMALY, PLANAR_ANOMALY_DANGER_RANGE, true))
        return 0.0f;

    return 1.0f;
}
