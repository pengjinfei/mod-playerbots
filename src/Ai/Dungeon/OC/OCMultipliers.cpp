/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "OCMultipliers.h"

#include "CheckMountStateAction.h"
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
#include "SpellMgr.h"
#include "ThreatHelpers.h"
#include "UseItemAction.h"

// The bridge from the entrance to Drakos's platform has no floor in the server's data: the group is charged over it
// (route item "cross"), and one that stops on it stands in the air, held up by the gravity check, until it is sent on.
static bool OnEntranceBridge(Player const* bot)
{
    float const ax = 1042.7f, ay = 994.1f, dx = 977.0f - ax, dy = 1030.0f - ay;
    float const t = ((bot->GetPositionX() - ax) * dx + (bot->GetPositionY() - ay) * dy) / (dx * dx + dy * dy);
    return t > 0.03f && t < 0.97f && std::fabs(bot->GetPositionZ() - 360.6f) < 6.0f &&
           bot->GetExactDist2d(ax + t * dx, ay + t * dy) < 6.0f;
}

float MountingDrakeMultiplier::GetValue(Action* action)
{
    // Nothing that stops the run over the entrance bridge: the mage stopped 9 yd out to conjure water and fell
    // (heroic-unified-2026-12-16 hx1 realm 4; 1 of 6 runs with the bridge as a crossing).
    if (bot->GetMapId() == OCULUS_MAP_ID && !bot->GetVehicleBase() &&
        (dynamic_cast<CastSpellAction*>(action) || dynamic_cast<UseItemAction*>(action)) && OnEntranceBridge(bot))
        return 0.0f;

    // P.I.T.A bug where the bots will somehow interrupt their item spell use,
    // even though the 0.5 sec cast goes off, it puts the drake essence on 15 sec cd
    // and no drake comes down.
    // It seems like this is due to moving/other actions being processed during the 0.5 secs.
    // If we suppress everything, they seem to mount properly. A bit of a ham-fisted solution but it works
    if (bot->GetMapId() != OCULUS_MAP_ID || bot->GetVehicleBase()) { return 1.0f; }

    if (!OccWantsDrake(botAI))
        return 1.0f;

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
    if (!bot->IsInCombat() && !bot->GetVehicleBase())
    {
        // Following the tank across the ring can take a member straight back into the ice.
        if ((dynamic_cast<LootAction*>(action) || dynamic_cast<OpenLootAction*>(action) ||
             (dynamic_cast<FollowAction*>(action) && !botAI->HasGameClientMaster())) &&
            !EncounterHelpers::GetDynamicObjectPositions(bot, 40.0f, SPELL_FROSTBOMB_UROM).empty())
            return 0.0f;

        // The mount cast stops the walk out of the ice.
        if (dynamic_cast<CheckMountStateAction*>(action) && bot->HasAura(SPELL_FROSTBOMB_UROM))
            return 0.0f;

        // Time Bomb scales with missing health. Keep healing on the run without stopping the escape.
        if (auto* cast = dynamic_cast<CastSpellAction*>(action); cast && bot->HasAura(SPELL_FROSTBOMB_UROM))
        {
            if (!dynamic_cast<CastHealingSpellAction*>(cast))
                return 0.0f;

            SpellInfo const* spell = sSpellMgr->GetSpellInfo(AI_VALUE2(uint32, "spell id", cast->getSpell()));
            if (!spell || botAI->IsCastBlockedByMovement(spell))
                return 0.0f;
        }
    }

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
