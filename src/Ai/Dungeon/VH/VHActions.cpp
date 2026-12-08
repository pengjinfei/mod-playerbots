/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "VHActions.h"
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
    // Melee step off a hidden elite portal too: its elites stand on it until the tank has them.
    bool const visibleOnly = !PlayerbotAI::IsMelee(bot) || PlayerbotAI::IsTank(bot);
    Creature* portal = VioletHoldOpenPortal(bot, VH_PORTAL_CLEAR, visibleOnly);
    return portal && MoveOff(portal);
}

bool AwaitOffPortalAction::Execute(Event /*event*/)
{
    Creature* portal = VioletHoldOpenPortal(bot, VH_PORTAL_AWAIT);
    Player* tank = VioletHoldTank(bot);
    if (!portal || !tank || tank->GetExactDist(portal) > VH_PORTAL_DRAG)
        return false;
    // Already off it: stay, rather than follow the tank onto the spot the wave steps out on.
    float const dist = bot->GetExactDist(portal);
    if (dist >= VH_PORTAL_CLEAR + 2.0f && dist <= VH_PORTAL_STAND + 3.0f)
        return true;
    return MoveOff(portal);
}

bool MoveFromPortalAction::MoveOff(Creature* portal)
{
    // A point round the portal on its own ledge (the ledges drop 5-10 yd to the ramps and the floor) that still sees
    // it, nearest the tank: everyone off it on the tank's side. Each to its own nearest, the priest and mage stood
    // behind the portal on the ledge and the tank below it, the invaders between them (vh_tankfirst realm 8).
    Player* tank = PlayerbotAI::IsTank(bot) ? nullptr : VioletHoldTank(bot);
    // A tank on the portal is no side: every point is as near it, the first (due east) won and sent the mage up the
    // stairs and across the portal as the wave stepped out (vh_pullend2b realm 3). Then the nearest to oneself.
    bool const tankOnPortal = tank && tank->GetExactDist(portal) < VH_PORTAL_CLEAR;
    Unit* side = tank && !tankOnPortal ? static_cast<Unit*>(tank) : static_cast<Unit*>(bot);
    // The stairs below the ledge too: the south ledge is a narrow strip, on it the only points are beside the portal,
    // and the east one won from the stairs as well (vh_awaitside realm 7). The floor below a ledge is still out (10+ yd).
    float const below = 10.0f;
    float const px = portal->GetPositionX(), py = portal->GetPositionY(), pz = portal->GetPositionZ();
    float bestX = 0.0f, bestY = 0.0f, bestZ = 0.0f, bestDist = -1.0f;
    for (int i = 0; i < 16; ++i)
    {
        float const angle = i * float(M_PI) / 8.0f;
        float const x = px + VH_PORTAL_STAND * std::cos(angle);
        float const y = py + VH_PORTAL_STAND * std::sin(angle);
        float const z = bot->GetMapHeight(x, y, pz + 3.0f, true, 3.0f + below);
        if (z <= INVALID_HEIGHT || z > pz + 3.0f || z < pz - below)
            continue;
        if (!bot->GetMap()->isInLineOfSight(x, y, z + 2.0f, px, py, pz + 2.0f, bot->GetPhaseMask(),
                                            LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
            continue;
        float const dist = side->GetExactDist(x, y, z);
        if (bestDist < 0.0f || dist < bestDist)
        {
            bestDist = dist;
            bestX = x;
            bestY = y;
            bestZ = z;
        }
    }
    if (bestDist < 0.0f)
        return false;
    return MoveTo(bot->GetMapId(), bestX, bestY, bestZ, false, false, false, false, MovementPriority::MOVEMENT_COMBAT);
}

bool AttackPortalKeeperAction::Execute(Event /*event*/)
{
    Creature* keeper = VioletHoldPortalKeeper(bot);
    if (!keeper || AI_VALUE(Unit*, "current target") == keeper)
        return false;
    return Attack(keeper);
}

bool MoveFromPortalAction::isPossible() { return bot->CanFreeMove(); }
