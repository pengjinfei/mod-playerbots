/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "VHActions.h"
#include "MoveSpline.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"
#include "VHTriggers.h"

bool AttackErekemAction::Execute(Event /*event*/)
{
    // Focus boss first, adds after
    Unit* boss = FindThreatTarget(bot, "erekem");
    if (!boss) { return false; }

    if (AI_VALUE(Unit*, "current target") != boss)
    {
        return Attack(boss);
    }
    return false;
}

bool AttackIchorGlobuleAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "ichoron");
    if (!boss) { return false; }

    Unit* currentTarget = AI_VALUE(Unit*, "current target");

    // Tank prioritise boss if it's up
    if (PlayerbotAI::IsTank(bot) && !boss->HasAura(SPELL_DRAINED))
    {
        if (AI_VALUE(Unit*, "current target") != boss)
        {
            return Attack(boss);
        }
        return false;
    }

    GuidVector targets = AI_VALUE(GuidVector, "possible targets");

    for (auto i = targets.begin(); i != targets.end(); ++i)
    {
        Unit* unit = botAI->GetUnit(*i);
        if (unit && unit->GetEntry() == NPC_ICHOR_GLOBULE)
        {
            // Check IDs here, NOT Unit* pointers:
            // Don't keep swapping between sentries.
            // If we're already attacking one, don't retarget another
            if (currentTarget && currentTarget->GetEntry() == NPC_ICHOR_GLOBULE)
            {
                return false;
            }
            return Attack(unit);
        }
    }
    // No ichor globules left alive, fall back to targeting boss
    if (currentTarget != boss)
    {
        return Attack(boss);
    }

    return false;
}

bool AttackVoidSentryAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "zuramat the obliterator");
    if (!boss) { return false; }

    Unit* currentTarget = AI_VALUE(Unit*, "current target");
    GuidVector targets = AI_VALUE(GuidVector, "possible targets no los");

    for (auto i = targets.begin(); i != targets.end(); ++i)
    {
        Unit* unit = botAI->GetUnit(*i);
        if (unit && unit->GetEntry() == NPC_VOID_SENTRY)
        {
            // Check IDs here, NOT Unit* pointers:
            // Don't keep swapping between sentries.
            // If we're already attacking one, don't retarget another
            if (currentTarget && currentTarget->GetEntry() == NPC_VOID_SENTRY)
            {
                return false;
            }
            return Attack(unit);
        }
    }
    // No void sentries left alive, fall back to targeting boss
    if (currentTarget != boss)
    {
        return Attack(boss);
    }

    return false;
}

bool MoveFromPortalAction::Execute(Event /*event*/)
{
    if (PlayerbotAI::IsTank(bot))
        return false;

    // Once the adds have picked us, running off the portal would take them away from the tank.
    if (PlayerbotAI::IsDps(bot) && VioletHoldAddsOnPlayer(bot))
    {
        Player* tank = VioletHoldTank(bot);
        if (!tank || bot->IsWithinMeleeRange(tank))
            return false;

        return MoveTo(tank->GetMapId(), tank->GetPositionX(), tank->GetPositionY(), tank->GetPositionZ(), false, false,
                      false, false, MovementPriority::MOVEMENT_FORCED);
    }

    Creature* portal = VioletHoldOpenPortal(bot, VH_PORTAL_AWAIT);
    if (portal && VioletHoldAddsDue(portal))
    {
        // Keep melee from immediately chasing back into the next wave.
        if (bot->GetExactDist(portal) >= VH_ADD_CLEAR)
            return true;

        // Forced: a walk to a heal target in flight is a combat move too and refused this one tick after tick, to
        // the portal as the invaders stepped out (z2 realm 4, the priest dead).
        return MoveOff(portal, VH_ADD_STAND, MovementPriority::MOVEMENT_FORCED);
    }

    return portal && bot->IsWithinDist(portal, VH_PORTAL_CLEAR, false) && MoveOff(portal, VH_PORTAL_STAND);
}

