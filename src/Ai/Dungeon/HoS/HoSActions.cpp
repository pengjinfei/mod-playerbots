/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoSActions.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "Group.h"
#include "Log.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "PathGenerator.h"
#include "Playerbots.h"
#include "Timer.h"

bool ShatterSpreadAction::Execute(Event /*event*/)
{
    Unit* boss = AI_VALUE2(Unit*, "find target", "krystallus");
    if (!boss) { return false; }
    // The tank keeps him where he is; the others spread round them.
    bool const tank = PlayerbotAI::IsTank(bot);
    if (tank || boss->GetVictim() == bot)
    {
        LOG_INFO("playerbots", "krystallus-tank-hold app_ms={} bot={} role_tank={} victim_is_self={}", getMSTime(),
                 bot->GetName(), tank, boss->GetVictim() == bot);
        return false;
    }

    bool const slammed = bot->HasAura(SPELL_GROUND_SLAM) || bot->HasAura(DEBUFF_GROUND_SLAM);
    if (!slammed && !PlayerbotAI::IsRanged(bot) && !PlayerbotAI::IsHeal(bot))
        return false;
    float const radius = slammed ? 40.0f : 20.0f;
    Unit* closestMember = nullptr;
    float currentScore = std::numeric_limits<float>::max();

    GuidVector members = AI_VALUE(GuidVector, "group members");
    for (auto& member : members)
    {
        Unit* unit = botAI->GetUnit(member);
        if (!unit || bot->GetGUID() == member)
        {
            continue;
        }
        currentScore = std::min(currentScore, bot->GetExactDist2d(unit));
        if (!unit->movespline->Finalized())
        {
            G3D::Vector3 const destination = unit->movespline->FinalDestination();
            currentScore = std::min(
                currentScore, std::hypot(destination.x - bot->GetPositionX(), destination.y - bot->GetPositionY()));
        }
        if (!closestMember || bot->GetExactDist2d(unit) < bot->GetExactDist2d(closestMember))
        {
            closestMember = unit;
        }
    }

    if (!closestMember || bot->GetExactDist2d(closestMember) >= radius)
        return false;
    float const currentNearest = bot->GetExactDist2d(closestMember);
    auto const priority = MovementPriority::MOVEMENT_COMBAT;
    UpdateMovementState();
    if (!IsMovingAllowed() || bot->HasUnitState(UNIT_STATE_NOT_MOVE) || bot->HasUnitFlag(UNIT_FLAG_DISABLE_MOVE) ||
        bot->IsMovementPreventedByCasting() || bot->GetVehicle() || bot->GetDirectTransport() ||
        IsWaitingForLastMove(priority))
        return false;

    // Spread on Krystallus' platform only: stepping away from the nearest member without bounds took bots over its
    // edge, they fell among the Crystalline Shardlings below and died where the group could not reach them (full
    // runs 2333, 2334). Of the points a step away, the one farthest from every member, within reach of the boss and
    // on the bot's own level (no drop). Bound to his level instead, bots standing 30 yd down the slope had no point to
    // go to, stood together and four died to one Shatter (run 2341).
    constexpr float SPREAD_STEP = 5.0f;
    constexpr float SPREAD_SHORT_STEP = 2.5f;
    constexpr int SPREAD_DIRECTIONS = 12;
    constexpr float SPREAD_BOUNDARY_INSET = 0.01f;
    constexpr float SPREAD_BOSS_RANGE = 35.0f;
    constexpr float SPREAD_MAX_DROP = 1.0f;
    constexpr float SPREAD_MAX_CLIMB = 2.0f;
    float const minZ = std::min(bot->GetPositionZ(), boss->GetPositionZ()) - SPREAD_MAX_DROP;
    float const maxZ = bot->GetPositionZ() + SPREAD_MAX_CLIMB;
    auto const validGround = [&](float z) { return z > INVALID_HEIGHT && z >= minZ && z <= maxZ; };
    float const bossDistance = bot->GetExactDist2d(boss);
    // A knockback can put us outside the ring; spread without moving any farther from the boss.
    float const bossRange = std::max(SPREAD_BOSS_RANGE, bossDistance);
    uint32 rangeRejected = 0;
    uint32 groundRejected = 0;
    uint32 pathRejected = 0;
    float bestScore = -1.0f;
    float bestStep = 0.0f;
    G3D::Vector3 bestEnd(0.0f, 0.0f, 0.0f);
    G3D::Vector3 bestRequest(0.0f, 0.0f, 0.0f);
    Movement::PointsArray bestPath;
    bool bestArc = false;
    for (int i = 0; i < 4 * SPREAD_DIRECTIONS; ++i)
    {
        if (i % SPREAD_DIRECTIONS == 0 && !bestPath.empty())
            break;
        // A shorter step can stay on the platform when both full-length passes fail on the slope.
        float const step = i < 2 * SPREAD_DIRECTIONS ? SPREAD_STEP : SPREAD_SHORT_STEP;
        bool const arc = (i / SPREAD_DIRECTIONS) % 2 != 0;
        float const angle = (i % SPREAD_DIRECTIONS) * float(M_PI) / 6.0f;
        float x = bot->GetPositionX() + step * std::cos(angle);
        float y = bot->GetPositionY() + step * std::sin(angle);
        float const candidateDistance = boss->GetExactDist2d(x, y);
        if (candidateDistance > bossRange)
        {
            if (!arc)
            {
                ++rangeRejected;
                continue;
            }
            // At the ring, a straight step can approach the tank; try sliding along the same boundary instead.
            float const scale = (bossRange - SPREAD_BOUNDARY_INSET) / candidateDistance;
            x = boss->GetPositionX() + (x - boss->GetPositionX()) * scale;
            y = boss->GetPositionY() + (y - boss->GetPositionY()) * scale;
        }
        else if (arc)
        {
            continue;
        }
        float const ground = bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, bot->GetPositionZ() + 2.0f, true, 6.0f);
        // Never lower than where the bot stands: step by step down the slope leads to the Shardlings below. Nor up:
        // climbing the rocks round his room the tank reached ground the collision model lacks and fell from z 221
        // through the map (runs 2334, 2343, 2350).
        if (!validGround(ground))
        {
            ++groundRejected;
            continue;
        }

        PathGenerator path(bot);
        if (!path.CalculatePath(x, y, ground) || path.GetPathType() != PATHFIND_NORMAL || path.GetPath().size() < 2)
        {
            ++pathRejected;
            continue;
        }
        auto const& points = path.GetPath();
        auto const& end = points.back();
        // Even a NORMAL path can end on a different polygon from the requested point.
        if (boss->GetExactDist2d(end.x, end.y) > bossRange ||
            bot->GetExactDist2d(end.x, end.y) > step + SPREAD_BOUNDARY_INSET ||
            !std::all_of(points.begin(), points.end(),
                         [&](G3D::Vector3 const& point) { return validGround(point.z); }) ||
            !validGround(bot->GetMap()->GetHeight(bot->GetPhaseMask(), end.x, end.y, maxZ, true, 6.0f)) ||
            IsDuplicateMove(end.x, end.y, end.z))
        {
            ++pathRejected;
            continue;
        }
        float nearest = std::numeric_limits<float>::max();
        float nearestCurrent = std::numeric_limits<float>::max();
        for (auto& member : members)
            if (Unit* unit = botAI->GetUnit(member))
                if (unit != bot)
                {
                    float const distance = unit->GetExactDist2d(end.x, end.y);
                    nearestCurrent = std::min(nearestCurrent, distance);
                    nearest = std::min(nearest, distance);
                    // Do not chase a teammate to the same point while both are still moving.
                    if (!unit->movespline->Finalized())
                    {
                        G3D::Vector3 const destination = unit->movespline->FinalDestination();
                        nearest = std::min(nearest, std::hypot(destination.x - end.x, destination.y - end.y));
                    }
                }
        if (nearestCurrent > currentNearest && nearest > currentScore && nearest > bestScore)
        {
            bestScore = nearest;
            bestStep = step;
            bestEnd = end;
            bestRequest = G3D::Vector3(x, y, ground);
            bestPath = points;
            bestArc = arc;
        }
    }
    bool moved = false;
    G3D::Vector3 splineEnd(0.0f, 0.0f, 0.0f);
    if (!bestPath.empty())
    {
        // MoveSplinePath pathfinds again for two points. Split the existing segment to keep the scored endpoint.
        if (bestPath.size() == 2)
            bestPath.insert(bestPath.begin() + 1, (bestPath.front() + bestEnd) * 0.5f);
        float length = 0.0f;
        for (size_t i = 1; i < bestPath.size(); ++i)
            length += (bestPath[i] - bestPath[i - 1]).length();
        if (bot->IsSitState())
            bot->SetStandState(UNIT_STAND_STATE_STAND);
        uint32 const previousSpline = bot->movespline->GetId();
        bot->GetMotionMaster()->Clear();
        bot->GetMotionMaster()->MoveSplinePath(&bestPath);
        moved = bot->movespline->GetId() != previousSpline && !bot->movespline->Finalized();
        if (moved)
        {
            splineEnd = bot->movespline->FinalDestination();
            float const delay = std::clamp(IN_MILLISECONDS * MoveDelay(length), 0.0f,
                                           static_cast<float>(sPlayerbotAIConfig.MaxWaitForMove));
            RecordLastMovement(bot->GetMapId(), bestEnd.x, bestEnd.y, bestEnd.z, delay, priority);
        }
    }
    LOG_INFO("playerbots",
             "krystallus-spread app_ms={} bot={} pos=({:.2f},{:.2f},{:.2f}) boss_dist={:.2f} "
             "nearest={:.2f} range_rejected={} ground_rejected={} best={:.2f} "
             "dest=({:.2f},{:.2f}) moved={} slammed={} speed={:.2f} can_move={} score_before={:.2f} "
             "arc={} boss_pos=({:.2f},{:.2f},{:.2f}) path_rejected={} "
             "request=({:.2f},{:.2f},{:.2f}) nav_z={:.2f} spline_end=({:.2f},{:.2f},{:.2f}) step={:.1f}",
             getMSTime(), bot->GetName(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bossDistance,
             currentNearest, rangeRejected, groundRejected, bestScore, bestEnd.x, bestEnd.y, moved, slammed,
             bot->GetSpeed(MOVE_RUN), botAI->CanMove(), currentScore, bestArc, boss->GetPositionX(),
             boss->GetPositionY(), boss->GetPositionZ(), pathRejected, bestRequest.x, bestRequest.y, bestRequest.z,
             bestEnd.z, splineEnd.x, splineEnd.y, splineEnd.z, bestStep);
    return moved;
}

