/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "GDActions.h"
#include "GDTriggers.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"

bool AvoidPoisonNovaAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "slad'ran");
    if (!boss) { return false; }

    float distance = bot->GetExactDist2d(boss->GetPosition());
    float radius = 15.0f;
    float distanceExtra = 2.0f;

    if (distance < radius + distanceExtra)
    {
        // A point move does not start under a cast bar and a new cast stops it (the core's point movement,
        // IsMovementPreventedByCasting): the avoid was accepted once and failed for the rest of the cast, 23 of 27
        // novas hit a non-tank (heroic-unified-2026-12-16, 25 runs). Like a player who runs: the cast is dropped.
        bot->InterruptNonMeleeSpells(true);
        // The straight way out can end at a wall still inside the nova: three ran up the steps east of the platform
        // and stood at 12.7 yd (heroic-unified-2026-12-16 ls1 realm 7). The first direction whose whole way out to
        // the rim is clear; the heroic poison cannot be dispelled (Spell.dbc 59842, Dispel 0), so out is all there is.
        float const away = boss->GetAngle(bot);
        for (float const delta : {0.0f, 0.4f, -0.4f, 0.8f, -0.8f, 1.2f, -1.2f})
        {
            float x = boss->GetPositionX() + std::cos(away + delta) * (radius + distanceExtra);
            float y = boss->GetPositionY() + std::sin(away + delta) * (radius + distanceExtra);
            float z = bot->GetPositionZ();
            if (bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                               bot->GetPositionZ(), x, y, z) &&
                boss->GetExactDist2d(x, y) > radius + 1.0f &&
                MoveTo(bot->GetMapId(), x, y, z, false, false, false, true, MovementPriority::MOVEMENT_FORCED))
                return true;
        }
        return MoveAway(boss, radius + distanceExtra - distance);
    }

    return false;
}

bool AttackSnakeWrapAction::Execute(Event /*event*/)
{
    Unit* snakeWrap = GundrakSladran::GetAssignedSnakeWrap(botAI);
    if (!snakeWrap) { return false; }

    if (AI_VALUE(Unit*, "current target") == snakeWrap) { return false; }

    return Attack(snakeWrap);
}

bool SladranStackOnTankAction::Execute(Event /*event*/)
{
    Player* tank = GundrakSladran::GetStackTank(botAI);
    if (!tank) { return false; }

    return MoveTo(tank, GundrakSladran::STACK_CLOSE_TO_YD, MovementPriority::MOVEMENT_COMBAT);
}

bool SladranTankHoldAction::Execute(Event /*event*/)
{
    Unit* boss = GundrakSladran::GetTankHoldTarget(botAI);
    if (!boss) { return false; }

    return Attack(boss);
}

bool SladranFocusBossAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "slad'ran");
    if (!boss || !boss->IsAlive()) { return false; }

    return Attack(boss);
}

bool AvoidWhirlingSlashAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "gal'darah");
    if (!boss) { return false; }

    float distance = bot->GetExactDist2d(boss->GetPosition());
    float radius = 5.0f;
    float distanceExtra = 2.0f;

    if (distance < radius + distanceExtra)
    {
        if (PlayerbotAI::IsTank(bot))
        {
            // The boss chases tank during this, leads to jittery stutter-stepping
            // by the tank if we don't pre-move additional range. 2*radius seems ok
            return MoveAway(boss, (2.0f * radius) + distanceExtra - distance);
        }
        // else
        return MoveAway(boss, radius + distanceExtra - distance);
    }

    return false;
}