bool AwaitOffPortalAction::Execute(Event /*event*/)
{
    Creature* portal = VioletHoldOpenPortal(bot, VH_PORTAL_AWAIT);
    Player* tank = VioletHoldTank(bot);
    if (!VioletHoldAwaitsOffPortal(bot, portal, tank))
        return false;
    // Elites can aggro from 21 yd and spawn up to 2 yd off center. Far enough is where one stops, wherever that is
    // (the trigger keeps it within the leader's 35 yd regroup range): sent on to a point of the ring from 27-30 yd,
    // those coming up the ramp to the south ledge had one point that sees the portal, at the ledge's east end, and
    // the way to it passes 8 yd from the portal as the squad steps out (q3 realm 8, the priest dead).
    float const dist = bot->GetExactDist(portal);
    if (dist >= VH_ADD_CLEAR)
    {
        // A follow already in progress can carry the bot through the waiting spot and onto the portal.
        if (bot->movespline && !bot->movespline->Finalized() &&
            bot->GetMotionMaster()->GetMotionSlotType(MOTION_SLOT_CONTROLLED) == NULL_MOTION_TYPE)
        {
            G3D::Vector3 const to = bot->movespline->FinalDestination();
            if (portal->GetExactDist(to.x, to.y, to.z) < VH_ADD_CLEAR)
                bot->StopMoving();
        }
        return true;
    }

    return MoveOff(portal, VH_ADD_STAND);
}

bool MoveFromPortalAction::MoveOff(Creature* portal, float radius, MovementPriority priority)
{
    // A point round the portal on its own ledge (the ledges drop 5-10 yd to the ramps and the floor) that still sees
    // it, nearest the tank: everyone off it on the tank's side. Each to its own nearest, the priest and mage stood
    // behind the portal on the ledge and the tank below it, the invaders between them (vh_tankfirst realm 8).
    Player* tank = VioletHoldTank(bot);
    // A tank on the portal is no side: every point is as near it, the first (due east) won and sent the mage up the
    // stairs and across the portal as the wave stepped out (vh_pullend2b realm 3). Then the nearest to oneself.
    bool const tankOnPortal = tank && tank->GetExactDist(portal) < VH_PORTAL_CLEAR;
    Unit* side = tank && !tankOnPortal ? static_cast<Unit*>(tank) : static_cast<Unit*>(bot);
    // The stairs below the ledge too: the south ledge is a narrow strip, on it the only points are beside the portal,
    // and the east one won from the stairs as well (vh_awaitside realm 7). The floor below a ledge is still out (10+ yd).
    float const below = 10.0f;
    float const px = portal->GetPositionX(), py = portal->GetPositionY(), pz = portal->GetPositionZ();
    // Seeing the portal above a ramp does not guarantee sight of the tank standing next to it.
    bool const keepSide = bot->GetExactDist2d(portal) > 5.0f;
    bool const checkTank = tank && radius == VH_ADD_STAND && PlayerbotAI::IsHeal(bot);
    float bestX = 0.0f, bestY = 0.0f, bestZ = 0.0f, bestDist = -1.0f;
    // Out of sight, for when nothing on one's own side is in sight and the next invaders are due: at the top of the
    // south ledge's ramp every point in sight lies across the portal, the move failed tick after tick and the priest
    // stood 8 yd from the portal as they stepped out (wu5 realm 3, dead; 134 failed moves in that run).
    float blindX = 0.0f, blindY = 0.0f, blindZ = 0.0f, blindDist = -1.0f;
    for (int i = 0; i < 16; ++i)
    {
        float const angle = i * float(M_PI) / 8.0f;
        float const x = px + radius * std::cos(angle);
        float const y = py + radius * std::sin(angle);
        // On a narrow ledge the closest valid point can be across the portal. Stay on our half of the ring.
        if (keepSide && (bot->GetPositionX() - px) * (x - px) + (bot->GetPositionY() - py) * (y - py) < 0.0f)
            continue;
        float const z = bot->GetMapHeight(x, y, pz + 3.0f, true, 3.0f + below);
        if (z <= INVALID_HEIGHT || z > pz + 3.0f || z < pz - below)
            continue;
        if (!bot->IsInCombat() && tank && tank->GetExactDist(x, y, z) > VH_GROUP_RANGE)
            continue;
        bool const seen = checkTank ? tank->IsWithinLOS(x, y, z)
                                    : bot->GetMap()->isInLineOfSight(x, y, z + 2.0f, px, py, pz + 2.0f,
                                                                     bot->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS,
                                                                     VMAP::ModelIgnoreFlags::Nothing);
        float const dist = side->GetExactDist(x, y, z);
        if (seen && (bestDist < 0.0f || dist < bestDist))
        {
            bestDist = dist;
            bestX = x;
            bestY = y;
            bestZ = z;
        }
        else if (!seen && (blindDist < 0.0f || dist < blindDist))
        {
            blindDist = dist;
            blindX = x;
            blindY = y;
            blindZ = z;
        }
    }
    // Only to get clear of the portal: from far enough off there is nothing to gain out of sight.
    bool const blind = bestDist < 0.0f && radius == VH_ADD_STAND && blindDist >= 0.0f &&
                       bot->GetExactDist(portal) < VH_ADD_CLEAR;
    if (blind)
    {
        bestX = blindX;
        bestY = blindY;
        bestZ = blindZ;
    }
    bool const moved = (blind || bestDist >= 0.0f) &&
                       MoveTo(bot->GetMapId(), bestX, bestY, bestZ, false, false, false, false, priority);
    return moved;
}