bool AvoidLightningRingAction::Execute(Event /*event*/)
{
    Unit* boss = AI_VALUE2(Unit*, "find target", "sjonnir the ironshaper");
    if (!boss) { return false; }

    float distance = bot->GetExactDist2d(boss->GetPosition());
    float radius = 10.0f;
    float distanceExtra = 2.0f;

    if (distance < radius + distanceExtra)
    {
        return MoveAway(boss, radius + distanceExtra - distance);
    }

    return false;
}

bool TribunalLosReacquireAction::Execute(Event /*event*/)
{
    Unit* target = FindTribunalLosReacquireTarget(botAI);
    if (!target)
        return false;

    Unit* victim = target->GetVictim();
    float healerDistance = -1.0f;
    if (Group* group = bot->GetGroup())
    {
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (!member || !member->IsAlive() || member->GetMapId() != bot->GetMapId() || !PlayerbotAI::IsHeal(member))
                continue;

            float const distance = target->GetExactDist(member);
            if (healerDistance < 0.0f || distance < healerDistance)
                healerDistance = distance;
        }
    }

    float const botX = bot->GetPositionX();
    float const botY = bot->GetPositionY();
    float const botZ = bot->GetPositionZ();
    float const targetX = target->GetPositionX();
    float const targetY = target->GetPositionY();
    float const targetZ = target->GetPositionZ();
    bool const moved = ReachCombatTo(target);
    LOG_INFO("playerbots", "tribunal-los-reacquire app_ms={} bot={} target={} victim_low={} healer_dist={:.2f} "
                           "bot_pos={:.2f},{:.2f},{:.2f} target_pos={:.2f},{:.2f},{:.2f} moved={}",
             getMSTime(), bot->GetName(), target->GetEntry(), victim ? victim->GetGUID().GetCounter() : 0,
             healerDistance, botX, botY, botZ, targetX, targetY, targetZ, moved);
    return moved;
}