bool AttackPortalKeeperAction::Execute(Event /*event*/)
{
    Creature* keeper = VioletHoldPortalKeeper(bot);
    if (!keeper || AI_VALUE(Unit*, "current target") == keeper)
        return false;
    return Attack(keeper);
}

bool OpenOnSquadAction::Execute(Event /*event*/)
{
    Unit* invader = VioletHoldLooseInvader(bot, AI_VALUE(GuidVector, "possible targets no los"), VH_SQUAD_SIGHT);
    if (!invader)
        return false;
    if (bot->GetExactDist(invader) > VH_OPENER_RANGE || !bot->IsWithinLOSInMap(invader))
    {
        if (bot->IsInCombat())
            return false;
        // The north-east portal's squad comes down two ways, each invader picking its own: the tank that went up the
        // one met a Stalker there while the Captain and the Raider came down the other onto the priest (heroic-unified
        // wj0 realm 4, dead; 5 squads in 24 runs split so, 4 onto a non-tank). Met at the foot of the way that passes
        // the group, with the foot of the other inside the opener's range.
        // Not with a keeper up there: its squads, one every 20 s, sent the tank back to the foot each time and the
        // keeper lived 5-16 minutes in 3 of 32 runs, none of 98 keepers over 90 s before (heroic-unified hg, hi).
        bool keeperUp = false;
        for (uint32 entry : {NPC_PORTAL_GUARDIAN, NPC_PORTAL_KEEPER_1, NPC_PORTAL_KEEPER_2})
            keeperUp = keeperUp || bot->FindNearestCreature(entry, 80.0f);
        if (!keeperUp && invader->GetPositionZ() > 42.0f && invader->GetPositionX() > 1870.0f &&
            invader->GetPositionY() > 820.0f)
            return bot->GetExactDist2d(1899.0f, 818.0f) < 3.0f ||
                   MoveTo(bot->GetMapId(), 1899.0f, 818.0f, 38.8f, false, false, false, false,
                          MovementPriority::MOVEMENT_FORCED);
        return MoveTo(invader->GetMapId(), invader->GetPositionX(), invader->GetPositionY(), invader->GetPositionZ(),
                      false, false, false, false, MovementPriority::MOVEMENT_FORCED);
    }
    // Whatever the tank's class throws or taunts with from 30 yd; the taunts are off the global cooldown.
    for (char const* spell :
         {"avenger's shield", "hand of reckoning", "heroic throw", "taunt", "dark command", "growl"})
        if (botAI->CanCastSpell(spell, invader) && botAI->CastSpell(spell, invader))
            return true;
    return false;
}

bool MoveFromPortalAction::isPossible() { return bot->CanFreeMove(); }