bool TribunalRangedLosRegainAction::Execute(Event /*event*/)
{
    Unit* target = FindTribunalRangedLosRegainTarget(botAI);
    if (!target)
        return false;

    // The main tank is in melee with the fight, so standing near it restores LOS
    // without choosing a target or threat for the bot.
    Unit* tank = AI_VALUE(Unit*, "main tank");
    if (!tank || !tank->IsAlive() || tank->GetMapId() != bot->GetMapId() || bot->GetExactDist(tank) > 60.0f)
    {
        LOG_INFO("playerbots", "tribunal-ranged-los-regain app_ms={} bot={} target={} target_dist={:.1f} "
                               "tank=none moved=false",
                 getMSTime(), bot->GetName(), target->GetEntry(), bot->GetExactDist(target));
        return false;
    }

    float const tankDistance = bot->GetExactDist(tank);
    bool const moved = MoveNear(tank, 8.0f);
    LOG_INFO("playerbots", "tribunal-ranged-los-regain app_ms={} bot={} target={} target_dist={:.1f} "
                           "tank_dist={:.1f} bot_pos={:.1f},{:.1f},{:.1f} moved={}",
             getMSTime(), bot->GetName(), target->GetEntry(), bot->GetExactDist(target), tankDistance,
             bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), moved);
    return moved;
}

bool TribunalFleeSearingGazeAction::Execute(Event /*event*/)
{
    Creature* gaze = bot->FindNearestCreature(NPC_SEARING_GAZE_TRIGGER, 5.0f);
    if (!gaze)
        return false;

    constexpr float safeDistance = 12.0f;
    return MoveAway(gaze, safeDistance - bot->GetExactDist2d(gaze));
}
