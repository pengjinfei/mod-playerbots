/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "MovementActions.h"
#include "AreaDefines.h"
#include "Corpse.h"
#include "DetourNavMeshQuery.h"
#include "Event.h"
#include "FleeManager.h"
#include "GameObject.h"
#include "LastMovementValue.h"
#include "Log.h"
#include "LootObjectStack.h"
#include "Map.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "MoveSplineInitArgs.h"
#include "MovementGenerator.h"
#include "ObjectAccessor.h"
#include "ObjectDefines.h"
#include "ObjectGuid.h"
#include "PathGenerator.h"
#include "PlayerbotAI.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "Position.h"
#include "PositionValue.h"
#include "Random.h"
#include "ServerFacade.h"
#include "SharedDefines.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "Stances.h"
#include "Timer.h"
#include "Unit.h"
#include "Vehicle.h"
#include "WaypointMovementGenerator.h"
#include "G3D/Vector3.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <string>

namespace
{
constexpr uint32 INGVAR_THE_PLUNDERER_ENTRY = 23954;

void LogTribunalMove(PlayerbotAI* botAI, Player* bot, std::string const& action, char const* result, uint32 mapId,
                     float x, float y, float z, MovementPriority priority)
{
    if (bot->GetMapId() != MAP_HALLS_OF_STONE || !bot->IsInCombat() ||
        !sLog->ShouldLog("playerbots.tribunaltaunt", LOG_LEVEL_TRACE))
        return;

    uint32 const now = getMSTime();
    LastMovement const& last = botAI->GetAiObjectContext()->GetValue<LastMovement&>("last movement")->Get();
    Spell* cast = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    Spell* channel = bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
    auto const& spline = *bot->movespline;
    auto const end = spline.FinalDestination();
    float const remaining = std::max(0.0f, last.lastdelayTime - float(getMSTimeDiff(last.msTime, now)));
    LOG_TRACE("playerbots.tribunaltaunt",
              "tribunal-move app_ms={} bot={} guid={} action='{}' result={} map={} destination={:.3f},{:.3f},{:.3f} "
              "pos={:.3f},{:.3f},{:.3f} moving={} generator={} cast={} cast_left_ms={} channel={} channel_left_ms={} "
              "cast_blocks_move={} spline={} spline_initialized={} spline_finalized={} spline_end={:.3f},{:.3f},{:.3f} "
              "spline_left_ms={} priority={} last_priority={} last_issuer='{}' last_intent={} last_ms={} "
              "last_wait_ms={:.0f} wait_remaining_ms={:.0f} last_destination={:.3f},{:.3f},{:.3f}",
              now, bot->GetName(), bot->GetGUID().ToString(), action, result, mapId, x, y, z, bot->GetPositionX(),
              bot->GetPositionY(), bot->GetPositionZ(), bot->isMoving(),
              uint32(bot->GetMotionMaster()->GetCurrentMovementGeneratorType()), cast ? cast->m_spellInfo->Id : 0,
              cast ? cast->GetCastTimeRemaining() : 0, channel ? channel->m_spellInfo->Id : 0,
              channel ? channel->GetCastTimeRemaining() : 0, bot->IsMovementPreventedByCasting(), spline.GetId(),
              spline.Initialized(), spline.Finalized(), end.x, end.y, end.z,
              spline.Initialized() ? spline.timeElapsed() : 0, uint32(priority), uint32(last.priority), last.issuer,
              uint32(last.intent), last.msTime, last.lastdelayTime, remaining, last.lastMoveShort.GetPositionX(),
              last.lastMoveShort.GetPositionY(), last.lastMoveShort.GetPositionZ());
}

void LogIngvarMove(PlayerbotAI* botAI, Player* bot, std::string const& action, uint32 mapId, float x, float y,
                   float z, MovementPriority priority, char const* route)
{
    Unit* boss = botAI->GetAiObjectContext()->GetValue<Unit*>("find target", "ingvar the plunderer")->Get();
    if (!boss || boss->GetEntry() != INGVAR_THE_PLUNDERER_ENTRY)
        return;

    LOG_DEBUG("playerbots",
              "Ingvar diagnostic: move submit bot={} action={} route={} map={} destination=({:.2f},{:.2f},{:.2f}) priority={}",
              bot->GetName(), action, route, mapId, x, y, z, static_cast<uint32>(priority));
}
} // namespace

MovementAction::MovementAction(PlayerbotAI* botAI, std::string const name) : Action(botAI, name)
{
    bot = botAI->GetBot();
}

void MovementAction::RecordLastMovement(uint32 mapId, float x, float y, float z, float delay,
                                        MovementPriority priority)
{
    LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");
    lastMove.Set(mapId, x, y, z, bot->GetOrientation(), delay, priority);
    lastMove.intent = GetMovementIntent();
    lastMove.issuer = getName();
}

// Off the navmesh no path starts: Taldaram's lowered platform is a game object, and after him four of the group stood on
// it for ten minutes, every move to the hold point below refused (Ahn'kahet, run 2056; the leader's own way off it
// since run 1981). A straight step towards where the move goes, only onto ground at the bot's own height - with no
// collision floor most of Ahn'kahet put such steps on the void far below (run 2015).
bool MovementAction::StepTowardsNavmesh(float x, float y, float z)
{
    // Never in water: the nearest navmesh under a pool is its floor, and the step took two of the group down to drown
    // in Anub'arak's pool after the drop (Azjol-Nerub, run 2136).
    if (bot->IsInWater() || bot->isSwimming() || bot->IsFalling())
        return false;
    dtNavMeshQuery const* query = bot->GetMap()->GetMapCollisionData().GetMMapData().GetNavMeshQuery();
    if (!query || !bot->movespline->Finalized())
        return false;
    float const point[3] = {bot->GetPositionY(), bot->GetPositionZ(), bot->GetPositionX()};
    float const extents[3] = {2.0f, 4.0f, 2.0f};
    float closest[3] = {0.0f, 0.0f, 0.0f};
    dtQueryFilter const filter;
    dtPolyRef poly = 0;
    if (dtStatusSucceed(query->findNearestPoly(point, extents, &filter, &poly, closest)) && poly)
    {
        // On a patch of navmesh cut off from where the move goes: Taldaram's platform rim, where the healer stood
        // eight minutes with the hold point below out of every path (run 2082). The path from there back towards
        // the bot ends where the bot's patch comes closest; a straight step across to it, at the bot's height.
        PathGenerator back(bot);
        back.CalculatePath(x, y, z, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), false);
        if (back.GetPath().empty())
            return false;
        G3D::Vector3 reach = back.GetPath().back();
        static constexpr float MIN_RECOVERY_STEP = 2.0f;
        if (back.GetPathType() == PATHFIND_NORMAL && bot->GetExactDist2d(reach.x, reach.y) < MIN_RECOVERY_STEP)
        {
            // An asymmetric path can end at our own position; retrace its first nearby waypoint.
            auto const step = std::find_if(back.GetPath().rbegin(), back.GetPath().rend(), [this](auto const& point)
                                           { return bot->GetExactDist2d(point.x, point.y) >= MIN_RECOVERY_STEP; });
            if (step == back.GetPath().rend() || bot->GetExactDist2d(step->x, step->y) > OFF_NAVMESH_STEP ||
                !bot->IsWithinLOS(step->x, step->y, step->z))
                return false;
            reach = *step;
        }
        float const across = bot->GetExactDist2d(reach.x, reach.y);
        // Down a drop a player would jump: the floor under Taldaram's platform rim lies 9 yd below it, and four of the
        // group stood on the rim ten minutes for want of a way at their own height (run 2100).
        float const rise = reach.z - bot->GetPositionZ();
        if (across < MIN_RECOVERY_STEP || across > OFF_NAVMESH_SEARCH || rise >= OFF_NAVMESH_STEP_HEIGHT ||
            rise <= -OFF_NAVMESH_DROP)
            return StepOntoDestinationPatch(query, x, y, z);
        bot->GetMotionMaster()->MovePoint(0, reach.x, reach.y, reach.z, FORCED_MOVEMENT_NONE, 0.0f, 0.0f, false, true);
        return true;
    }
    // The nearest navmesh at about the bot's height first: from Taldaram's platform rim the hold point lay over the
    // edge, every straight step towards it had no floor, and two of the group stood there ten minutes (run 2070).
    // The platform's way down lies 30 yd from its rim (run 2080).
    float const wide[3] = {OFF_NAVMESH_SEARCH, OFF_NAVMESH_DROP, OFF_NAVMESH_SEARCH};
    if (dtStatusSucceed(query->findNearestPoly(point, wide, &filter, &poly, closest)) && poly &&
        closest[1] - bot->GetPositionZ() < OFF_NAVMESH_STEP_HEIGHT &&
        closest[1] - bot->GetPositionZ() > -OFF_NAVMESH_DROP)
    {
        bot->GetMotionMaster()->MovePoint(0, closest[2], closest[0], closest[1], FORCED_MOVEMENT_NONE, 0.0f, 0.0f,
                                          false, true);
        return true;
    }
    float const angle = bot->GetAngle(x, y);
    float const step = std::min(OFF_NAVMESH_STEP, bot->GetExactDist2d(x, y));
    float const stepX = bot->GetPositionX() + step * std::cos(angle);
    float const stepY = bot->GetPositionY() + step * std::sin(angle);
    float const ground =
        bot->GetMap()->GetHeight(bot->GetPhaseMask(), stepX, stepY, bot->GetPositionZ() + 2.0f, true, 6.0f);
    if (ground <= INVALID_HEIGHT || std::fabs(ground - bot->GetPositionZ()) >= OFF_NAVMESH_STEP_HEIGHT)
        return false;
    bot->GetMotionMaster()->MovePoint(0, stepX, stepY, ground, FORCED_MOVEMENT_NONE, 0.0f, 0.0f, false, true);
    return true;
}

// The destination's patch comes nearest overhead, but meets the bot's own height further off: under the ramp to
// Ahn'kahet's second device the hold point stood 11.7 yd straight above three of the group on a navmesh island, the
// way back from it ended on the ramp over their heads, and they stood there while the leader gave the hold up and
// died alone (ak-1208d realm 7). The ramp's foot, 14 yd off at their height, is the leader's own way up. Walk straight
// to the nearest point of the destination's patch within a step's height, over ground all the way (never across a
// drop: a patch at the same height across a chasm is not a way).
bool MovementAction::StepOntoDestinationPatch(dtNavMeshQuery const* query, float x, float y, float z)
{
    // Out of combat only: in combat it walked ranged members straight into the pack they were reaching for (Nexus
    // pack 1190, member-island-step nexus-1208f: 1-10 yd from its centre, against >=14 yd in 12 earlier runs).
    if (bot->IsInCombat())
        return false;
    float const target[3] = {y, z, x};
    float const extents[3] = {2.0f, 4.0f, 2.0f};
    float closest[3] = {0.0f, 0.0f, 0.0f};
    dtQueryFilter const filter;
    dtPolyRef start = 0;
    if (!dtStatusSucceed(query->findNearestPoly(target, extents, &filter, &start, closest)) || !start)
        return false;
    static constexpr int MAX_PATCH_POLYS = 256;
    dtPolyRef patch[MAX_PATCH_POLYS];
    int count = 0;
    float const radius = bot->GetExactDist(x, y, z) + OFF_NAVMESH_SEARCH;
    if (!dtStatusSucceed(query->findPolysAroundCircle(start, closest, radius, &filter, patch, nullptr, nullptr, &count,
                                                      MAX_PATCH_POLYS)))
        return false;
    float const self[3] = {bot->GetPositionY(), bot->GetPositionZ(), bot->GetPositionX()};
    std::vector<std::pair<float, G3D::Vector3>> candidates;
    for (int i = 0; i < count; ++i)
    {
        float point[3];
        if (!dtStatusSucceed(query->closestPointOnPoly(patch[i], self, point, nullptr)))
            continue;
        float const across = bot->GetExactDist2d(point[2], point[0]);
        if (std::fabs(point[1] - bot->GetPositionZ()) >= OFF_NAVMESH_STEP_HEIGHT || across > OFF_NAVMESH_SEARCH)
            continue;
        // Already standing on the destination's patch: not an island, and stepping across it only ping-pongs
        // between two of its points (Nexus leader at 378,170, member-island-step nexus-1208g realm 7, 200 s).
        if (across < 2.0f)
            return false;
        candidates.emplace_back(across, G3D::Vector3(point[2], point[0], point[1]));
    }
    std::sort(candidates.begin(), candidates.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
    for (auto const& [across, point] : candidates)
    {
        bool overGround = true;
        for (float done = 3.0f; done < across && overGround; done += 3.0f)
        {
            float const t = done / across;
            float const sx = bot->GetPositionX() + t * (point.x - bot->GetPositionX());
            float const sy = bot->GetPositionY() + t * (point.y - bot->GetPositionY());
            float const sz = bot->GetPositionZ() + t * (point.z - bot->GetPositionZ());
            float const ground = bot->GetMap()->GetHeight(bot->GetPhaseMask(), sx, sy, sz + 2.0f, true, 8.0f);
            overGround = ground > INVALID_HEIGHT && sz - ground < OFF_NAVMESH_STEP_HEIGHT;
        }
        if (!overGround)
            continue;
        bot->GetMotionMaster()->MovePoint(0, point.x, point.y, point.z, FORCED_MOVEMENT_NONE, 0.0f, 0.0f, false, true);
        return true;
    }
    return false;
}

bool MovementAction::IsSameFloorDestination(float x, float y, float z, bool pathEnd)
{
    if (bot->IsFlying() || bot->isSwimming())
        return true;
    // A rider does not carry the flying flag itself; a flying vehicle legitimately climbs and dives.
    if (Unit* vehicleBase = bot->GetVehicleBase())
        if (vehicleBase->CanFly())
            return true;
    float const dist2d = bot->GetExactDist2d(x, y);
    float const dz = std::fabs(z - bot->GetPositionZ());
    // Long moves legitimately change floors and the path search owns those - unless the path search itself ends
    // steeper above or below than the way across. Where the collision model has no floor, the ground under a point is
    // the terrain over the dungeon: in Utgarde Keep's forge room a follow 49 yd away came back from the path search at
    // z 173 for a floor at z 25, and the rogue flew straight up through the ceiling and hung there until the run was
    // stopped (my-mac run 100114). The requested z alone says nothing: follows asked for z 180 over the tunnels past
    // the forges, the path search put them on the floor, and refusing them left the group 40 yd behind (run 100120).
    if (dist2d >= 30.0f && (!pathEnd || dz <= dist2d))
        return true;
    if (dz <= std::max(6.0f, 0.8f * dist2d))
        return true;
    // A real way up or down - stairs, a ramp - is a complete navmesh path that ends at the destination and is longer
    // than the climb. Utgarde Keep's ramp to Ingvar: the leader stood 40 yd above a follower 15 yd away and the
    // follow was refused 136 times. A point snapped to a pit below a ledge has no such path.
    PathGenerator path(bot);
    if (path.CalculatePath(x, y, z, false) && path.GetPathType() == PATHFIND_NORMAL && !path.GetPath().empty())
    {
        G3D::Vector3 const& end = path.GetPath().back();
        float length = 0.0f;
        for (size_t i = 1; i < path.GetPath().size(); ++i)
            length += (path.GetPath()[i] - path.GetPath()[i - 1]).length();
        if ((end - G3D::Vector3(x, y, z)).length() <= 3.0f && length >= 1.2f * dz)
            return true;
    }
    // Out of the water onto a bank just above: the path swims along the surface and ends with a straight step up, the
    // way every move of 30 yd or more already climbs out. From close under the bank every move was refused, and the
    // priest floated 10 yd under the group at the end of Gundrak's bridge until the run was stopped (gd g8 realm 5).
    // Only onto collision ground at the destination, and no higher than a bank.
    static constexpr float MAX_BANK_CLIMB = 12.0f;
    static constexpr float IN_WATER_BESIDE = 0.5f;
    if (z > bot->GetPositionZ() && dz <= MAX_BANK_CLIMB &&
        (bot->IsInWater() || botAI->InNavmeshWater(IN_WATER_BESIDE)) && !path.GetPath().empty() &&
        (path.GetPath().back() - G3D::Vector3(x, y, z)).length() <= 3.0f)
    {
        float const floor = bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, z + Z_OFFSET_FIND_HEIGHT, true, 6.0f);
        if (floor > INVALID_HEIGHT && std::fabs(floor - z) < 3.0f)
        {
            LOG_DEBUG("playerbots", "floor-guard bot={} action={} out of the water dest=({:.1f},{:.1f},{:.1f}) dz={:.1f} "
                      "path type={} points={}", bot->GetName(), getName(), x, y, z, dz, uint32(path.GetPathType()),
                      path.GetPath().size());
            return true;
        }
    }
    if (!sPlayerbotAIConfig.LogInGroupOnly || (bot->GetGroup() && botAI->HasGameClientMaster()))
        LOG_DEBUG("playerbots", "floor-guard bot={} action={} refused dest=({:.1f},{:.1f},{:.1f}) from=({:.1f},{:.1f},{:.1f}) dist2d={:.1f} dz={:.1f}",
                  bot->GetName(), getName(), x, y, z, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), dist2d, dz);
    return false;
}

// Where the collision model has no floor, the ground search under a point falls back to the terrain over the dungeon:
// follow and formation points in Utgarde Keep's forge room and the tunnels past it came back at z 173-185 for a floor
// at z 25-50. Refused, the group stood 40 yd behind the leader (my-mac runs 100120, 100121); let through, the path
// search sent the rogue up through the ceiling (run 100114). The navmesh has those floors: a destination far steeper
// above or below the bot than across, with no collision floor at its height, is put on the navmesh nearest the bot's
// own height there.
void MovementAction::SnapFloatingDestination(float x, float y, float& z)
{
    if (bot->IsFlying() || bot->isSwimming() || bot->GetTransport() || bot->GetVehicle())
        return;
    float const dist2d = bot->GetExactDist2d(x, y);
    if (std::fabs(z - bot->GetPositionZ()) <= std::max(6.0f, dist2d))
        return;
    // The collision model alone: Map::GetHeight also returns the terrain over the dungeon, which is the very height
    // to be corrected here (none of these follows was snapped while it was asked, my-mac runs 100136-100141).
    float const floor =
        bot->GetMap()->GetMapCollisionData().GetStaticTree().getHeight(x, y, z + Z_OFFSET_FIND_HEIGHT, 10.0f);
    if (floor > INVALID_HEIGHT && std::fabs(floor - z) < 3.0f)
        return;
    dtNavMeshQuery const* query = bot->GetMap()->GetMapCollisionData().GetMMapData().GetNavMeshQuery();
    if (!query)
        return;
    float const point[3] = {y, bot->GetPositionZ(), x};
    float const extents[3] = {3.0f, NAVMESH_SNAP_HEIGHT, 3.0f};
    float closest[3] = {0.0f, 0.0f, 0.0f};
    dtQueryFilter const filter;
    dtPolyRef poly = 0;
    if (!dtStatusSucceed(query->findNearestPoly(point, extents, &filter, &poly, closest)) || !poly)
        return;
    if (std::fabs(closest[1] - bot->GetPositionZ()) > std::max(6.0f, 0.8f * dist2d))
        return;
    if (!sPlayerbotAIConfig.LogInGroupOnly || (bot->GetGroup() && botAI->HasGameClientMaster()))
        LOG_DEBUG("playerbots", "floor-guard bot={} action={} snapped dest=({:.1f},{:.1f}) z {:.1f}->{:.1f} (navmesh)",
                  bot->GetName(), getName(), x, y, z, closest[1]);
    z = closest[1];
}

// The core searches its own path for the point move, and where the navmesh has no polygon near the requested point it
// ends that path on the nearest one below: beside and under Ahn'kahet's ramp up to the Eyes of Taldaram, a follow to a
// spot 5-11 yd away on the ramp or the ledge at z -8..3 went off to the floor at z -32, the bot walked off the ledge
// and could not get back up (ak-run-2026-12-13 b15 realm 4, two followers; b5 realm 8). Our own path search had ended
// at the requested point. A short path ending far below both the requested point and the bot is a drop, not a way
// there: stop and leave the move undone; the next tick asks again for a spot further on.
bool MovementAction::SplineIntoPit(float z)
{
    // On a transport the spline is in the transport's coordinates.
    if (bot->movespline->Finalized() || bot->GetTransport())
        return false;
    G3D::Vector3 const end = bot->movespline->FinalDestination();
    if (end.z >= z - SPLINE_PIT_DEPTH || end.z >= bot->GetPositionZ() - SPLINE_PIT_DEPTH ||
        bot->GetExactDist2d(end.x, end.y) >= 30.0f)
        return false;
    if (!sPlayerbotAIConfig.LogInGroupOnly || (bot->GetGroup() && botAI->HasGameClientMaster()))
        LOG_DEBUG("playerbots", "floor-guard bot={} action={} spline into pit refused dest z {:.1f} spline end "
                  "({:.1f},{:.1f},{:.1f}) from z {:.1f}", bot->GetName(), getName(), z, end.x, end.y, end.z,
                  bot->GetPositionZ());
    // The point generator stays behind a bare stop and relaunches its path on the next speed change.
    bot->GetMotionMaster()->Clear();
    bot->StopMoving();
    return true;
}

// A destination z borrowed from a unit that stands inside the floor (Maexxna sits 3 yd under her web) sends the
// core's ground search below the surface: GetMapHeight starts only a collision height above z, misses the web
// at 302 and returns the pit floor 140 yd down, and the spline walks through the floor at run speed. When the
// search from the requested z lands far below it, search again from the bot's own level and keep that floor if it
// is the bot's floor. Start that search 5 yd up: a bot that already walked to her z stands inside the web too, and
// a search from its own z plus a collision height misses the surface the same way.
void MovementAction::LiftSunkenDestination(float x, float y, float& z)
{
    if (bot->IsFlying() || bot->isSwimming() || bot->GetTransport() || bot->GetVehicle())
        return;
    if (bot->GetExactDist2d(x, y) >= 30.0f)
        return;
    // Same probe the core runs on a player's spline end (UpdateAllowedPositionZ -> GetWaterOrGroundLevel starts a
    // fixed Z_OFFSET_FIND_HEIGHT up, not a collision height up).
    float const ground = bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, z + Z_OFFSET_FIND_HEIGHT, true, 50.0f);
    if (ground > INVALID_HEIGHT && z - ground <= 6.0f)
        return;
    float const botFloor =
        bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, std::max(z, bot->GetPositionZ()) + 5.0f, true, 50.0f);
    // 10 yd, not 6: a bot already half sunk into the web (an earlier move walked it part way down) stood more than
    // 6 yd under the surface it should be lifted to and fell through anyway (run 1792).
    if (botFloor <= INVALID_HEIGHT || botFloor <= z || std::fabs(botFloor - bot->GetPositionZ()) > 10.0f)
        return;
    if (!sPlayerbotAIConfig.LogInGroupOnly || (bot->GetGroup() && botAI->HasGameClientMaster()))
        LOG_DEBUG("playerbots", "floor-guard bot={} action={} lifted dest=({:.1f},{:.1f}) z {:.1f}->{:.1f} (ground from z {:.1f})",
                  bot->GetName(), getName(), x, y, z, botFloor, ground);
    z = botFloor;
}

void MovementAction::CreateWp(Player* wpOwner, float x, float y, float z, float o, uint32 entry, bool important)
{
    float dist = wpOwner->GetDistance(x, y, z);
    float delay = IN_MILLISECONDS * dist / wpOwner->GetSpeed(MOVE_RUN) + sPlayerbotAIConfig.ReactDelay;

    // if (!important)
    // delay *= 0.25;

    Creature* wpCreature = wpOwner->SummonCreature(entry, x, y, z - 1, o, TEMPSUMMON_TIMED_DESPAWN, delay);
    botAI->GetBot()->AddAura(246, wpCreature);

    if (!important)
        wpCreature->SetObjectScale(0.5f);
}

bool MovementAction::JumpTo(uint32 mapId, float x, float y, float z, MovementPriority priority)
{
    UpdateMovementState();
    if (!IsMovingAllowed())
        return false;

    if (IsDuplicateMove(x, y, z))
        return false;

    if (IsWaitingForLastMove(priority))
        return false;

    float speed = bot->GetSpeed(MOVE_RUN);
    MotionMaster& mm = *bot->GetMotionMaster();
    mm.Clear();
    mm.MoveJump(x, y, z, speed, speed, 1);
    RecordLastMovement(mapId, x, y, z, 1000, priority);
    return true;
}

bool MovementAction::MoveNear(uint32 mapId, float x, float y, float z, float distance, MovementPriority priority)
{
    float angle = GetFollowAngle();
    return MoveTo(mapId, x + cos(angle) * distance, y + sin(angle) * distance, z, false, false, false, false, priority);
}

bool MovementAction::MoveNear(WorldObject* target, float distance, MovementPriority priority)
{
    if (!target)
        return false;

    distance += target->GetCombatReach();

    float followAngle = GetFollowAngle();

    for (float angle = followAngle; angle <= followAngle + static_cast<float>(2 * M_PI);
         angle += static_cast<float>(M_PI / 4.f))
    {
        float x = target->GetPositionX() + cos(angle) * distance;
        float y = target->GetPositionY() + sin(angle) * distance;
        float z = target->GetPositionZ();
        // Clamp Z to the terrain under the offset point so we don't
        // hand PointMovementGenerator a Z that matches the target's
        // floor but not the sampled (x,y) — avoids straight-line
        // fallbacks through geometry.
        bot->UpdateAllowedPositionZ(x, y, z);

        if (!bot->IsWithinLOS(x, y, z))
            continue;

        bool moved = MoveTo(target->GetMapId(), x, y, z, false, false, false, false, priority);
        if (moved)
            return true;
    }

    return false;
}

bool MovementAction::MoveToLOS(WorldObject* target, bool ranged)
{
    if (!target)
        return false;

    float x = target->GetPositionX();
    float y = target->GetPositionY();
    float z = target->GetPositionZ();

    // Use standard PathGenerator to find a route.
    PathGenerator path(bot);
    path.CalculatePath(x, y, z, false);
    PathType type = path.GetPathType();
    if (type != PATHFIND_NORMAL && type != PATHFIND_INCOMPLETE)
        return false;

    if (!ranged)
        return MoveTo((Unit*)target, target->GetCombatReach());

    float dist = FLT_MAX;
    PositionInfo dest;

    if (!path.GetPath().empty())
    {
        for (auto& point : path.GetPath())
        {
            if (botAI->HasStrategy("debug move", BOT_STATE_NON_COMBAT))
                CreateWp(bot, point.x, point.y, point.z, 0.0, 2334);

            float distPoint = target->GetDistance(point.x, point.y, point.z);
            if (distPoint < dist && target->IsWithinLOS(point.x, point.y, point.z + bot->GetCollisionHeight()))
            {
                dist = distPoint;
                dest.Set(point.x, point.y, point.z, target->GetMapId());

                if (ranged)
                    break;
            }
        }
    }

    if (dest.isSet())
        return MoveTo(dest.mapId, dest.x, dest.y, dest.z);
    else
        botAI->TellError("All paths not in LOS");

    return false;
}

bool MovementAction::MoveTo(uint32 mapId, float x, float y, float z, bool /*idle*/, bool /*react*/, bool normal_only,
                            bool exact_waypoint, MovementPriority priority, bool lessDelay, bool backwards)
{
    LogTribunalMove(botAI, bot, getName(), "begin", mapId, x, y, z, priority);
    auto const reject = [&](char const* reason)
    {
        LogTribunalMove(botAI, bot, getName(), reason, mapId, x, y, z, priority);
        if (bot->GetMapId() == 599 && bot->IsInCombat() && getName() == "reach party member to heal" &&
            sLog->ShouldLog("playerbots.tribunaltaunt", LOG_LEVEL_TRACE))
        {
            LastMovement const& last = AI_VALUE(LastMovement&, "last movement");
            LOG_TRACE("playerbots.tribunaltaunt",
                      "tribunal-heal-move app_ms={} bot={} reason={} moving={} request={:.3f},{:.3f},{:.3f} "
                      "previous={:.3f},{:.3f},{:.3f} last_ms={} wait_ms={:.0f} priority={} previous_priority={} "
                      "issuer='{}'",
                      getMSTime(), bot->GetName(), reason, !bot->movespline->Finalized(), x, y, z,
                      last.lastMoveShort.GetPositionX(), last.lastMoveShort.GetPositionY(),
                      last.lastMoveShort.GetPositionZ(), last.msTime, last.lastdelayTime, uint32(priority),
                      uint32(last.priority), last.issuer);
        }
        return false;
    };
    auto const accept = [&](char const* route, float endZ)
    {
        LogTribunalMove(botAI, bot, getName(), route, mapId, x, y, endZ, priority);
        return true;
    };

    UpdateMovementState();
    if (!IsMovingAllowed())
        return reject("movement_blocked");
    if (IsDuplicateMove(x, y, z))
        return reject("duplicate_destination");
    if (IsWaitingForLastMove(priority))
        return reject("previous_move_pending");

    // Floor-level guard. A short move whose destination sits far above or below the bot is almost always the
    // navmesh/vmap snapping the point to another floor (a pit under a ledge, a ramp overhead): on heroic
    // Anub'arak six bots walked backwards off the platform at MOVE_RUN_BACK speed because "flee" asked for a point
    // 5 yd away whose z came back 100+ yd lower. Real stairs within 30 yd rarely climb more than 0.8 yd per yd.
    SnapFloatingDestination(x, y, z);
    LiftSunkenDestination(x, y, z);
    if (!IsSameFloorDestination(x, y, z))
        return (StepTowardsNavmesh(x, y, z) && accept("accepted_floor_recovery", z)) || reject("floor_recovery_failed");

    bool generatePath = !bot->IsFlying() && !bot->isSwimming();
    bool disableMoveSplinePath =
        sPlayerbotAIConfig.DisableMoveSplinePath >= 2 ||
        (sPlayerbotAIConfig.DisableMoveSplinePath == 1 && bot->InBattleground());
    if (Vehicle* vehicle = bot->GetVehicle())
    {
        VehicleSeatEntry const* seat = vehicle->GetSeatForPassenger(bot);
        Unit* vehicleBase = vehicle->GetBase();
        generatePath = !vehicleBase || !vehicleBase->CanFly();
        if (!vehicleBase || !seat || !seat->CanControl())  // is passenger and cant move anyway
            return reject("vehicle_control");

        float distance = vehicleBase->GetExactDist(x, y, z);  // use vehicle distance, not bot
        if (distance > 0.01f)
        {
            DoMovePoint(vehicleBase, x, y, z, generatePath, backwards);
            float speed = backwards ? vehicleBase->GetSpeed(MOVE_RUN_BACK) : vehicleBase->GetSpeed(MOVE_RUN);
            float delay = IN_MILLISECONDS * (distance / speed);
            if (lessDelay)
            {
                delay -= botAI->GetReactDelay();
            }
            delay = std::max(.0f, delay);
            delay = std::min((float)sPlayerbotAIConfig.MaxWaitForMove, delay);
            RecordLastMovement(mapId, x, y, z, delay, priority);
            LogIngvarMove(botAI, bot, getName(), mapId, x, y, z, priority, "vehicle");
            return accept("accepted_vehicle", z);
        }
    }
    else if (exact_waypoint || disableMoveSplinePath || !generatePath)
    {
        float distance = bot->GetExactDist(x, y, z);
        if (distance > 0.01f)
        {
            if (bot->IsSitState())
                bot->SetStandState(UNIT_STAND_STATE_STAND);

            // bot->CastStop();

            DoMovePoint(bot, x, y, z, generatePath, backwards);
            float delay = IN_MILLISECONDS * MoveDelay(distance, backwards);
            if (lessDelay)
            {
                delay -= botAI->GetReactDelay();
            }
            delay = std::max(.0f, delay);
            delay = std::min((float)sPlayerbotAIConfig.MaxWaitForMove, delay);
            RecordLastMovement(mapId, x, y, z, delay, priority);
            LogIngvarMove(botAI, bot, getName(), mapId, x, y, z, priority, "direct");
            return accept("accepted_direct", z);
        }
    }
    else
    {
        float modifiedZ;
        Movement::PointsArray path =
            SearchForBestPath(x, y, z, modifiedZ, sPlayerbotAIConfig.MaxMovementSearchTime, normal_only);
        // No path at all: the same way back to the navmesh. In a side pocket of the cave before Amanitar, where the
        // tank had chased a beast, every move back to the route found no path and the run stood still (Ahn'kahet,
        // run 2094).
        if (modifiedZ == INVALID_HEIGHT)
            return (StepTowardsNavmesh(x, y, z) && accept("accepted_path_recovery", z)) ||
                   reject("path_recovery_failed");
        // The path ends well below a floor that exists where the move was asked for: the navmesh lacks that floor
        // (the Nexus' bridge to Telestra is walkable in the collision model but not in the navmesh) and the path
        // takes the pit under it. The tank followed such paths down to 34 yd below the bridge and the group wiped
        // on the pack above (run 1817). Walk straight along the floor when it is near and in sight; otherwise
        // keep the path - refusing it stalled Utgarde Keep's leader at a portcullis before Ingvar (run 1850).
        // Only a path that also goes down from where the bot stands: a partial path that stays on the bot's floor
        // on the way up a staircase is progress (Utgarde Keep's stairs to the upper floor, run 1846).
        // A path ending far below both the destination and the bot goes under the map: Ahn'kahet's collision
        // model has no floor to test against there, and a follower took a navmesh path from the hall at z -3 to z
        // -223 and stayed under the world (run 1967). No staircase drops 30 yd below both of its ends.
        // Only where the collision model has no floor at the destination: Utgarde Keep's portcullis before Ingvar
        // has a path ending 90 yd low that walks fine, and refusing it stalled the run there (run 2008, as 1850).
        // A floor found far below the destination is none either: with no collision model the height search falls
        // back to the terrain under the instance, and the tank walked from the ramp at z -6 to z -132 there
        // (Ahn'kahet, run 2019).
        float const destinationFloor =
            bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, z + Z_OFFSET_FIND_HEIGHT, true, 10.0f);
        if (modifiedZ < z - PATH_UNDER_MAP_DEPTH && modifiedZ < bot->GetPositionZ() - PATH_UNDER_MAP_DEPTH &&
            (destinationFloor <= INVALID_HEIGHT || destinationFloor < z - PATH_UNDER_MAP_DEPTH))
        {
            if (!sPlayerbotAIConfig.LogInGroupOnly || (bot->GetGroup() && botAI->HasGameClientMaster()))
                LOG_DEBUG("playerbots", "floor-guard bot={} action={} path under the map refused dest=({:.1f},{:.1f},"
                          "{:.1f}) path z {:.1f}", bot->GetName(), getName(), x, y, z, modifiedZ);
            return reject("path_under_map");
        }
        if (modifiedZ < z - 6.0f && modifiedZ < bot->GetPositionZ() - 2.0f)
        {
            float const floor =
                bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, z + Z_OFFSET_FIND_HEIGHT, true, 10.0f);
            if (floor > INVALID_HEIGHT && std::fabs(floor - z) < 3.0f)
            {
                // A climb no steeper than a staircase: Utgarde Keep's ramp rises 11 yd over 32 yd (run 1847).
                bool const direct = bot->GetExactDist(x, y, floor) < 60.0f &&
                                    std::fabs(bot->GetPositionZ() - floor) <=
                                        0.8f * bot->GetExactDist2d(x, y) + 2.0f &&
                                    bot->IsWithinLOS(x, y, floor + 2.0f);
                if (!sPlayerbotAIConfig.LogInGroupOnly || (bot->GetGroup() && botAI->HasGameClientMaster()))
                    LOG_DEBUG("playerbots", "floor-guard bot={} action={} path ends below floor dest=({:.1f},{:.1f}) "
                              "z {:.1f} path z {:.1f} -> {}", bot->GetName(), getName(), x, y, z, modifiedZ,
                              direct ? "direct" : "path kept");
                if (direct)
                {
                    if (bot->IsSitState())
                        bot->SetStandState(UNIT_STAND_STATE_STAND);
                    DoMovePoint(bot, x, y, floor, false, backwards);
                    float const distance = bot->GetExactDist(x, y, floor);
                    float delay = 1000.0f * MoveDelay(distance, backwards);
                    if (lessDelay)
                        delay -= botAI->GetReactDelay();
                    delay = std::min((float)sPlayerbotAIConfig.MaxWaitForMove, std::max(.0f, delay));
                    RecordLastMovement(mapId, x, y, floor, delay, priority);
                    return accept("accepted_floor_direct", floor);
                }
            }
        }
        if (!IsSameFloorDestination(x, y, modifiedZ, true))
            return reject("resolved_floor_rejected");
        float distance = bot->GetExactDist(x, y, modifiedZ);
        if (distance > 0.01f)
        {
            if (bot->IsSitState())
                bot->SetStandState(UNIT_STAND_STATE_STAND);

            // bot->CastStop();

            DoMovePoint(bot, x, y, modifiedZ, generatePath, backwards);
            if (SplineIntoPit(modifiedZ))
                return reject("spline_into_pit");
            float delay = IN_MILLISECONDS * MoveDelay(distance, backwards);
            if (lessDelay)
            {
                delay -= botAI->GetReactDelay();
            }
            delay = std::max(.0f, delay);
            delay = std::min((float)sPlayerbotAIConfig.MaxWaitForMove, delay);
            RecordLastMovement(mapId, x, y, modifiedZ, delay, priority);
            LogIngvarMove(botAI, bot, getName(), mapId, x, y, modifiedZ, priority, "path");
            return accept("accepted_path", modifiedZ);
        }
    }

    return reject("no_movement_dispatched");
    //
    // // LOG_DEBUG("playerbots", "IsMovingAllowed {}", IsMovingAllowed());
    // bot->AddUnitMovementFlag()

    // bool isVehicle = false;
    // Unit* mover = bot;
    // if (Vehicle* vehicle = bot->GetVehicle())
    // {
    //     VehicleSeatEntry const* seat = vehicle->GetSeatForPassenger(bot);
    //     LOG_DEBUG("playerbots", "!seat || !seat->CanControl() {}", !seat || !seat->CanControl());
    //     if (!seat || !seat->CanControl())
    //         return false;

    //     isVehicle = true;
    //     mover = vehicle->GetBase();
    // }

    // bool detailedMove = botAI->AllowActivity(DETAILED_MOVE_ACTIVITY);
    // if (!detailedMove)
    // {
    //     time_t now = time(nullptr);
    //     if (AI_VALUE(LastMovement&, "last movement").nextTeleport > now) // We can not teleport yet. Wait.
    //     {
    //         LOG_DEBUG("playerbots", "AI_VALUE(LastMovement&, \"last movement\").nextTeleport > now");
    //         botAI->SetNextCheckDelay(
    //             (AI_VALUE(LastMovement&, "last movement").nextTeleport - now) * IN_MILLISECONDS);
    //         return true;
    //     }
    // }

    // float minDist = sPlayerbotAIConfig.TargetPosRecalcDistance; //Minium distance a bot should move.
    // float maxDist = sPlayerbotAIConfig.ReactDistance;           //Maxium distance a bot can move in one single
    // action. float originalZ = z;                                        // save original destination height to check
    // if bot needs to fly up

    // bool generatePath = !bot->IsFlying() && !bot->HasUnitMovementFlag(MOVEMENTFLAG_SWIMMING) && !bot->IsInWater() &&
    // !bot->IsUnderWater(); if (generatePath)
    // {
    //     z += CONTACT_DISTANCE;
    //     mover->UpdateAllowedPositionZ(x, y, z);
    // }

    // if (!isVehicle && !IsMovingAllowed() && bot->isDead())
    // {
    //     bot->StopMoving();
    //     LOG_DEBUG("playerbots", "!isVehicle && !IsMovingAllowed() && bot->isDead()");
    //     return false;
    // }

    // if (!isVehicle && bot->isMoving() && !IsMovingAllowed())
    // {
    //     if (!bot->HasUnitState(UNIT_STATE_IN_FLIGHT))
    //         bot->StopMoving();
    //     LOG_DEBUG("playerbots", "!isVehicle && bot->isMoving() && !IsMovingAllowed()");
    //     return false;
    // }

    // LastMovement& lastMove = *context->GetValue<LastMovement&>("last movement");

    // WorldPosition startPosition = WorldPosition(bot);             //Current location of the bot
    // WorldPosition endPosition = WorldPosition(mapId, x, y, z, 0); //The requested end location
    // WorldPosition movePosition;                                   //The actual end location

    // float totalDistance = startPosition.distance(endPosition);    //Total distance to where we want to go
    // float maxDistChange = totalDistance * 0.1;                    //Maximum change between previous destination
    // before needing a recalulation

    // if (totalDistance < minDist)
    // {
    //     if (lastMove.lastMoveShort.distance(endPosition) < maxDistChange)
    //         AI_VALUE(LastMovement&, "last movement").clear();

    //     mover->StopMoving();
    //     LOG_DEBUG("playerbots", "totalDistance < minDist");
    //     return false;
    // }

    // TravelPath movePath;

    // if (lastMove.lastMoveShort.distance(endPosition) < maxDistChange &&
    // startPosition.distance(lastMove.lastMoveShort) < maxDist) //The last short movement was to the same place we want
    // to move now.
    //     movePosition = endPosition;
    // else if (!lastMove.lastPath.empty() && lastMove.lastPath.getBack().distance(endPosition) < maxDistChange) //The
    // last long movement was to the same place we want to move now.
    // {
    //     movePath = lastMove.lastPath;
    // }
    // else
    // {
    //     movePosition = endPosition;

    //     if (startPosition.GetMapId() != endPosition.GetMapId() || totalDistance > maxDist)
    //     {
    //         if (!TravelNodeMap::instance().getNodes().empty() && !bot->InBattleground())
    //         {
    //             if (sPlayerbotAIConfig.TweakValue)
    //             {
    //                 if (lastMove.future.valid())
    //                 {
    //                     movePath = lastMove.future.get();
    //                 }
    //                 else
    //                 {
    //                     lastMove.future = std::async(&TravelNodeMap::getFullPath, startPosition, endPosition, bot);
    //                     LOG_DEBUG("playerbots", "lastMove.future = std::async(&TravelNodeMap::getFullPath,
    //                     startPosition, endPosition, bot);"); return true;
    //                 }
    //             }
    //             else
    //                 movePath = TravelNodeMap::instance().getFullPath(startPosition, endPosition, bot);

    //             if (movePath.empty())
    //             {
    //                 //We have no path. Beyond 450yd the standard PathGenerator will probably move the wrong way.
    //                 if (ServerFacade::instance().IsDistanceGreaterThan(totalDistance, maxDist * 3))
    //                 {
    //                     movePath.clear();
    //                     movePath.addPoint(endPosition);
    //                     AI_VALUE(LastMovement&, "last movement").setPath(movePath);

    //                     bot->StopMoving();
    //                     if (botAI->HasStrategy("debug move", BOT_STATE_NON_COMBAT))
    //                         botAI->TellMasterNoFacing("I have no path");
    //                     LOG_DEBUG("playerbots", "ServerFacade::instance().IsDistanceGreaterThan(totalDistance, maxDist * 3)");
    //                     return false;
    //                 }

    //                 movePosition = endPosition;
    //             }
    //         }
    //         else
    //         {
    //             //Use standard PathGenerator to find a route.
    //             movePosition = endPosition;
    //         }
    //     }
    // }

    // if (movePath.empty() && movePosition.distance(startPosition) > maxDist)
    // {
    //     //Use standard PathGenerator to find a route.
    //     PathGenerator path(mover);
    //     path.CalculatePath(movePosition.GetPositionX(), movePosition.GetPositionY(), movePosition.GetPositionZ(), false);
    //     PathType type = path.GetPathType();
    //     Movement::PointsArray const& points = path.GetPath();
    //     movePath.addPath(startPosition.fromPointsArray(points));
    // }

    // if (!movePath.empty())
    // {
    //     if (movePath.makeShortCut(startPosition, maxDist))
    //         if (botAI->HasStrategy("debug move", BOT_STATE_NON_COMBAT))
    //             botAI->TellMasterNoFacing("Found a shortcut.");

    //     if (movePath.empty())
    //     {
    //         AI_VALUE(LastMovement&, "last movement").setPath(movePath);

    //         if (botAI->HasStrategy("debug move", BOT_STATE_NON_COMBAT))
    //             botAI->TellMasterNoFacing("Too far from path. Rebuilding.");
    //         LOG_DEBUG("playerbots", "movePath.empty()");
    //         return true;
    //     }

    //     TravelNodePathType pathType;
    //     uint32 entry;
    //     movePosition = movePath.getNextPoint(startPosition, maxDist, pathType, entry);

    //     if (pathType == TravelNodePathType::portal) // && !botAI->isRealPlayer())
    //     {
    //         //Log bot movement
    //         if (sPlayerbotAIConfig.HasLog("bot_movement.csv"))
    //         {
    //             WorldPosition telePos;
    //             if (entry)
    //             {
    //                 if (AreaTriggerTeleport const* at = sObjectMgr->GetAreaTriggerTeleport(entry))
    //                     telePos = WorldPosition(at->target_mapId, at->target_X, at->target_Y, at->target_Z,
    //                     at->target_Orientation);
    //             }
    //             else
    //                 telePos = movePosition;

    //             std::ostringstream out;
    //             out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
    //             out << bot->GetName() << ",";
    //             if (telePos && telePos.GetExactDist(movePosition) > 0.001)
    //                 startPosition.printWKT({ startPosition, movePosition, telePos }, out, 1);
    //             else
    //                 startPosition.printWKT({ startPosition, movePosition }, out, 1);

    //             out << std::to_string(bot->getRace()) << ",";
    //             out << std::to_string(bot->getClass()) << ",";
    //             out << bot->GetLevel() << ",";
    //             out << (entry ? -1 : entry);

    //             sPlayerbotAIConfig.Log("bot_movement.csv", out.str().c_str());
    //         }

    //         if (entry)
    //         {
    //             AI_VALUE(LastMovement&, "last area trigger").lastAreaTrigger = entry;
    //         }
    //         else
    //         {
    //             LOG_DEBUG("playerbots", "!entry");
    //             return bot->TeleportTo(movePosition.GetMapId(), movePosition.GetPositionX(), movePosition.GetPositionY(),
    //             movePosition.GetPositionZ(), movePosition.GetOrientation(), 0);
    //         }
    //     }

    //     if (pathType == TravelNodePathType::transport && entry)
    //     {
    //         if (!bot->GetTransport())
    //         {
    //             for (auto& transport : movePosition.getTransports(entry))
    //                 if (movePosition.sqDistance2d(WorldPosition((WorldObject*)transport)) < 5 * 5)
    //                     transport->AddPassenger(bot, true);
    //         }
    //         WaitForReach(100.0f);
    //         LOG_DEBUG("playerbots", "pathType == TravelNodePathType::transport && entry");
    //         return true;
    //     }

    //     if (pathType == TravelNodePathType::flightPath && entry)
    //     {
    //         if (TaxiPathEntry const* tEntry = sTaxiPathStore.LookupEntry(entry))
    //         {
    //             Creature* unit = nullptr;

    //             if (!bot->m_taxi.IsTaximaskNodeKnown(tEntry->from))
    //             {
    //                 GuidVector npcs = AI_VALUE(GuidVector, "nearest npcs");
    //                 for (GuidVector::iterator i = npcs.begin(); i != npcs.end(); i++)
    //                 {
    //                     Creature* unit = bot->GetNPCIfCanInteractWith(*i, UNIT_NPC_FLAG_FLIGHTMASTER);
    //                     if (!unit)
    //                         continue;

    //                     bot->GetSession()->SendLearnNewTaxiNode(unit);

    //                     unit->SetFacingTo(unit->GetAngle(bot));
    //                 }
    //             }

    //             uint32 botMoney = bot->GetMoney();
    //             if (botAI->HasCheat(BotCheatMask::gold))
    //             {
    //                 bot->SetMoney(10000000);
    //             }

    //             bool goTaxi = bot->ActivateTaxiPathTo({ tEntry->from, tEntry->to }, unit, 1);

    //             if (botAI->HasCheat(BotCheatMask::gold))
    //                 bot->SetMoney(botMoney);
    //             LOG_DEBUG("playerbots", "goTaxi");
    //             return goTaxi;
    //         }
    //     }

    //     // if (pathType == TravelNodePathType::teleportSpell && entry)
    //     // {
    //     //     if (entry == 8690)
    //     //     {
    //     //         if (!bot->GetSpellHistory()->HasCooldown(8690))
    //     //         {
    //     //             return botAI->DoSpecificAction("hearthstone", Event("move action"));
    //     //         }
    //     //         else
    //     //         {
    //     //             movePath.clear();
    //     //             AI_VALUE(LastMovement&, "last movement").setPath(movePath);
    //     //             LOG_DEBUG("playerbots", "bot->GetSpellHistory()->HasCooldown(8690)");
    //     //             return false;
    //     //         }
    //     //     }
    //     // }

    //     //if (!isTransport && bot->GetTransport())
    //     //    bot->GetTransport()->RemovePassenger(bot);
    // }

    // AI_VALUE(LastMovement&, "last movement").setPath(movePath);

    // if (!movePosition || movePosition.GetMapId() != bot->GetMapId())
    // {
    //     movePath.clear();
    //     AI_VALUE(LastMovement&, "last movement").setPath(movePath);

    //     if (botAI->HasStrategy("debug move", BOT_STATE_NON_COMBAT))
    //         botAI->TellMasterNoFacing("No point. Rebuilding.");
    //     LOG_DEBUG("playerbots", "!movePosition || movePosition.GetMapId() != bot->GetMapId()");
    //     return false;
    // }

    // if (movePosition.distance(startPosition) > maxDist)
    // {
    //     //Use standard pathfinder to find a route.
    //     PathGenerator path(mover);
    //     path.CalculatePath(movePosition.getX(), movePosition.getY(), movePosition.getZ(), false);
    //     PathType type = path.GetPathType();
    //     Movement::PointsArray const& points = path.GetPath();
    //     movePath.addPath(startPosition.fromPointsArray(points));
    //     TravelNodePathType pathType;
    //     uint32 entry;
    //     movePosition = movePath.getNextPoint(startPosition, maxDist, pathType, entry);
    // }

    // if (movePosition == WorldPosition())
    // {
    //     movePath.clear();

    //     AI_VALUE(LastMovement&, "last movement").setPath(movePath);

    //     if (botAI->HasStrategy("debug move", BOT_STATE_NON_COMBAT))
    //         botAI->TellMasterNoFacing("No point. Rebuilding.");

    //     return false;
    // }

    // //Visual waypoints
    // if (botAI->HasStrategy("debug move", BOT_STATE_NON_COMBAT))
    // {
    //     if (!movePath.empty())
    //     {
    //         float cx = x;
    //         float cy = y;
    //         float cz = z;
    //         for (auto i : movePath.getPath())
    //         {
    //             CreateWp(bot, i.point.GetPositionX(), i.point.GetPositionY(), i.point.GetPositionZ(), 0.f, 2334);

    //             cx = i.point.GetPositionX();
    //             cy = i.point.GetPositionY();
    //             cz = i.point.GetPositionZ();
    //         }
    //     }
    //     else
    //         CreateWp(bot, movePosition.GetPositionX(), movePosition.GetPositionY(), movePosition.GetPositionZ(), 0, 2334, true);
    // }

    // //Log bot movement
    // if (sPlayerbotAIConfig.HasLog("bot_movement.csv") && lastMove.lastMoveShort.GetExactDist(movePosition) > 0.001)
    // {
    //     std::ostringstream out;
    //     out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
    //     out << bot->GetName() << ",";
    //     startPosition.printWKT({ startPosition, movePosition }, out, 1);
    //     out << std::to_string(bot->getRace()) << ",";
    //     out << std::to_string(bot->getClass()) << ",";
    //     out << bot->GetLevel();
    //     out << 0;

    //     sPlayerbotAIConfig.Log("bot_movement.csv", out.str().c_str());
    // }
    // // LOG_DEBUG("playerbots", "({}, {}) -> ({}, {})", startPosition.GetPositionX(), startPosition.GetPositionY(),
    // movePosition.GetPositionX(), movePosition.GetPositionY()); if (!react)
    //     if (totalDistance > maxDist)
    //         WaitForReach(startPosition.distance(movePosition) - 10.0f);
    //     else
    //         WaitForReach(startPosition.distance(movePosition));

    // if (!isVehicle)
    // {
    //     bot->HandleEmoteCommand(0);
    //     if (bot->IsSitState())
    //         bot->SetStandState(UNIT_STAND_STATE_STAND);

    //     bot->CastStop();

    //  /* Why do we do this?
    // if (lastMove.lastMoveShort.distance(movePosition) < minDist)
    // {
    //     bot->StopMoving();
    //     bot->GetMotionMaster()->Clear();
    // }
    // */

    // // Clean movement if not already moving the same way.
    // // if (mover->GetMotionMaster()->GetCurrentMovementGeneratorType() != POINT_MOTION_TYPE)
    // // {
    // //     mover->StopMoving();
    // //     mover->GetMotionMaster()->Clear();
    // // }
    // // else
    // // {
    // //     mover->GetMotionMaster()->GetDestination(x, y, z);
    // //     if (movePosition.distance(WorldPosition(movePosition.GetMapId(), x, y, z, 0)) > minDist)
    // //     {
    // //         mover->StopMoving();
    // //         mover->GetMotionMaster()->Clear();
    // //     }
    // // }

    // if (totalDistance > maxDist && !detailedMove && !botAI->HasPlayerNearby(&movePosition)) // Why walk if you can
    // fly?
    // {
    //     time_t now = time(nullptr);

    //     AI_VALUE(LastMovement&, "last movement").nextTeleport = now +
    //     (time_t)MoveDelay(startPosition.distance(movePosition)); LOG_DEBUG("playerbots", "totalDistance > maxDist &&
    //     !detailedMove && !botAI->HasPlayerNearby(&movePosition)"); return bot->TeleportTo(movePosition.GetMapId(),
    //     movePosition.GetPositionX(), movePosition.GetPositionY(), movePosition.GetPositionZ(), startPosition.getAngleTo(movePosition));
    // }

    // // walk if master walks and is close
    // bool masterWalking = false;
    // if (botAI->GetMaster())
    // {
    //     if (botAI->GetMaster()->m_movementInfo.HasMovementFlag(MOVEMENTFLAG_WALKING) &&
    //     ServerFacade::instance().GetDistance2d(bot, botAI->GetMaster()) < 20.0f)
    //         masterWalking = true;
    // }

    // if (masterWalking)
    //     bot->SetWalk(true);

    // bot->SendMovementFlagUpdate();
    // // LOG_DEBUG("playerbots", "normal move? {} {} {}",
    // !bot->HasAuraType(SPELL_AURA_MOD_INCREASE_MOUNTED_FLIGHT_SPEED) && !bot->HasAuraType(SPELL_AURA_FLY),
    // //     bot->HasUnitFlag(UNIT_FLAG_DISABLE_MOVE), bot->getStandState());
    // if (!bot->HasAuraType(SPELL_AURA_MOD_INCREASE_MOUNTED_FLIGHT_SPEED) && !bot->HasAuraType(SPELL_AURA_FLY))
    // {
    //     bot->SetWalk(masterWalking);
    //     bot->GetMotionMaster()->MovePoint(movePosition.GetMapId(), movePosition.GetPositionX(), movePosition.GetPositionY(),
    //     movePosition.GetPositionZ(), generatePath); WaitForReach(startPosition.distance(movePosition));
    //     // LOG_DEBUG("playerbots", "Movepoint to ({}, {})", movePosition.GetPositionX(), movePosition.GetPositionY());
    // }
    // else
    // {
    //     bool needFly = false;
    //     bool needLand = false;
    //     bool isFly = bot->IsFlying();

    //     if (!isFly && originalZ > bot->GetPositionZ() && (originalZ - bot->GetPositionZ()) > 5.0f)
    //         needFly = true;

    //     if (needFly && !isFly)
    //     {
    //         WorldPacket data(SMSG_SPLINE_MOVE_SET_FLYING, 9);
    //         data << bot->GetPackGUID();
    //         bot->SendMessageToSet(&data, true);

    //         if (!bot->m_movementInfo.HasMovementFlag(MOVEMENTFLAG_FLYING))
    //             bot->m_movementInfo.AddMovementFlag(MOVEMENTFLAG_FLYING);

    //         if (!bot->m_movementInfo.HasMovementFlag(MOVEMENTFLAG_DISABLE_GRAVITY))
    //             bot->m_movementInfo.AddMovementFlag(MOVEMENTFLAG_DISABLE_GRAVITY);
    //     }

    //     if (isFly)
    //     {
    //         float ground = bot->GetPositionZ();
    //         float height = bot->GetMap()->GetWaterOrGroundLevel(bot->GetPositionX(), bot->GetPositionY(),
    //         bot->GetPositionZ(), ground); if (bot->GetPositionZ() > originalZ && (bot->GetPositionZ() - originalZ
    //         < 5.0f) && (fabs(originalZ - ground) < 5.0f))
    //             needLand = true;

    //         if (needLand)
    //         {
    //             WorldPacket data(SMSG_SPLINE_MOVE_UNSET_FLYING, 9);
    //             data << bot->GetPackGUID();
    //             bot->SendMessageToSet(&data, true);

    //             if (bot->m_movementInfo.HasMovementFlag(MOVEMENTFLAG_FLYING))
    //                 bot->m_movementInfo.RemoveMovementFlag(MOVEMENTFLAG_FLYING);

    //             if (bot->m_movementInfo.HasMovementFlag(MOVEMENTFLAG_DISABLE_GRAVITY))
    //                 bot->m_movementInfo.RemoveMovementFlag(MOVEMENTFLAG_DISABLE_GRAVITY);
    //         }
    //     }

    //     bot->GetMotionMaster()->MovePoint(movePosition.GetMapId(), Position(movePosition.GetPositionX(), movePosition.GetPositionY(),
    //     movePosition.GetPositionZ(), 0.f)); WaitForReach(startPosition.distance(movePosition)); LOG_DEBUG("playerbots",
    //     "Movepoint to ({}, {})", movePosition.GetPositionX(), movePosition.GetPositionY());
    // }

    // AI_VALUE(LastMovement&, "last movement").setShort(movePosition);

    // if (!idle)
    //     ClearIdleState();

    // LOG_DEBUG("playerbots", "return true in the end");
    // return true;
}

bool MovementAction::MoveTo(WorldObject* target, float distance, MovementPriority priority)
{
    if (!IsMovingAllowed(target))
        return false;

    float bx = bot->GetPositionX();
    float by = bot->GetPositionY();
    float bz = bot->GetPositionZ();

    float tz = target->GetPositionZ();

    float distanceToTarget = bot->GetDistance(target);
    float angle = bot->GetAngle(target);
    float needToGo = distanceToTarget - distance;

    float maxDistance = sPlayerbotAIConfig.SpellDistance;
    if (needToGo > 0 && needToGo > maxDistance)
        needToGo = maxDistance;
    else if (needToGo < 0 && needToGo < -maxDistance)
        needToGo = -maxDistance;

    float dx = cos(angle) * needToGo + bx;
    float dy = sin(angle) * needToGo + by;
    // Start from a seed Z between bot and target, then clamp to the
    // terrain under (dx,dy). Linear interpolation alone ignores hills
    // between the two units and fed PointMovementGenerator a Z that
    // could be well above/below ground, triggering straight-line
    // fallbacks through walls.
    float dz;
    if (distanceToTarget > CONTACT_DISTANCE)
        dz = bz + (tz - bz) * (needToGo / distanceToTarget);
    else
        dz = tz;
    float const seedZ = dz;
    bot->UpdateAllowedPositionZ(dx, dy, dz);
    // Where the collision model has no floor - Drak'Tharon Keep's stairs up from King Dred - the clamp finds one far
    // below (z -131 under a follower at z 55); every follow step was then refused as a fall and the follower stood
    // 183 yd behind the group (my-mac run100056). Keep the seed and let the path search put it on the navmesh.
    if (dz < seedZ - PATH_UNDER_MAP_DEPTH)
        dz = seedZ;
    return MoveTo(target->GetMapId(), dx, dy, dz, false, false, false, false, priority);
}

bool MovementAction::ReachCombatTo(Unit* target, float distance)
{
    auto const trace = [&](bool moved, char const* stage, uint32 pathType = 0)
    {
        if (bot->GetMapId() == 599 && bot->IsInCombat() && getName() == "reach party member to heal" &&
            sLog->ShouldLog("playerbots.tribunaltaunt", LOG_LEVEL_TRACE))
            LOG_TRACE("playerbots.tribunaltaunt",
                      "tribunal-heal-reach app_ms={} bot={} target={} stage={} moved={} moving={} "
                      "dist={:.2f} range={:.2f} los={} path_type={}",
                      getMSTime(), bot->GetName(), target ? target->GetName() : "none", stage, moved,
                      !bot->movespline->Finalized(), target ? bot->GetExactDist(target) : -1.0f, distance,
                      target && bot->IsInMap(target) && bot->IsWithinLOSInMap(target), pathType);
        return moved;
    };
    if (!IsMovingAllowed(target))
        return trace(false, "movement_blocked");

    float tx = target->GetPositionX();
    float ty = target->GetPositionY();
    float tz = target->GetPositionZ();

    float targetOrientation = target->GetOrientation();

    float deltaAngle = Position::NormalizeOrientation(targetOrientation - target->GetAngle(bot));
    if (deltaAngle > M_PI)
        deltaAngle -= 2.0f * M_PI;  // -PI..PI
    // if target is moving forward and moving far away, predict the position
    bool behind = fabs(deltaAngle) > M_PI_2;
    if (target->HasUnitMovementFlag(MOVEMENTFLAG_FORWARD) && behind)
    {
        float predictDis = std::min(3.0f, target->GetObjectSize() * 2);
        tx += cos(target->GetOrientation()) * predictDis;
        ty += sin(target->GetOrientation()) * predictDis;
        if (!target->GetMap()->CheckCollisionAndGetValidCoords(target, target->GetPositionX(), target->GetPositionY(),
                                                               target->GetPositionZ(), tx, ty, tz))
        {
            tx = target->GetPositionX();
            ty = target->GetPositionY();
            tz = target->GetPositionZ();
        }
    }
    float combatDistance = bot->GetCombatReach() + target->GetCombatReach();
    distance += combatDistance;

    if (bot->GetExactDist(tx, ty, tz) <= distance)
        return trace(false, "inside_requested_range");

    PathGenerator path(bot);
    path.CalculatePath(tx, ty, tz, false);
    PathType type = path.GetPathType();
    int typeOk = PATHFIND_NORMAL | PATHFIND_INCOMPLETE | PATHFIND_SHORTCUT;
    if (!(type & typeOk))
        return trace(false, "path_type_rejected", uint32(type));
    float shortenTo = distance;

    // Avoid walking too far when moving towards each other
    float disToGo = bot->GetExactDist(tx, ty, tz) - distance;
    if (disToGo >= 6.0f)
        shortenTo = disToGo / 2 + distance;

    // if (bot->GetExactDist(tx, ty, tz) <= shortenTo)
    //     return false;

    path.ShortenPathUntilDist(G3D::Vector3(tx, ty, tz), shortenTo);
    G3D::Vector3 endPos = path.GetPath().back();
    // The core leaves the path whole when its start cannot see down it, round a bend or over a slope, and a caster
    // walked up to the mob itself (Pit of Saron tunnel, r79 lfull793 realm 7). Stop at the first spot on the way in
    // range and in sight.
    G3D::Vector3 const goal(tx, ty, tz);
    bool const whole = shortenTo > 10.0f && (endPos - goal).length() < shortenTo - 3.0f;
    if (whole)
    {
        // The third yard in a row, as in WalkIntoSight: at the very edge a yard moved by the target breaks the cast.
        Movement::PointsArray const& points = path.GetPath();
        uint32 seen = 0;
        for (std::size_t i = 1; i < points.size() && seen < 3; ++i)
        {
            G3D::Vector3 const leg = points[i] - points[i - 1];
            for (float along = 0.0f; along < leg.length() && seen < 3; along += 1.0f)
            {
                G3D::Vector3 const spot = points[i - 1] + leg.direction() * along;
                bool const sees = (spot - goal).length() <= shortenTo &&
                                  bot->GetMap()->isInLineOfSight(spot.x, spot.y, spot.z + bot->GetCollisionHeight(),
                                                                 tx, ty, tz + target->GetCollisionHeight(),
                                                                 bot->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS,
                                                                 VMAP::ModelIgnoreFlags::Nothing);
                seen = sees ? seen + 1 : 0;
                if (seen == 3)
                    endPos = spot;
            }
        }
    }
    bool const moved = MoveTo(target->GetMapId(), endPos.x, endPos.y, endPos.z, false, false, false, false,
                              MovementPriority::MOVEMENT_COMBAT, true);
    if (whole && moved)
        LOG_DEBUG("playerbots", "reach-shorten bot={} action={} target={} range={:.1f} stop={:.1f}", bot->GetName(),
                  getName(), target->GetName(), shortenTo, (endPos - goal).length());
    if (target->GetEntry() == INGVAR_THE_PLUNDERER_ENTRY)
    {
        LOG_DEBUG("playerbots", "Ingvar diagnostic: reach-melee bot={} moved={} bot_dist={:.2f} "
                                   "requested_dist={:.2f} boss_moving={} endpoint=({:.2f},{:.2f},{:.2f}) "
                                   "boss_endpoint_dist={:.2f}",
                  bot->GetName(), moved, bot->GetExactDist2d(target), distance, target->isMoving(), endPos.x, endPos.y,
                  endPos.z, target->GetExactDist2d(endPos.x, endPos.y));
    }
    return trace(moved, "move_to", uint32(type));
}

float MovementAction::GetFollowAngle()
{
    Player* master = GetMaster();
    Group* group = master ? master->GetGroup() : bot->GetGroup();
    if (!group)
        return 0.0f;

    // Prevent bots with orphaned raid groups from dividing by 0, which freezes the server.
    uint32 memberCount = group->GetMembersCount();
    if (memberCount <= 1)
        return 0.0f;

    uint32 index = 1;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        if (ref->GetSource() == master)
            continue;

        if (ref->GetSource() == bot)
            return 2 * M_PI / (memberCount - 1) * index;

        ++index;
    }

    return 0;
}

bool MovementAction::IsMovingAllowed(WorldObject* target)
{
    if (!target)
        return false;

    if (bot->GetMapId() != target->GetMapId())
        return false;

    // float distance = ServerFacade::instance().GetDistance2d(bot, target);
    // if (!bot->InBattleground() && distance > sPlayerbotAIConfig.ReactDistance)
    //     return false;

    return IsMovingAllowed();
}

bool MovementAction::IsDuplicateMove(float x, float y, float z)
{
    LastMovement& lastMove = *context->GetValue<LastMovement&>("last movement");

    // heuristic 5s
    if (lastMove.msTime + sPlayerbotAIConfig.MaxWaitForMove < getMSTime() ||
        lastMove.lastMoveShort.GetExactDist(x, y, z) > 0.01f)
        return false;

    return true;
}

bool MovementAction::IsWaitingForLastMove(MovementPriority priority)
{
    LastMovement& lastMove = *context->GetValue<LastMovement&>("last movement");

    if (priority > lastMove.priority)
        return false;

    // heuristic 5s
    if (lastMove.lastdelayTime + lastMove.msTime > getMSTime())
        return true;

    return false;
}

bool MovementAction::IsMovingAllowed()
{
    return botAI->CanMove();
}

bool MovementAction::Follow(Unit* target, float distance) { return Follow(target, distance, GetFollowAngle()); }

void MovementAction::UpdateMovementState()
{
    const bool isCurrentlyRestricted =  // see if the bot is currently slowed, rooted, or otherwise unable to move
        bot->HasUnitState(UNIT_STATE_LOST_CONTROL) || bot->IsRooted() || bot->isFrozen() || bot->IsPolymorphed();

    // no update movement flags while movement is current restricted.
    if (!isCurrentlyRestricted && bot->IsAlive())
    {
        // state flags
        const auto master = botAI ? botAI->GetMaster() : nullptr;
        const auto liquidState = bot->GetLiquidData().Status;
        const float gZ = bot->GetMapWaterOrGroundLevel(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        const bool onGroundZ = bot->GetPositionZ() < gZ + 1.f;
        const bool wantsSwim = liquidState == LIQUID_MAP_IN_WATER || liquidState == LIQUID_MAP_UNDER_WATER;
        const bool wantsFly = bot->HasIncreaseMountedFlightSpeedAura() || bot->HasFlyAura();
        const bool canWaterWalk = bot->HasWaterWalkAura();
        const bool isMasterFlying = master ? master->HasUnitMovementFlag(MOVEMENTFLAG_FLYING) : true;
        const bool isMasterSwimming = master ? master->HasUnitMovementFlag(MOVEMENTFLAG_SWIMMING) : true;
        const bool isFlying = bot->HasUnitMovementFlag(MOVEMENTFLAG_FLYING);
        const bool isSwimming = bot->HasUnitMovementFlag(MOVEMENTFLAG_SWIMMING);
        const bool isWaterWalking = bot->HasUnitMovementFlag(MOVEMENTFLAG_WATERWALKING);
        const bool hasGravityDisabled = bot->HasUnitMovementFlag(MOVEMENTFLAG_DISABLE_GRAVITY);
        bool movementFlagsUpdated = false;

        // handle water (fragile logic do not alter without testing every detail, animation and transition)
        if (liquidState != LIQUID_MAP_NO_WATER && !isFlying)
        {
            if (canWaterWalk && !isMasterSwimming && !isWaterWalking)
            {
                bot->SetSwim(false);
                bot->AddUnitMovementFlag(MOVEMENTFLAG_WATERWALKING);
                movementFlagsUpdated = true;
            }
            else if ((!canWaterWalk || isMasterSwimming) && isWaterWalking)
            {
                bot->RemoveUnitMovementFlag(MOVEMENTFLAG_WATERWALKING);
                if (wantsSwim)
                    bot->SetSwim(true);
                movementFlagsUpdated = true;
            }
            else if (!wantsSwim && isSwimming)
            {
                bot->SetSwim(false);
                movementFlagsUpdated = true;
            }
        }

        // reset when not around water while swimming or water walking
        if (liquidState == LIQUID_MAP_NO_WATER && (isSwimming || isWaterWalking))
        {
            bot->SetSwim(false);
            bot->RemoveUnitMovementFlag(MOVEMENTFLAG_WATERWALKING);
            movementFlagsUpdated = true;
        }

        // handle flying
        if (wantsFly && !isFlying && isMasterFlying)
        {
            bot->AddUnitMovementFlag(MOVEMENTFLAG_CAN_FLY);
            bot->AddUnitMovementFlag(MOVEMENTFLAG_DISABLE_GRAVITY);
            bot->AddUnitMovementFlag(MOVEMENTFLAG_FLYING);
            movementFlagsUpdated = true;
        }
        else if (!wantsFly && !isWaterWalking && (isFlying || hasGravityDisabled))
        {
            bot->RemoveUnitMovementFlag(MOVEMENTFLAG_CAN_FLY);
            bot->RemoveUnitMovementFlag(MOVEMENTFLAG_DISABLE_GRAVITY);
            bot->RemoveUnitMovementFlag(MOVEMENTFLAG_FLYING);
            movementFlagsUpdated = true;
        }
        else if (!isMasterFlying && isFlying && onGroundZ)
        {
            bot->RemoveUnitMovementFlag(MOVEMENTFLAG_CAN_FLY);
            bot->RemoveUnitMovementFlag(MOVEMENTFLAG_DISABLE_GRAVITY);
            bot->RemoveUnitMovementFlag(MOVEMENTFLAG_FLYING);
            movementFlagsUpdated = true;
        }

        // detect if movement/CC restrictions have been ended, refresh movement state for animations.
        if (wasMovementRestricted)
            movementFlagsUpdated = true;

        // movement flags should only be updated between state changes, if not it will break certain effects.
        if (movementFlagsUpdated)
            bot->SendMovementFlagUpdate();
    }

    // Save current state for the next check
    wasMovementRestricted = isCurrentlyRestricted;

    // Temporary speed increase in group
    // if (botAI->HasGameClientMaster())
    //     bot->SetSpeedRate(MOVE_RUN, 1.1f);
    // else
    //     bot->SetSpeedRate(MOVE_RUN, 1.0f);

    // check if target is not reachable (from Vmangos)
    // if (bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE && bot->CanNotReachTarget() &&
    // !bot->InBattleground())
    // {
    //     if (Unit* pTarget = ServerFacade::instance().GetChaseTarget(bot))
    //     {
    //         if (!bot->IsWithinMeleeRange(pTarget) && pTarget->IsCreature())
    //         {
    //             float angle = bot->GetAngle(pTarget);
    //             float distance = 5.0f;
    //             float x = bot->GetPositionX() + cos(angle) * distance;
    //             float y = bot->GetPositionY() + sin(angle) * distance;
    //             float z = bot->GetPositionZ();

    //             z += CONTACT_DISTANCE;
    //             bot->UpdateAllowedPositionZ(x, y, z);

    //             bot->StopMoving();
    //             bot->GetMotionMaster()->Clear();
    //             bot->NearTeleportTo(x, y, z, bot->GetOrientation());
    //             //bot->GetMotionMaster()->MovePoint(bot->GetMapId(), x, y, z, FORCED_MOVEMENT_RUN, false);
    //             return;
    //             /*if (pTarget->IsCreature() && !bot->isMoving() && bot->IsWithinDist(pTarget, 10.0f))
    //             {
    //                 // Cheating to prevent getting stuck because of bad mmaps.
    //                 bot->StopMoving();
    //                 bot->GetMotionMaster()->Clear();
    //                 bot->GetMotionMaster()->MovePoint(bot->GetMapId(), pTarget->GetPosition(), FORCED_MOVEMENT_RUN,
    //                 false); return;
    //             }*/
    //         }
    //     }
    // }

    // if ((bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == FOLLOW_MOTION_TYPE ||
    //     bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE) && bot->CanNotReachTarget()
    //     && !bot->InBattleground())
    // {
    //     if (Unit* pTarget = ServerFacade::instance().GetChaseTarget(bot))
    //     {
    //         if (pTarget != botAI->GetGroupLeader())
    //             return;

    //         if (!bot->IsWithinMeleeRange(pTarget))
    //         {
    //             if (!bot->isMoving() && bot->IsWithinDist(pTarget, 10.0f))
    //             {
    //                 // Cheating to prevent getting stuck because of bad mmaps.
    //                 float angle = bot->GetAngle(pTarget);
    //                 float distance = 5.0f;
    //                 float x = bot->GetPositionX() + cos(angle) * distance;
    //                 float y = bot->GetPositionY() + sin(angle) * distance;
    //                 float z = bot->GetPositionZ();

    //                 z += CONTACT_DISTANCE;
    //                 bot->UpdateAllowedPositionZ(x, y, z);

    //                 bot->StopMoving();
    //                 bot->GetMotionMaster()->Clear();
    //                 bot->NearTeleportTo(x, y, z, bot->GetOrientation());
    //                 //bot->GetMotionMaster()->MovePoint(bot->GetMapId(), x, y, z, FORCED_MOVEMENT_RUN, false);
    //                 return;
    //             }
    //         }
    //     }
    // }
}

bool MovementAction::Follow(Unit* target, float distance, float angle)
{
    UpdateMovementState();

    if (!target)
        return false;

    if (!bot->InBattleground() && ServerFacade::instance().IsDistanceLessOrEqualThan(ServerFacade::instance().GetDistance2d(bot, target),
                                                                           sPlayerbotAIConfig.FollowDistance))
    {
        // botAI->TellError("No need to follow");
        return false;
    }

    /*
    if (!bot->InBattleground()
        && ServerFacade::instance().IsDistanceLessOrEqualThan(ServerFacade::instance().GetDistance2d(bot, target->GetPositionX(),
    target->GetPositionY()), sPlayerbotAIConfig.SightDistance)
        && abs(bot->GetPositionZ() - target->GetPositionZ()) >= sPlayerbotAIConfig.SpellDistance &&
    botAI->HasGameClientMaster()
        && (target->GetMapId() && bot->GetMapId() != target->GetMapId()))
    {
        bot->StopMoving();
        bot->GetMotionMaster()->Clear();

        float x = bot->GetPositionX();
        float y = bot->GetPositionY();
        float z = target->GetPositionZ();
        if (target->GetMapId() && bot->GetMapId() != target->GetMapId())
        {
            if ((target->GetMap() && target->GetMap()->IsBattlegroundOrArena()) || (bot->GetMap() &&
    bot->GetMap()->IsBattlegroundOrArena())) return false;

            bot->RemoveAurasWithInterruptFlags(AURA_INTERRUPT_FLAG_TELEPORTED | AURA_INTERRUPT_FLAG_CHANGE_MAP);
            bot->TeleportTo(target->GetMapId(), x, y, z, bot->GetOrientation());
        }
        else
        {
            bot->Relocate(x, y, z, bot->GetOrientation());
        }

        AI_VALUE(LastMovement&, "last movement").Set(target);
        ClearIdleState();
        return true;
    }

    if (!IsMovingAllowed(target) && botAI->HasGameClientMaster())
    {
        if ((target->GetMap() && target->GetMap()->IsBattlegroundOrArena()) || (bot->GetMap() &&
    bot->GetMap()->IsBattlegroundOrArena())) return false;

        if (bot->isDead() && botAI->GetMaster()->IsAlive())
        {
            bot->ResurrectPlayer(1.0f, false);
            botAI->TellMasterNoFacing("I live, again!");
        }
        else
            botAI->TellError("I am stuck while following");

        bot->CombatStop(true);
        botAI->TellMasterNoFacing("I will there soon.");
        bot->RemoveAurasWithInterruptFlags(AURA_INTERRUPT_FLAG_TELEPORTED | AURA_INTERRUPT_FLAG_CHANGE_MAP);
        bot->TeleportTo(target->GetMapId(), target->GetPositionX(), target->GetPositionY(), target->GetPositionZ(),
    target->GetOrientation()); return false;
    }
    */

    // Move to target corpse if alive.
    if (!target->IsAlive() && bot->IsAlive() && target->GetGUID().IsPlayer())
    {
        Player* pTarget = (Player*)target;

        Corpse* corpse = pTarget->GetCorpse();

        if (corpse)
        {
            WorldPosition botPos(bot);
            WorldPosition cPos(corpse);

            if (botPos.fDist(cPos) > sPlayerbotAIConfig.SpellDistance)
                return MoveTo(cPos.GetMapId(), cPos.GetPositionX(), cPos.GetPositionY(), cPos.GetPositionZ());
        }
    }

    if (ServerFacade::instance().IsDistanceGreaterOrEqualThan(ServerFacade::instance().GetDistance2d(bot, target),
                                                    sPlayerbotAIConfig.SightDistance))
    {
        if (target->GetGUID().IsPlayer())
        {
            Player* pTarget = (Player*)target;

            PlayerbotAI* targetBotAI = GET_PLAYERBOT_AI(pTarget);
            if (targetBotAI)  // Try to move to where the bot is going if it is closer and in the same direction.
            {
                WorldPosition botPos(bot);
                WorldPosition tarPos(target);
                WorldPosition longMove =
                    targetBotAI->GetAiObjectContext()->GetValue<WorldPosition>("last long move")->Get();

                if (longMove)
                {
                    float lDist = botPos.fDist(longMove);
                    float tDist = botPos.fDist(tarPos);
                    float ang = botPos.getAngleBetween(tarPos, longMove);
                    if ((lDist * 1.5 < tDist && ang < static_cast<float>(M_PI) / 2) ||
                        target->HasUnitState(UNIT_STATE_IN_FLIGHT))
                    {
                        return MoveTo(longMove.GetMapId(), longMove.GetPositionX(), longMove.GetPositionY(), longMove.GetPositionZ());
                    }
                }
            }
            else
            {
                if (pTarget->HasUnitState(UNIT_STATE_IN_FLIGHT))  // Move to where the player is flying to.
                {
                    TaxiPathNodeList const& tMap =
                        static_cast<FlightPathMovementGenerator*>(pTarget->GetMotionMaster()->top())->GetPath();
                    if (!tMap.empty())
                    {
                        auto tEnd = tMap.back();
                        if (tEnd)
                            return MoveTo(tEnd->mapid, tEnd->x, tEnd->y, tEnd->z);
                    }
                }
            }
        }

        if (!target->HasUnitState(UNIT_STATE_IN_FLIGHT))
            return MoveTo(target, sPlayerbotAIConfig.FollowDistance);
    }

    if (ServerFacade::instance().IsDistanceLessOrEqualThan(ServerFacade::instance().GetDistance2d(bot, target),
                                                 sPlayerbotAIConfig.FollowDistance))
    {
        // botAI->TellError("No need to follow");
        return false;
    }

    if (target->IsFriendlyTo(bot) && bot->IsMounted() && AI_VALUE(GuidVector, "all targets").empty())
        distance += angle;

    if (!bot->InBattleground() && ServerFacade::instance().IsDistanceLessOrEqualThan(ServerFacade::instance().GetDistance2d(bot, target),
                                                                           sPlayerbotAIConfig.FollowDistance))
    {
        // botAI->TellError("No need to follow");
        return false;
    }

    bot->HandleEmoteCommand(0);

    if (bot->IsSitState())
        bot->SetStandState(UNIT_STAND_STATE_STAND);

    bot->CastStop();

    // AI_VALUE(LastMovement&, "last movement").Set(target);
    ClearIdleState();

    if (bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == FOLLOW_MOTION_TYPE)
    {
        Unit* currentTarget = ServerFacade::instance().GetChaseTarget(bot);
        if (currentTarget && currentTarget->GetGUID() == target->GetGUID())
            return false;
    }

    if (bot->GetMotionMaster()->GetCurrentMovementGeneratorType() != FOLLOW_MOTION_TYPE)
        bot->GetMotionMaster()->Clear();

    bot->GetMotionMaster()->MoveFollow(target, distance, angle);
    return true;
}

bool MovementAction::ChaseTo(WorldObject* obj, float distance)
{
    if (!IsMovingAllowed())
    {
        return false;
    }

    if (Vehicle* vehicle = bot->GetVehicle())
    {
        VehicleSeatEntry const* seat = vehicle->GetSeatForPassenger(bot);
        if (!seat || !seat->CanControl())
            return false;

        // vehicle->GetMotionMaster()->Clear();
        vehicle->GetBase()->GetMotionMaster()->MoveChase((Unit*)obj, 30.0f);
        return true;
    }

    UpdateMovementState();

    if (!bot->IsStandState())
        bot->SetStandState(UNIT_STAND_STATE_STAND);

    bot->CastStop();

    // bot->GetMotionMaster()->Clear();
    bot->GetMotionMaster()->MoveChase((Unit*)obj, distance);

    // TODO shouldnt this use "last movement" value?
    WaitForReach(bot->GetExactDist2d(obj) - distance);
    return true;
}

float MovementAction::MoveDelay(float distance, bool backwards)
{
    float speed;
    if (bot->isSwimming())
    {
        speed = backwards ? bot->GetSpeed(MOVE_SWIM_BACK) : bot->GetSpeed(MOVE_SWIM);
    }
    else if (bot->IsFlying())
    {
        speed = backwards ? bot->GetSpeed(MOVE_FLIGHT_BACK) : bot->GetSpeed(MOVE_FLIGHT);
    }
    else
    {
        speed = backwards ? bot->GetSpeed(MOVE_RUN_BACK) : bot->GetSpeed(MOVE_RUN);
    }
    float delay = distance / speed;
    return delay;
}

// TODO should this be removed? (or modified to use "last movement" value?)
void MovementAction::WaitForReach(float distance)
{
    float delay = IN_MILLISECONDS * MoveDelay(distance);

    if (delay > sPlayerbotAIConfig.MaxWaitForMove)
        delay = sPlayerbotAIConfig.MaxWaitForMove;

    Unit* target = *botAI->GetAiObjectContext()->GetValue<Unit*>("current target");
    Unit* player = *botAI->GetAiObjectContext()->GetValue<Unit*>("enemy player target");
    if ((player || target) && delay > sPlayerbotAIConfig.GlobalCoolDown)
        delay = sPlayerbotAIConfig.GlobalCoolDown;

    if (delay < 0)
        delay = 0;

    botAI->SetNextCheckDelay((uint32)delay);
    if (IsReaction())
        SetDuration((uint32)delay);
}

// similiar to botAI->SetNextCheckDelay() but only stops movement
void MovementAction::SetNextMovementDelay(float delayMillis)
{
    AI_VALUE(LastMovement&, "last movement")
        .Set(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetOrientation(),
             delayMillis, MovementPriority::MOVEMENT_FORCED);
}

bool MovementAction::Flee(Unit* target)
{
    Player* master = GetMaster();
    if (!target)
        target = master;

    if (!target)
        return false;

    if (!IsMovingAllowed())
    {
        botAI->TellError("I am stuck while fleeing");
        return false;
    }

    bool foundFlee = false;
    time_t lastFlee = AI_VALUE(LastMovement&, "last movement").lastFlee;
    time_t now = time(0);
    uint32 fleeDelay = urand(2, sPlayerbotAIConfig.ReturnDelay / 1000);

    if (lastFlee)
    {
        if ((now - lastFlee) <= fleeDelay)
        {
            return false;
        }
    }

    Unit* currentVictim = target->CanHaveThreatList() ? target->GetThreatMgr().GetCurrentVictim() : target->GetVictim();
    if (currentVictim && currentVictim == bot)  // bot is target - try to flee to tank or master
    {
        if (Group* group = bot->GetGroup())
        {
            Unit* fleeTarget = nullptr;
            float fleeDistance = sPlayerbotAIConfig.SightDistance;

            for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
            {
                Player* player = gref->GetSource();
                if (!player || player == bot || !player->IsAlive())
                    continue;

                if (PlayerbotAI::IsTank(player))
                {
                    float distanceToTank = ServerFacade::instance().GetDistance2d(bot, player);
                    if (distanceToTank < fleeDistance)
                    {
                        fleeTarget = player;
                        fleeDistance = distanceToTank;
                    }
                }
            }

            if (fleeTarget)
                foundFlee = MoveNear(fleeTarget);

            if ((!fleeTarget || !foundFlee) && master)
            {
                foundFlee = MoveNear(master);
            }
        }
    }
    else  // bot is not targeted, try to flee dps/healers
    {
        bool isHealer = PlayerbotAI::IsHeal(bot);
        bool needHealer = !isHealer && AI_VALUE2(uint8, "health", "self target") < 50;
        bool isRanged = PlayerbotAI::IsRanged(bot);

        Group* group = bot->GetGroup();
        if (group)
        {
            Unit* fleeTarget = nullptr;
            float fleeDistance = botAI->GetRange("shoot") * 1.5f;
            Unit* spareTarget = nullptr;
            float spareDistance = botAI->GetRange("shoot") * 2.0f;
            std::vector<Unit*> possibleTargets;

            for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
            {
                Player* player = gref->GetSource();
                if (!player || player == bot || !player->IsAlive())
                    continue;

                if ((isHealer && PlayerbotAI::IsHeal(player)) || needHealer)
                {
                    float distanceToHealer = ServerFacade::instance().GetDistance2d(bot, player);
                    float distanceToTarget = ServerFacade::instance().GetDistance2d(player, target);
                    if (distanceToHealer < fleeDistance &&
                        distanceToTarget > (botAI->GetRange("shoot") / 2 + sPlayerbotAIConfig.FollowDistance) &&
                        (needHealer || player->IsWithinLOSInMap(target)))
                    {
                        fleeTarget = player;
                        fleeDistance = distanceToHealer;
                        possibleTargets.push_back(fleeTarget);
                    }
                }
                else if (isRanged && PlayerbotAI::IsRanged(player))
                {
                    float distanceToRanged = ServerFacade::instance().GetDistance2d(bot, player);
                    float distanceToTarget = ServerFacade::instance().GetDistance2d(player, target);
                    if (distanceToRanged < fleeDistance &&
                        distanceToTarget > (botAI->GetRange("shoot") / 2 + sPlayerbotAIConfig.FollowDistance) &&
                        player->IsWithinLOSInMap(target))
                    {
                        fleeTarget = player;
                        fleeDistance = distanceToRanged;
                        possibleTargets.push_back(fleeTarget);
                    }
                }
                // remember any group member in case no one else found
                float distanceToFlee = ServerFacade::instance().GetDistance2d(bot, player);
                float distanceToTarget = ServerFacade::instance().GetDistance2d(player, target);
                if (distanceToFlee < spareDistance &&
                    distanceToTarget > (botAI->GetRange("shoot") / 2 + sPlayerbotAIConfig.FollowDistance) &&
                    player->IsWithinLOSInMap(target))
                {
                    spareTarget = player;
                    spareDistance = distanceToFlee;
                    possibleTargets.push_back(fleeTarget);
                }
            }

            if (!possibleTargets.empty())
                fleeTarget = possibleTargets[urand(0, possibleTargets.size() - 1)];

            if (!fleeTarget)
                fleeTarget = spareTarget;

            if (fleeTarget)
                foundFlee = MoveNear(fleeTarget);

            if ((!fleeTarget || !foundFlee) && master && master->IsAlive() && master->IsWithinLOSInMap(target))
            {
                float distanceToTarget = ServerFacade::instance().GetDistance2d(master, target);
                if (distanceToTarget > (botAI->GetRange("shoot") / 2 + sPlayerbotAIConfig.FollowDistance))
                    foundFlee = MoveNear(master);
            }
        }
    }

    if ((foundFlee || lastFlee) && bot->GetGroup())
    {
        if (!lastFlee)
            AI_VALUE(LastMovement&, "last movement").lastFlee = now;
        else
            AI_VALUE(LastMovement&, "last movement").lastFlee = 0;
    }

    FleeManager manager(bot, botAI->GetRange("flee"), bot->GetAngle(target) + M_PI);
    if (!manager.isUseful())
        return false;

    float rx, ry, rz;
    if (!manager.CalculateDestination(&rx, &ry, &rz))
    {
        botAI->TellError("Nowhere to flee");
        return false;
    }

    bool result = MoveTo(target->GetMapId(), rx, ry, rz);

    if (result)
        AI_VALUE(LastMovement&, "last movement").lastFlee = time(nullptr);

    return result;
}

void MovementAction::ClearIdleState()
{
    context->GetValue<time_t>("stay time")->Set(0);
    context->GetValue<PositionMap&>("position")->Get()["random"].Reset();
}

// A mob nobody pulled that would notice the bot at this point, nearer to it than the bot is now; null if none. With
// fromHiding, also one the bot is nearer to now, behind a wall, and would step into view of.
static Creature const* PackWokenAt(Player* bot, GuidVector const& nearby, Unit const* except, float x, float y, float z,
                                   bool fromHiding = false)
{
    for (ObjectGuid const& guid : nearby)
    {
        Creature* mob = ObjectAccessor::GetCreature(*bot, guid);
        if (mob && mob != except && mob->IsAlive() && !mob->IsInCombat() && mob->HasReactState(REACT_AGGRESSIVE) &&
            mob->IsHostileTo(bot) && bot->IsValidAttackTarget(mob) &&
            (mob->CanFly() || std::fabs(mob->GetPositionZ() - z) - mob->GetObjectSize() - bot->GetObjectSize() <=
                                  CREATURE_Z_ATTACK_RANGE + mob->m_CombatDistance) &&
            mob->GetExactDist(x, y, z) <= mob->GetAggroRange(bot) + mob->m_CombatDistance + CONTACT_DISTANCE &&
            (mob->GetExactDist(x, y, z) < mob->GetExactDist(bot) || (fromHiding && !mob->IsWithinLOSInMap(bot))) &&
            mob->IsWithinLOS(x, y, z))
            return mob;
    }
    return nullptr;
}

bool MovementAction::MoveAway(Unit* target, float distance, bool backwards)
{
    if (!target)
    {
        return false;
    }
    uint32 candidate = 0;
    auto const traceCandidate = [&](float angle, float x, float y, float z, bool exact)
    {
        if (bot->GetMapId() == MAP_HALLS_OF_STONE && bot->IsInCombat())
            LOG_TRACE("playerbots.tribunaltaunt",
                      "tribunal-move-away app_ms={} bot={} guid={} action='{}' candidate={} target={} "
                      "target_pos={:.3f},{:.3f},{:.3f} distance={:.3f} raw={:.3f},{:.3f},{:.3f} "
                      "corrected={:.3f},{:.3f},{:.3f} collision_valid={} exact={}",
                      getMSTime(), bot->GetName(), bot->GetGUID().ToString(), getName(), candidate,
                      target->GetGUID().ToString(), target->GetPositionX(), target->GetPositionY(),
                      target->GetPositionZ(), distance, bot->GetPositionX() + cos(angle) * distance,
                      bot->GetPositionY() + sin(angle) * distance, bot->GetPositionZ(), x, y, z, exact, exact);
        ++candidate;
    };
    // Backing off a mob in melee, not into the notice range of a pack nobody pulled: a web winder drew the mage to it, he
    // backed straight off it, 9 yd towards the next pack, and that pack killed him in three hits (Ahn'kahet pack 245,
    // heroic-unified lpass911 realm 6). With such a pack on every side he stands and casts: the tank has the mob. A step
    // away from the pack is always good.
    GuidVector const nearby = backwards && bot->GetMap()->IsNonRaidDungeon()
                                  ? AI_VALUE(GuidVector, "possible targets no los") : GuidVector();
    Creature const* sleeper = nullptr;
    auto const wakesPack = [&](float x, float y, float z)
    {
        Creature const* const mob = PackWokenAt(bot, nearby, target, x, y, z);
        if (mob)
            sleeper = mob;
        return mob != nullptr;
    };
    float init_angle = target->GetAngle(bot);
    for (float delta = 0; delta <= M_PI / 2; delta += M_PI / 8)
    {
        float angle = init_angle + delta;
        float dx = bot->GetPositionX() + cos(angle) * distance;
        float dy = bot->GetPositionY() + sin(angle) * distance;
        float dz = bot->GetPositionZ();
        bool exact = true;
        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                            bot->GetPositionZ(), dx, dy, dz))
        {
            // disable prediction if position is invalid
            dx = bot->GetPositionX() + cos(angle) * distance;
            dy = bot->GetPositionY() + sin(angle) * distance;
            dz = bot->GetPositionZ();
            exact = false;
        }
        traceCandidate(angle, dx, dy, dz, exact);
        if (!wakesPack(dx, dy, dz) &&
            MoveTo(target->GetMapId(), dx, dy, dz, false, false, true, exact, MovementPriority::MOVEMENT_COMBAT, false,
                   backwards))
        {
            return true;
        }
        if (delta == 0)
        {
            continue;
        }
        exact = true;
        angle = init_angle - delta;
        dx = bot->GetPositionX() + cos(angle) * distance;
        dy = bot->GetPositionY() + sin(angle) * distance;
        dz = bot->GetPositionZ();
        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                            bot->GetPositionZ(), dx, dy, dz))
        {
            // disable prediction if position is invalid
            dx = bot->GetPositionX() + cos(angle) * distance;
            dy = bot->GetPositionY() + sin(angle) * distance;
            dz = bot->GetPositionZ();
            exact = false;
        }
        traceCandidate(angle, dx, dy, dz, exact);
        if (!wakesPack(dx, dy, dz) &&
            MoveTo(target->GetMapId(), dx, dy, dz, false, false, true, exact, MovementPriority::MOVEMENT_COMBAT, false,
                   backwards))
        {
            return true;
        }
    }
    if (sleeper)
        LOG_DEBUG("playerbots", "back-off bot={} from={} refused: next to {}", bot->GetName(), target->GetName(),
                  sleeper->GetName());
    return false;
}

// just calculates average position of group and runs away from that position
bool MovementAction::MoveFromGroup(float distance)
{
    if (Group* group = bot->GetGroup())
    {
        uint32 mapId = bot->GetMapId();
        float closestDist = FLT_MAX;
        float x = 0.0f;
        float y = 0.0f;
        uint32 count = 0;

        for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
        {
            Player* player = gref->GetSource();
            if (!player || player == bot || !player->IsAlive() || player->GetMapId() != mapId)
                continue;
            float dist = bot->GetDistance2d(player);
            if (closestDist > dist)
                closestDist = dist;
            x += player->GetPositionX();
            y += player->GetPositionY();
            count++;
        }

        if (count && closestDist < distance)
        {
            x /= count;
            y /= count;
            // x and y are now average position of the group members
            float angle = bot->GetAngle(x, y) + M_PI;
            return Move(angle, distance - closestDist);
        }
    }
    return false;
}

bool MovementAction::Move(float angle, float distance)
{
    float x = bot->GetPositionX() + cos(angle) * distance;
    float y = bot->GetPositionY() + sin(angle) * distance;

    // TODO do we need GetMapWaterOrGroundLevel() if we're using CheckCollisionAndGetValidCoords() ?
    float z = bot->GetMapWaterOrGroundLevel(x, y, bot->GetPositionZ());
    if (z == -100000.0f || z == -200000.0f)
        z = bot->GetPositionZ();
    if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                        bot->GetPositionZ(), x, y, z, false))
        return false;

    return MoveTo(bot->GetMapId(), x, y, z);
}

bool MovementAction::GetRandomPointInCone(Position const& origin, float orientation, float halfArc, float minDistance,
                                          float maxDistance, Position& out, float maxBelow, float maxAbove,
                                          uint8 attempts)
{
    constexpr float maxEndOffset = 2.0f;
    constexpr float eyeHeight = 2.0f;

    float const originX = origin.GetPositionX();
    float const originY = origin.GetPositionY();
    float const originZ = origin.GetPositionZ();
    float originGroundZ = originZ;
    bot->UpdateGroundPositionZ(originX, originY, originGroundZ);

    for (uint8 i = 0; i < attempts; ++i)
    {
        float const angle = Position::NormalizeOrientation(orientation + frand(-halfArc, halfArc));
        float const distance = frand(minDistance, maxDistance);
        float const x = originX + distance * std::cos(angle);
        float const y = originY + distance * std::sin(angle);
        float z = originZ;
        bot->UpdateGroundPositionZ(x, y, z);

        float const dz = z - originGroundZ;
        if (dz < -maxBelow || dz > maxAbove)
            continue;

        if (!bot->GetMap()->isInLineOfSight(originX, originY, originZ + eyeHeight, x, y, z + eyeHeight,
                                            bot->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS,
                                            VMAP::ModelIgnoreFlags::Nothing))
            continue;

        PathGenerator path(bot);
        path.CalculatePath(originX, originY, originZ, x, y, z, false);
        PathType const type = path.GetPathType();
        if (!(type & PATHFIND_NORMAL) ||
            (type & (PATHFIND_NOT_USING_PATH | PATHFIND_NOPATH | PATHFIND_SHORT | PATHFIND_INCOMPLETE)))
            continue;

        G3D::Vector3 const& end = path.GetActualEndPosition();
        if (std::hypot(end.x - x, end.y - y, end.z - z) > maxEndOffset)
            continue;

        out.Relocate(x, y, z);
        return true;
    }

    return false;
}

bool MovementAction::MoveInside(uint32 mapId, float x, float y, float z, float distance, MovementPriority priority)
{
    if (bot->GetDistance2d(x, y) <= distance)
    {
        return false;
    }
    return MoveNear(mapId, x, y, z, distance, priority);
}

// float MovementAction::SearchBestGroundZForPath(float x, float y, float z, bool generatePath, float range, bool
// normal_only, float step)
// {
//     if (!generatePath)
//     {
//         return z;
//     }
//     float min_length = 100000.0f;
//     float current_z = INVALID_HEIGHT;
//     float modified_z;
//     float delta;
//     for (delta = 0.0f; delta <= range / 2; delta += step) {
//         modified_z = bot->GetMapWaterOrGroundLevel(x, y, z + delta);
//         PathGenerator gen(bot);
//         gen.CalculatePath(x, y, modified_z);
//         if (gen.GetPathType() == PATHFIND_NORMAL && gen.getPathLength() < min_length)
//         {
//             min_length = gen.getPathLength();
//             current_z = modified_z;
//             if (abs(current_z - z) < 0.5f)
//             {
//                 return current_z;
//             }
//         }
//     }
//     for (delta = -step; delta >= -range / 2; delta -= step) {
//         modified_z = bot->GetMapWaterOrGroundLevel(x, y, z + delta);
//         PathGenerator gen(bot);
//         gen.CalculatePath(x, y, modified_z);
//         if (gen.GetPathType() == PATHFIND_NORMAL && gen.getPathLength() < min_length)
//         {
//             min_length = gen.getPathLength();
//             current_z = modified_z;
//             if (abs(current_z - z) < 0.5f)
//                 return current_z;
//         }
//     }
//     for (delta = range / 2 + step; delta <= range; delta += 2) {
//         modified_z = bot->GetMapWaterOrGroundLevel(x, y, z + delta);
//         PathGenerator gen(bot);
//         gen.CalculatePath(x, y, modified_z);
//         if (gen.GetPathType() == PATHFIND_NORMAL && gen.getPathLength() < min_length)
//         {
//             min_length = gen.getPathLength();
//             current_z = modified_z;
//             if (abs(current_z - z) < 0.5f)
//             {
//                 return current_z;
//             }
//         }
//     }
//     if (current_z == INVALID_HEIGHT && normal_only)
//     {
//         return INVALID_HEIGHT;
//     }
//     if (current_z == INVALID_HEIGHT && !normal_only)
//     {
//         return z;
//     }
//     return current_z;
// }

const Movement::PointsArray MovementAction::SearchForBestPath(float x, float y, float z, float& modified_z,
                                                              int maxSearchCount, bool normal_only, float step)
{
    bool found = false;
    modified_z = INVALID_HEIGHT;
    float tempZ = bot->GetMapHeight(x, y, z);
    // The ground search can miss the floor the move was asked for and find one far below: at the rim of Drak'Tharon
    // Keep's entrance pit it found the pit bottom (z -122 under a node at z 3), on the ramp past the first hall the
    // terrain under the keep (z -41 under z 10). The shortest candidate then was the incomplete path towards that
    // floor, the floor guard refused it as under the map, and the leader stood still (my-mac run100048/100049).
    // Ask the navmesh for the requested height first; it projects onto the nearest polygon. Keep that path only when
    // it is complete and ends at the requested point.
    if (tempZ == INVALID_HEIGHT || tempZ < z - PATH_UNDER_MAP_DEPTH)
    {
        PathGenerator direct(bot);
        direct.CalculatePath(x, y, z);
        Movement::PointsArray const& points = direct.GetPath();
        uint32 const type = direct.GetPathType();
        if ((type & PATHFIND_NORMAL) && !(type & (PATHFIND_INCOMPLETE | PATHFIND_NOPATH | PATHFIND_NOT_USING_PATH)) &&
            !points.empty())
        {
            G3D::Vector3 const& end = points.back();
            if (std::hypot(end.x - x, end.y - y) < 3.0f && std::abs(end.z - z) < 5.0f)
            {
                modified_z = end.z;
                return points;
            }
        }
    }
    PathGenerator gen(bot);
    gen.CalculatePath(x, y, tempZ);
    Movement::PointsArray result = gen.GetPath();
    float min_length = gen.getPathLength();
    int typeOk = PATHFIND_NORMAL | PATHFIND_INCOMPLETE;
    if ((gen.GetPathType() & typeOk) && abs(tempZ - z) < 0.5f)
    {
        modified_z = tempZ;
        return result;
    }
    // Start searching. A floor more than PATH_UNDER_MAP_DEPTH below the request is not where the move was asked for:
    // the incomplete path towards it is short, so as a candidate it beat the real floor 0.8 yd below a Drak'Tharon Keep
    // node and took the leader's path to z -131 (my-mac run100052).
    bool const firstFarBelow = tempZ == INVALID_HEIGHT || tempZ < z - PATH_UNDER_MAP_DEPTH;
    if (firstFarBelow)
    {
        result.clear();
        min_length = std::numeric_limits<float>::max();
    }
    else if (gen.GetPathType() & typeOk)
    {
        modified_z = tempZ;
        found = true;
    }
    int count = 1;
    for (float delta = step; count < maxSearchCount / 2 + 1; count++, delta += step)
    {
        tempZ = bot->GetMapHeight(x, y, z + delta);
        if (tempZ == INVALID_HEIGHT || tempZ < z - PATH_UNDER_MAP_DEPTH)
        {
            continue;
        }
        PathGenerator gen(bot);
        gen.CalculatePath(x, y, tempZ);
        if ((gen.GetPathType() & typeOk) && gen.getPathLength() < min_length)
        {
            found = true;
            min_length = gen.getPathLength();
            result = gen.GetPath();
            modified_z = tempZ;
        }
    }
    for (float delta = -step; count < maxSearchCount; count++, delta -= step)
    {
        tempZ = bot->GetMapHeight(x, y, z + delta);
        if (tempZ == INVALID_HEIGHT || tempZ < z - PATH_UNDER_MAP_DEPTH)
        {
            continue;
        }
        PathGenerator gen(bot);
        gen.CalculatePath(x, y, tempZ);
        if ((gen.GetPathType() & typeOk) && gen.getPathLength() < min_length)
        {
            found = true;
            min_length = gen.getPathLength();
            result = gen.GetPath();
            modified_z = tempZ;
        }
    }
    if (!found && normal_only)
    {
        modified_z = INVALID_HEIGHT;
        return Movement::PointsArray{};
    }
    if (!found && !normal_only)
    {
        return result;
    }
    return result;
}

void MovementAction::DoMovePoint(Unit* unit, float x, float y, float z, bool generatePath, bool backwards)
{
    if (!unit)
        return;

    MotionMaster* mm = unit->GetMotionMaster();
    if (!mm)
        return;

    // bot water collision correction
    if (unit->HasUnitMovementFlag(MOVEMENTFLAG_WATERWALKING) && unit->HasWaterWalkAura())
    {
        float gZ = unit->GetMapWaterOrGroundLevel(unit->GetPositionX(), unit->GetPositionY(), unit->GetPositionZ());
        unit->UpdatePosition(unit->GetPositionX(), unit->GetPositionY(), gZ, false);
    }

    mm->Clear();
    if (backwards)
    {
        mm->MovePointBackwards(
            /*id*/ 0,
            /*coords*/ x, y, z,
            /*generatePath*/ generatePath,
            /*forceDestination*/ false);
        return;
    }
    else
    {
        mm->MovePoint(
            /*id*/ 0,
            /*coords*/ x, y, z,
            /*forcedMovement*/ FORCED_MOVEMENT_NONE,
            /*speed*/ 0.f,
            /*orientation*/ 0.f,
            /*generatePath*/ generatePath,  // true => terrain path (2d mmap); false => straight spline (3d vmap)
            /*forceDestination*/ false);
    }
}

bool FleeAction::Execute(Event /*event*/)
{
    return MoveAway(AI_VALUE(Unit*, "current target"), sPlayerbotAIConfig.FleeDistance, true);
}

bool FleeAction::isUseful()
{
    if (bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL) != nullptr)
        return false;

    Unit* target = AI_VALUE(Unit*, "current target");
    if (target && target->IsInWorld() && !bot->IsWithinMeleeRange(target))
        return false;

    return true;
}

bool FleeWithPetAction::Execute(Event /*event*/)
{
    if (bot->GetPet())
        botAI->PetFollow();

    return Flee(AI_VALUE(Unit*, "current target"));
}

bool AvoidAoeAction::isUseful()
{
    if (getMSTime() - moveInterval < uint32(lastMoveTimer))
        return false;

    GuidVector traps = AI_VALUE(GuidVector, "nearest trap with damage");
    GuidVector triggers = AI_VALUE(GuidVector, "possible triggers");
    return AI_VALUE(Aura*, "area debuff") || !traps.empty() || !triggers.empty();
}

bool AvoidAoeAction::Execute(Event /*event*/)
{
    // Case #1: Aura with dynamic object (e.g. rain of fire)
    if (AvoidAuraWithDynamicObj())
    {
        return true;
    }
    // Case #2: Trap game object with spell (e.g. lava bomb)
    if (AvoidGameObjectWithDamage())
    {
        return true;
    }
    // Case #3: Trigger npc (e.g. Lesser shadow fissure)
    if (AvoidUnitWithDamageAura())
    {
        return true;
    }
    return false;
}

bool AvoidAoeAction::AvoidAuraWithDynamicObj()
{
    Aura* aura = AI_VALUE(Aura*, "area debuff");
    if (!aura || aura->IsRemoved() || aura->IsExpired())
    {
        return false;
    }
    if (!aura->GetOwner() || !aura->GetOwner()->IsInWorld())
    {
        return false;
    }
    // Crash fix: maybe change owner due to check interval
    if (aura->GetType() != DYNOBJ_AURA_TYPE)
    {
        return false;
    }
    SpellInfo const* spellInfo = aura->GetSpellInfo();
    if (!spellInfo)
    {
        return false;
    }
    if (sPlayerbotAIConfig.AoeAvoidSpellWhitelist.find(spellInfo->Id) !=
        sPlayerbotAIConfig.AoeAvoidSpellWhitelist.end())
        return false;

    DynamicObject* dynOwner = aura->GetDynobjOwner();
    if (!dynOwner || !dynOwner->IsInWorld())
    {
        return false;
    }
    float radius = dynOwner->GetRadius();
    if (!radius || radius > sPlayerbotAIConfig.MaxAoeAvoidRadius)
        return false;
    if (bot->GetDistance(dynOwner) > radius)
    {
        return false;
    }
    std::ostringstream name;
    name << spellInfo->SpellName[LOCALE_enUS];  // << "] (aura)";
    if (FleePosition(dynOwner->GetPosition(), radius))
    {
        // A channel holds the bot where it stands: the move out is accepted and waits for the channel's end. A mage
        // evocating in Novos' Blizzard took all three ticks there and died (Drak'Tharon Keep b17 realm 7). A player
        // breaks the channel and steps out; the accepted move starts once it is gone. Only the bot's own spells, and
        // not while it drives a vehicle (the vehicle moves, not the bot).
        if (Spell* channel = bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
            if (!bot->GetVehicle() && bot->IsMovementPreventedByCasting() && bot->HasSpell(channel->m_spellInfo->Id))
                bot->InterruptSpell(CURRENT_CHANNELED_SPELL);
        if (sPlayerbotAIConfig.TellWhenAvoidAoe && lastTellTimer < time(NULL) - 10)
        {
            lastTellTimer = time(NULL);
            lastMoveTimer = getMSTime();
            std::ostringstream out;
            out << "I'm avoiding " << name.str() << " (" << spellInfo->Id << ")" << " Radius " << radius << " - [Aura]";
            bot->Say(out.str(), LANG_UNIVERSAL);
        }
        return true;
    }
    return false;
}

bool AvoidAoeAction::AvoidGameObjectWithDamage()
{
    GuidVector traps = AI_VALUE(GuidVector, "nearest trap with damage");
    if (traps.empty())
    {
        return false;
    }
    for (ObjectGuid& guid : traps)
    {
        GameObject* go = botAI->GetGameObject(guid);
        if (!go || !go->IsInWorld())
        {
            continue;
        }
        if (go->GetGoType() != GAMEOBJECT_TYPE_TRAP)
        {
            continue;
        }
        GameObjectTemplate const* goInfo = go->GetGOInfo();
        if (!goInfo)
        {
            continue;
        }
        // 0 trap with no despawn after cast. 1 trap despawns after cast. 2 bomb casts on spawn.
        if (goInfo->trap.type != 0)
            continue;

        uint32 spellId = goInfo->trap.spellId;
        if (!spellId)
        {
            continue;
        }

        if (sPlayerbotAIConfig.AoeAvoidSpellWhitelist.find(spellId) !=
            sPlayerbotAIConfig.AoeAvoidSpellWhitelist.end())
            continue;

        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
        if (!spellInfo || spellInfo->IsPositive())
        {
            continue;
        }

        float radius = (float)goInfo->trap.diameter / 2 + go->GetCombatReach();
        if (!radius || radius > sPlayerbotAIConfig.MaxAoeAvoidRadius)
            continue;

        if (bot->GetDistance(go) > radius)
        {
            continue;
        }
        std::ostringstream name;
        name << spellInfo->SpellName[LOCALE_enUS];  // << "] (object)";
        if (FleePosition(go->GetPosition(), radius))
        {
            if (sPlayerbotAIConfig.TellWhenAvoidAoe && lastTellTimer < time(NULL) - 10)
            {
                lastTellTimer = time(NULL);
                lastMoveTimer = getMSTime();
                std::ostringstream out;
                out << "I'm avoiding " << name.str() << " (" << spellInfo->Id << ")" << " Radius " << radius
                    << " - [Trap]";
                bot->Say(out.str(), LANG_UNIVERSAL);
            }
            return true;
        }
    }
    return false;
}

bool AvoidAoeAction::AvoidUnitWithDamageAura()
{
    GuidVector triggers = AI_VALUE(GuidVector, "possible triggers");
    if (triggers.empty())
    {
        return false;
    }
    for (ObjectGuid& guid : triggers)
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsInWorld())
        {
            continue;
        }
        if (!unit->HasUnitFlag(UNIT_FLAG_NOT_SELECTABLE))
        {
            return false;
        }
        Unit::AuraEffectList const& aurasPeriodicTriggerSpell =
            unit->GetAuraEffectsByType(SPELL_AURA_PERIODIC_TRIGGER_SPELL);
        Unit::AuraEffectList const& aurasPeriodicTriggerWithValueSpell =
            unit->GetAuraEffectsByType(SPELL_AURA_PERIODIC_TRIGGER_SPELL_WITH_VALUE);
        for (Unit::AuraEffectList const& list : {aurasPeriodicTriggerSpell, aurasPeriodicTriggerWithValueSpell})
        {
            for (auto i = list.begin(); i != list.end(); ++i)
            {
                AuraEffect* aurEff = *i;
                SpellInfo const* spellInfo = aurEff->GetSpellInfo();
                if (!spellInfo)
                    continue;
                SpellInfo const* triggerSpellInfo =
                    sSpellMgr->GetSpellInfo(spellInfo->Effects[aurEff->GetEffIndex()].TriggerSpell);
                if (!triggerSpellInfo)
                    continue;
                if (sPlayerbotAIConfig.AoeAvoidSpellWhitelist.find(triggerSpellInfo->Id) !=
                    sPlayerbotAIConfig.AoeAvoidSpellWhitelist.end())
                    return false;
                for (int j = 0; j < MAX_SPELL_EFFECTS; j++)
                {
                    if (triggerSpellInfo->Effects[j].Effect == SPELL_EFFECT_SCHOOL_DAMAGE)
                    {
                        float radius = triggerSpellInfo->Effects[j].CalcRadius();
                        if (bot->GetDistance(unit) > radius)
                        {
                            break;
                        }
                        if (!radius || radius > sPlayerbotAIConfig.MaxAoeAvoidRadius)
                            continue;
                        std::ostringstream name;
                        name << triggerSpellInfo->SpellName[LOCALE_enUS];  //<< "] (unit)";
                        if (FleePosition(unit->GetPosition(), radius))
                        {
                            if (sPlayerbotAIConfig.TellWhenAvoidAoe && lastTellTimer < time(NULL) - 10)
                            {
                                lastTellTimer = time(NULL);
                                lastMoveTimer = getMSTime();
                                std::ostringstream out;
                                out << "I'm avoiding " << name.str() << " (" << triggerSpellInfo->Id << ")"
                                    << " Radius " << radius << " - [Unit Trigger]";
                                bot->Say(out.str(), LANG_UNIVERSAL);
                            }
                        }
                    }
                }
            }
        }
    }
    return false;
}

Position MovementAction::BestPositionForMeleeToFlee(Position pos, float radius)
{
    Unit* currentTarget = AI_VALUE(Unit*, "current target");
    std::vector<CheckAngle> possibleAngles;
    if (currentTarget)
    {
        // Normally, move to left or right is the best position
        bool isTanking = (!currentTarget->isFrozen()
            && !currentTarget->HasRootAura()) && (currentTarget->GetVictim() == bot);
        float angle = bot->GetAngle(currentTarget);
        float angleLeft = angle + (float)M_PI / 2;
        float angleRight = angle - (float)M_PI / 2;
        possibleAngles.push_back({angleLeft, false});
        possibleAngles.push_back({angleRight, false});
        possibleAngles.push_back({angle, true});
        if (isTanking)
        {
            possibleAngles.push_back({angle + (float)M_PI, false});
            possibleAngles.push_back({bot->GetAngle(&pos) - (float)M_PI, false});
        }
    }
    else
    {
        float angleTo = bot->GetAngle(&pos) - (float)M_PI;
        possibleAngles.push_back({angleTo, false});
    }
    float farestDis = 0.0f;
    Position bestPos;
    for (CheckAngle& checkAngle : possibleAngles)
    {
        float angle = checkAngle.angle;
        std::list<FleeInfo>& infoList = AI_VALUE(std::list<FleeInfo>&, "recently flee info");
        if (!CheckLastFlee(angle, infoList))
        {
            continue;
        }
        bool strict = checkAngle.strict;
        float fleeDis = std::min(radius + 1.0f, sPlayerbotAIConfig.FleeDistance);
        float dx = bot->GetPositionX() + cos(angle) * fleeDis;
        float dy = bot->GetPositionY() + sin(angle) * fleeDis;
        float dz = bot->GetPositionZ();
        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                            bot->GetPositionZ(), dx, dy, dz))
        {
            continue;
        }
        Position fleePos{dx, dy, dz};
        if (strict && currentTarget &&
            fleePos.GetExactDist(currentTarget) - currentTarget->GetCombatReach() >
                sPlayerbotAIConfig.TooCloseDistance &&
            bot->IsWithinMeleeRange(currentTarget))
        {
            continue;
        }
        if (pos.GetExactDist(fleePos) > farestDis)
        {
            farestDis = pos.GetExactDist(fleePos);
            bestPos = fleePos;
        }
    }
    if (farestDis > 0.0f)
    {
        return bestPos;
    }
    return Position();
}

Position MovementAction::BestPositionForRangedToFlee(Position pos, float radius)
{
    Unit* currentTarget = AI_VALUE(Unit*, "current target");
    // Step sideways out of the full damage radius without losing sight of the tank down a slope.
    if (getName() == "avoid aoe" && bot->GetGroup() && !bot->GetVehicle() && bot->GetMap()->IsNonRaidDungeon() &&
        PlayerbotAI::IsHeal(bot))
    {
        Aura* aura = AI_VALUE(Aura*, "area debuff");
        DynamicObject* area =
            aura && !aura->IsRemoved() && aura->GetType() == DYNOBJ_AURA_TYPE ? aura->GetDynobjOwner() : nullptr;
        Unit* tank = AI_VALUE(Unit*, "main tank");
        if (area && area->GetPosition() == pos && area->GetRadius() == radius && tank && tank != bot &&
            tank->IsAlive() && bot->IsWithinLOSInMap(tank))
        {
            // Enemy dynamic objects include the target's size. Cap the extra step at one body size.
            float const edge = radius + bot->GetObjectSize();
            float const step = std::min(radius + 0.5f, sPlayerbotAIConfig.FleeDistance) + bot->GetObjectSize();
            float const facing = bot->GetAngle(tank);
            for (float angle : {facing + float(M_PI_2), facing - float(M_PI_2)})
            {
                if (!CheckLastFlee(angle, AI_VALUE(std::list<FleeInfo>&, "recently flee info")))
                    continue;
                float x = bot->GetPositionX() + cos(angle) * step;
                float y = bot->GetPositionY() + sin(angle) * step;
                float z = bot->GetPositionZ();
                if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                                    bot->GetPositionZ(), x, y, z))
                    continue;
                Position const side{x, y, z};
                if (pos.GetExactDist2d(side) < edge + std::max(0.25f, area->GetObjectSize()) ||
                    side.GetExactDist(tank) > botAI->GetRange("heal") ||
                    (currentTarget && side.GetExactDist(currentTarget) - currentTarget->GetCombatReach() <
                                          sPlayerbotAIConfig.TooCloseDistance))
                    continue;
                if (bot->GetMap()->isInLineOfSight(
                        x, y, z + bot->GetCollisionHeight(), tank->GetPositionX(), tank->GetPositionY(),
                        tank->GetPositionZ() + tank->GetCollisionHeight(), bot->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS,
                        VMAP::ModelIgnoreFlags::Nothing))
                    return side;
            }
        }
    }

    std::vector<CheckAngle> possibleAngles;
    float angleToTarget = 0.0f;
    float angleFleeFromCenter = bot->GetAngle(&pos) - (float)M_PI;
    if (currentTarget)
    {
        // Normally, move to left or right is the best position
        angleToTarget = bot->GetAngle(currentTarget);
        float angleLeft = angleToTarget + (float)M_PI / 2;
        float angleRight = angleToTarget - (float)M_PI / 2;
        possibleAngles.push_back({angleLeft, false});
        possibleAngles.push_back({angleRight, false});
        possibleAngles.push_back({angleToTarget + (float)M_PI, true});
        possibleAngles.push_back({angleToTarget, true});
        possibleAngles.push_back({angleFleeFromCenter, true});
    }
    else
    {
        possibleAngles.push_back({angleFleeFromCenter, false});
    }
    float farestDis = 0.0f;
    Position bestPos;
    for (CheckAngle& checkAngle : possibleAngles)
    {
        float angle = checkAngle.angle;
        std::list<FleeInfo>& infoList = AI_VALUE(std::list<FleeInfo>&, "recently flee info");
        if (!CheckLastFlee(angle, infoList))
        {
            continue;
        }
        bool strict = checkAngle.strict;
        float fleeDis = std::min(radius + 1.0f, sPlayerbotAIConfig.FleeDistance);
        float dx = bot->GetPositionX() + cos(angle) * fleeDis;
        float dy = bot->GetPositionY() + sin(angle) * fleeDis;
        float dz = bot->GetPositionZ();
        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                            bot->GetPositionZ(), dx, dy, dz))
        {
            continue;
        }
        Position fleePos{dx, dy, dz};
        if (strict && currentTarget &&
            fleePos.GetExactDist(currentTarget) - currentTarget->GetCombatReach() > sPlayerbotAIConfig.SpellDistance)
        {
            continue;
        }
        if (strict && currentTarget &&
            fleePos.GetExactDist(currentTarget) - currentTarget->GetCombatReach() <
                (sPlayerbotAIConfig.TooCloseDistance))
        {
            continue;
        }

        if (pos.GetExactDist(fleePos) > farestDis)
        {
            farestDis = pos.GetExactDist(fleePos);
            bestPos = fleePos;
        }
    }
    if (farestDis > 0.0f)
    {
        return bestPos;
    }
    return Position();
}

bool MovementAction::FleePosition(Position pos, float radius, uint32 minInterval)
{
    std::list<FleeInfo>& infoList = AI_VALUE(std::list<FleeInfo>&, "recently flee info");

    if (!infoList.empty() && infoList.back().timestamp + minInterval > getMSTime())
        return false;

    Position bestPos;
    if (PlayerbotAI::IsMelee(bot))
    {
        bestPos = BestPositionForMeleeToFlee(pos, radius);
    }
    else
    {
        bestPos = BestPositionForRangedToFlee(pos, radius);
    }
    if (bestPos != Position())
    {
        if (MoveTo(bot->GetMapId(), bestPos.GetPositionX(), bestPos.GetPositionY(), bestPos.GetPositionZ(), false,
                   false, true, false, MovementPriority::MOVEMENT_COMBAT))
        {
            uint32 curTS = getMSTime();
            while (!infoList.empty())
            {
                if (infoList.size() > 10 || infoList.front().timestamp + 5000 < curTS)
                {
                    infoList.pop_front();
                }
                else
                {
                    break;
                }
            }
            infoList.push_back({pos, radius, bot->GetAngle(&bestPos), curTS});
            return true;
        }
    }
    return false;
}

bool MovementAction::CheckLastFlee(float curAngle, std::list<FleeInfo>& infoList)
{
    uint32 curTS = getMSTime();
    curAngle = Position::NormalizeOrientation(curAngle);
    while (!infoList.empty())
    {
        if (infoList.size() > 10 || infoList.front().timestamp + 5000 < curTS)
        {
            infoList.pop_front();
        }
        else
        {
            break;
        }
    }
    for (FleeInfo& info : infoList)
    {
        // more than 5 sec
        if (info.timestamp + 5000 < curTS)
        {
            continue;
        }
        float revAngle = Position::NormalizeOrientation(info.angle + M_PI);
        // angle too close
        if (fabs(revAngle - curAngle) < M_PI / 4)
        {
            return false;
        }
    }
    return true;
}

bool CombatFormationMoveAction::isUseful()
{
    if (getMSTime() - moveInterval < uint32(lastMoveTimer))
        return false;

    if (bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL) != nullptr)
        return false;

    return true;
}

bool CombatFormationMoveAction::Execute(Event /*event*/)
{
    float dis = AI_VALUE(float, "disperse distance");
    if (dis <= 0.0f || (!bot->IsInCombat() && botAI->HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT)) ||
        (bot->IsInCombat() && botAI->HasStrategy("stay", BotState::BOT_STATE_COMBAT)))
        return false;
    Player* playerToLeave = NearestGroupMember(dis);
    if (playerToLeave && bot->GetExactDist(playerToLeave) < dis)
    {
        if (FleePosition(playerToLeave->GetPosition(), dis))
        {
            lastMoveTimer = getMSTime();
        }
    }
    return false;
}

Position CombatFormationMoveAction::AverageGroupPos(float dis, bool ranged, bool self)
{
    float averageX = 0, averageY = 0, averageZ = 0;
    int cnt = 0;
    Group* group = bot->GetGroup();
    if (!group)
    {
        return Position();
    }
    Group::MemberSlotList const& groupSlot = group->GetMemberSlots();
    for (Group::member_citerator itr = groupSlot.begin(); itr != groupSlot.end(); itr++)
    {
        Player* member = ObjectAccessor::FindPlayer(itr->guid);
        if (!member)
            continue;

        if (!self && member == bot)
            continue;

        if (ranged && !PlayerbotAI::IsRanged(member))
            continue;

        if (!member->IsAlive() || member->GetMapId() != bot->GetMapId() || member->IsCharmed() ||
            ServerFacade::instance().GetDistance2d(bot, member) > dis)
            continue;

        averageX += member->GetPositionX();
        averageY += member->GetPositionY();
        averageZ += member->GetPositionZ();
    }
    averageX /= cnt;
    averageY /= cnt;
    averageZ /= cnt;
    return Position(averageX, averageY, averageZ);
}

float CombatFormationMoveAction::AverageGroupAngle(Unit* from, bool ranged, bool self)
{
    Group* group = bot->GetGroup();
    if (!from || !group)
    {
        return 0.0f;
    }
    // float average = 0.0f;
    float sumX = 0.0f;
    float sumY = 0.0f;
    int cnt = 0;
    Group::MemberSlotList const& groupSlot = group->GetMemberSlots();
    for (Group::member_citerator itr = groupSlot.begin(); itr != groupSlot.end(); itr++)
    {
        Player* member = ObjectAccessor::FindPlayer(itr->guid);
        if (!member)
            continue;

        if (!self && member == bot)
            continue;

        if (ranged && !PlayerbotAI::IsRanged(member))
            continue;

        if (!member->IsAlive() || member->GetMapId() != bot->GetMapId() || member->IsCharmed() ||
            ServerFacade::instance().GetDistance2d(bot, member) > sPlayerbotAIConfig.SightDistance)
            continue;

        cnt++;
        sumX += member->GetPositionX() - from->GetPositionX();
        sumY += member->GetPositionY() - from->GetPositionY();
    }
    if (cnt == 0)
        return 0.0f;

    // unnecessary division
    // sumX /= cnt;
    // sumY /= cnt;

    return atan2(sumY, sumX);
}

Position CombatFormationMoveAction::GetNearestPosition(std::vector<Position> const& positions)
{
    Position result;
    for (Position const& pos : positions)
    {
        if (bot->GetExactDist(pos) < bot->GetExactDist(result))
            result = pos;
    }
    return result;
}

Player* CombatFormationMoveAction::NearestGroupMember(float dis)
{
    float nearestDis = 10000.0f;
    Player* result = nullptr;
    Group* group = bot->GetGroup();
    if (!group)
    {
        return result;
    }
    Group::MemberSlotList const& groupSlot = group->GetMemberSlots();
    for (Group::member_citerator itr = groupSlot.begin(); itr != groupSlot.end(); itr++)
    {
        Player* member = ObjectAccessor::FindPlayer(itr->guid);
        if (!member || !member->IsAlive() || member == bot || member->GetMapId() != bot->GetMapId() ||
            member->IsCharmed() || ServerFacade::instance().GetDistance2d(bot, member) > dis)
            continue;
        if (nearestDis > bot->GetExactDist(member))
        {
            result = member;
            nearestDis = bot->GetExactDist(member);
        }
    }
    return result;
}

static bool DungeonMeleeOnFoot(Player* bot, Unit* target)
{
    return bot->GetMap()->IsNonRaidDungeon() && bot->GetGroup() && !bot->GetGroup()->isRaidGroup() &&
           !bot->GetVehicle() && !bot->GetTransport() && !bot->IsInWater() && !bot->IsFlying() && !bot->IsFalling() &&
           target->IsCreature() && target->IsAlive() && bot->IsInMap(target) && !target->GetTransport();
}

// Mirror IsWithinLOSInMap from the proposed player position, including the target's scaled hit sphere.
static bool CanMeleeFrom(Player* bot, Unit* target, Position eye)
{
    if (eye.GetExactDist(target) >= bot->GetMeleeRange(target))
        return false;

    eye.m_positionZ += bot->GetCollisionHeight();
    Position const hit = target->GetHitSpherePointFor(eye);
    return bot->GetMap()->isInLineOfSight(eye.GetPositionX(), eye.GetPositionY(), eye.GetPositionZ(),
                                          hit.GetPositionX(), hit.GetPositionY(), hit.GetPositionZ(),
                                          bot->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing);
}

bool TankFaceAction::Execute(Event /*event*/)
{
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target)
        return false;

    if (!bot->GetGroup())
        return false;

    if (!bot->IsWithinMeleeRange(target) || target->isMoving())
        return false;

    if (!AI_VALUE2(bool, "has aggro", "current target"))
        return false;

    float averageAngle = AverageGroupAngle(target, true);

    if (averageAngle == 0.0f)
        return false;

    float deltaAngle = Position::NormalizeOrientation(averageAngle - target->GetAngle(bot));
    if (deltaAngle > M_PI)
        deltaAngle -= 2.0f * M_PI;  // -PI..PI

    float tolerable = M_PI_2;

    if (fabs(deltaAngle) > tolerable)
        return false;

    bool const checkContact = DungeonMeleeOnFoot(bot, target);
    float const offset = float(M_PI) * 3 / 5;
    float const dist = std::max(bot->GetExactDist(target), bot->GetMeleeRange(target) / 2) - bot->GetCombatReach() -
                       target->GetCombatReach();
    std::vector<Position> availablePos;
    for (float angle : {averageAngle + offset, averageAngle - offset})
    {
        float x, y, z;
        target->GetNearPoint(bot, x, y, z, 0.0f, dist, Position::NormalizeOrientation(angle));
        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                            bot->GetPositionZ(), x, y, z))
            continue;
        Position const pos(x, y, z);
        if (!CheckLastFlee(bot->GetAngle(&pos), AI_VALUE(std::list<FleeInfo>&, "recently flee info")))
            continue;
        if (checkContact && !CanMeleeFrom(bot, target, pos))
        {
            LOG_DEBUG("playerbots", "tank face rejected contact bot={} entry={} point={:.2f},{:.2f},{:.2f}",
                      bot->GetName(), target->GetEntry(), x, y, z);
            continue;
        }
        availablePos.push_back(pos);
    }
    if (availablePos.empty())
        return false;
    Position nearest = GetNearestPosition(availablePos);
    return MoveTo(bot->GetMapId(), nearest.GetPositionX(), nearest.GetPositionY(), nearest.GetPositionZ(), false, false,
                  false, true, MovementPriority::MOVEMENT_COMBAT);
}

bool RearFlankAction::isUseful()
{
    Unit const* target = GetTarget();
    if (!target)
        return false;

    // Need to double the front angle check to account for mirrored angle.
    bool inFront = target->HasInArc(2.f * minAngle, bot);
    // Rear check does not need to double this angle as the logic is inverted
    // and we are subtracting from 2pi.
    bool inRear = !target->HasInArc((2.f * M_PI) - maxAngle, bot);

    return inFront || inRear;
}

bool RearFlankAction::Execute(Event /*event*/)
{
    Unit const* target = GetTarget();
    if (!target)
        return false;

    float angle = frand(minAngle, maxAngle);
    float baseDistance = bot->GetMeleeRange(target) * 0.5f;
    Position leftFlank = target->GetPosition();
    Position rightFlank = target->GetPosition();
    Position* destination = nullptr;
    leftFlank.RelocatePolarOffset(angle, baseDistance + distance);
    rightFlank.RelocatePolarOffset(-angle, baseDistance + distance);

    if (bot->GetExactDist2d(leftFlank) < bot->GetExactDist2d(rightFlank))
    {
        destination = &leftFlank;
    }
    else
    {
        destination = &rightFlank;
    }

    return MoveTo(bot->GetMapId(), destination->GetPositionX(), destination->GetPositionY(),
                  destination->GetPositionZ(), false, false, false, true, MovementPriority::MOVEMENT_COMBAT);
}

Unit* BossRearFlankAction::GetTarget()
{
    return AI_VALUE2(Unit*, "find target", bossName);
}

bool DisperseSetAction::Execute(Event event)
{
    std::string const text = event.getParam();
    if (text == "disable")
    {
        RESET_AI_VALUE(float, "disperse distance");
        botAI->TellMasterNoFacing("Disable disperse");
        return true;
    }
    if (text == "enable" || text == "reset")
    {
        if (PlayerbotAI::IsMelee(bot))
        {
            SET_AI_VALUE(float, "disperse distance", DEFAULT_DISPERSE_DISTANCE_MELEE);
        }
        else
        {
            SET_AI_VALUE(float, "disperse distance", DEFAULT_DISPERSE_DISTANCE_RANGED);
        }
        float dis = AI_VALUE(float, "disperse distance");
        std::ostringstream out;
        out << "Enable disperse distance " << std::setprecision(2) << dis;
        botAI->TellMasterNoFacing(out.str());
        return true;
    }
    if (text == "increase")
    {
        float dis = AI_VALUE(float, "disperse distance");
        std::ostringstream out;
        if (dis <= 0.0f)
        {
            out << "Enable disperse first";
            botAI->TellMasterNoFacing(out.str());
            return true;
        }
        dis += 1.0f;
        SET_AI_VALUE(float, "disperse distance", dis);
        out << "Increase disperse distance to " << std::setprecision(2) << dis;
        botAI->TellMasterNoFacing(out.str());
        return true;
    }
    if (text == "decrease")
    {
        float dis = AI_VALUE(float, "disperse distance");
        dis -= 1.0f;
        if (dis <= 0.0f)
        {
            dis += 1.0f;
        }
        SET_AI_VALUE(float, "disperse distance", dis);
        std::ostringstream out;
        out << "Increase disperse distance to " << std::setprecision(2) << dis;
        botAI->TellMasterNoFacing(out.str());
        return true;
    }
    if (text.starts_with("set"))
    {
        float dis = -1.0f;
        ;
        sscanf(text.c_str(), "set %f", &dis);
        std::ostringstream out;
        if (dis < 0 || dis > 100.0f)
        {
            out << "Invalid disperse distance " << std::setprecision(2) << dis;
        }
        else
        {
            SET_AI_VALUE(float, "disperse distance", dis);
            out << "Set disperse distance to " << std::setprecision(2) << dis;
        }
        botAI->TellMasterNoFacing(out.str());
        return true;
    }
    std::ostringstream out;
    out << "Usage: disperse [enable | disable | increase | decrease | set {distance}]";
    float dis = AI_VALUE(float, "disperse distance");
    if (dis > 0.0f)
    {
        out << "(Current disperse distance: " << std::setprecision(2) << dis << ")";
    }
    botAI->TellMasterNoFacing(out.str());
    return true;
}

bool RunAwayAction::Execute(Event /*event*/) { return Flee(AI_VALUE(Unit*, "group leader")); }

bool MoveToLootAction::Execute(Event /*event*/)
{
    LootObjectStack* availableLoot = AI_VALUE(LootObjectStack*, "available loot");
    if (availableLoot->IsLootPending() || bot->GetLootGUID())
    {
        lootWatchGuid.Clear();
        return false;
    }

    LootObject loot = AI_VALUE(LootObject, "loot target");
    if (!loot.IsLootPossible(bot))
    {
        lootWatchGuid.Clear();
        return false;
    }

    WorldObject* target = loot.GetWorldObject(bot);
    if (!target)
        return false;

    float const distance = bot->GetDistance(target);
    uint32 const nowMs = getMSTime();

    constexpr uint32 evalGapMs = 10000;    // longer than the slowest out-of-combat tick (1-3 s)
    constexpr uint32 noProgressMs = 5000;  // give up on a target after 5s without progress
    constexpr float reachedMargin = 2.0f;  // near-target distance jitter margin

    if (loot.guid != lootWatchGuid || nowMs - lootWatchLastEvalMs > evalGapMs)
    {
        lootWatchGuid = loot.guid;
        lootWatchDistance = distance;
        lootWatchMs = nowMs;
    }
    else if (distance < lootWatchDistance - 0.5f)
    {
        lootWatchDistance = distance;
        lootWatchMs = nowMs;
    }
    lootWatchLastEvalMs = nowMs;

    // Drop a target the bot is not getting closer to (blocked path, pulled elsewhere), so the next
    // pickup chooses a closer reachable one. In a dungeon, also one left far behind: chosen within LootDistance on one
    // Oculus platform and kept on a drake, it walked the healer off the next one towards it (oc_eregos8 realm 3).
    bool const leftBehind = bot->GetMap()->IsDungeon() && distance > 2.0f * sPlayerbotAIConfig.LootDistance;
    if (leftBehind ||
        (distance > sPlayerbotAIConfig.ContactDistance + reachedMargin && nowMs - lootWatchMs >= noProgressMs))
    {
        availableLoot->DeferLoot(loot.guid);
        if (AI_VALUE(LootObject, "loot target").guid == loot.guid)
            context->GetValue<LootObject>("loot target")->Set(LootObject());
        lootWatchGuid.Clear();
        return false;
    }

    // Not a body beside a pack nobody pulled: the rogue walked 28 yd to one, a web winder 19 yd from it grabbed him, and
    // its pack killed him in three seconds with the tank 35 yd off (Ahn'kahet pack 560, heroic-unified wfull932 realm 1).
    // Deferred, it is looted once that pack is dead, if it still lies there.
    if (bot->GetMap()->IsNonRaidDungeon())
    {
        float const x = target->GetPositionX(), y = target->GetPositionY();
        float z = target->GetPositionZ();
        bot->UpdateAllowedPositionZ(x, y, z);
        if (Creature const* mob =
                PackWokenAt(bot, AI_VALUE(GuidVector, "possible targets no los"), nullptr, x, y, z, true))
        {
            LOG_DEBUG("playerbots", "loot bot={} body={} left for now: next to {}", bot->GetName(), target->GetName(),
                      mob->GetName());
            availableLoot->DeferLoot(loot.guid);
            context->GetValue<LootObject>("loot target")->Set(LootObject());
            lootWatchGuid.Clear();
            // One path covers the whole way: a patrol that came by since would still be walked into. Only this action's
            // own walk, as in DungeonRunAdvanceAction's stopWalk.
            LastMovement& lastMove = *context->GetValue<LastMovement&>("last movement");
            MotionMaster* motion = bot->GetMotionMaster();
            if (bot->isMoving() && lastMove.issuer == getName() &&
                motion->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE &&
                motion->GetMotionSlotType(MOTION_SLOT_CONTROLLED) == NULL_MOTION_TYPE)
            {
                bot->StopMoving();
                lastMove.lastdelayTime = 0;
                lastMove.lastMoveShort = WorldPosition();
            }
            return false;
        }
    }

    return MoveNear(target, sPlayerbotAIConfig.ContactDistance);
}

bool MoveOutOfEnemyContactAction::Execute(Event /*event*/)
{
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target)
        return false;

    return MoveTo(target, sPlayerbotAIConfig.ContactDistance);
}

bool MoveOutOfEnemyContactAction::isUseful() { return AI_VALUE2(bool, "inside target", "current target"); }

bool SetFacingTargetAction::Execute(Event /*event*/)
{
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target)
        return false;

    if (bot->HasUnitState(UNIT_STATE_IN_FLIGHT))
        return true;

    ServerFacade::instance().SetFacingTo(bot, target);
    botAI->SetNextCheckDelay(sPlayerbotAIConfig.ReactDelay);
    return true;
}

bool SetFacingTargetAction::isUseful() { return !AI_VALUE2(bool, "facing", "current target"); }

bool SetFacingTargetAction::isPossible()
{
    if (bot->isFrozen() || bot->IsPolymorphed() || (bot->isDead() && !bot->HasPlayerFlag(PLAYER_FLAGS_GHOST)) ||
        bot->IsBeingTeleported() || bot->HasConfuseAura() || bot->IsCharmed() || bot->HasStunAura() ||
        bot->IsInFlight() || bot->HasUnitState(UNIT_STATE_LOST_CONTROL))
        return false;

    return true;
}

bool SetBehindTargetAction::Execute(Event /*event*/)
{
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target)
        return false;

    if (target->GetVictim() == bot)
        return false;

    if (!bot->IsWithinMeleeRange(target) || target->isMoving())
        return false;

    Unit* tank = target->GetVictim();
    if (tank && tank->IsPlayer() && tank->getAttackers().size() > 1 && DungeonMeleeOnFoot(bot, target) &&
        bot->GetGroup()->IsMember(tank->GetGUID()) && PlayerbotAI::IsTank(tank->ToPlayer()) &&
        !PlayerbotAI::IsTank(bot) && !PlayerbotAI::IsRanged(bot) && !PlayerbotAI::IsHeal(bot))
    {
        // A flank of the focus target can still be in front of the other melee hitting its tank.
        auto const exposure = [&](Position const& point)
        {
            uint32 fronts = 0;
            for (Unit* mob : tank->getAttackers())
                if (mob && mob->IsCreature() && mob->IsAlive() && mob->GetVictim() == tank &&
                    mob->IsWithinMeleeRange(tank) && mob->HasInArc(float(M_PI), &point))
                    ++fronts;
            return fronts;
        };
        uint32 const current = exposure(*bot);
        if (!current || !IsMovingAllowed() || IsWaitingForLastMove(MovementPriority::MOVEMENT_COMBAT))
            return false;

        // GetNearPoint adds only the target's reach. Leave a body width to clear the pack.
        lastMoveTimer = getMSTime();
        float shortest = 0.0f;
        Position chosen;
        GuidVector const* nearby = nullptr;
        for (float side : {0.6f, -0.6f, 1.0f})
        {
            float x, y, z;
            float const angle = Position::NormalizeOrientation(target->GetOrientation() + side * float(M_PI));
            target->GetNearPoint(bot, x, y, z, 0.0f, bot->GetCombatReach(), angle);
            if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                                bot->GetPositionZ(), x, y, z))
                continue;
            Position const pos(x, y, z);
            float const step = bot->GetExactDist(pos);
            if (step < CONTACT_DISTANCE || target->HasInArc(float(M_PI), &pos) || !IsSameFloorDestination(x, y, z) ||
                IsDuplicateMove(x, y, z) ||
                !CheckLastFlee(bot->GetAngle(&pos), AI_VALUE(std::list<FleeInfo>&, "recently flee info")))
                continue;
            if ((shortest && step >= shortest) || exposure(pos) || !CanMeleeFrom(bot, target, pos))
                continue;
            if (!nearby)
                nearby = &AI_VALUE_REF(GuidVector, "possible targets no los");
            auto const wouldPull = [&](ObjectGuid const& guid)
            {
                Creature* add = ObjectAccessor::GetCreature(*bot, guid);
                return add && add->IsAlive() && !add->IsInCombat() &&
                       add->GetExactDist(pos) <= add->GetAggroRange(bot) + add->m_CombatDistance + CONTACT_DISTANCE;
            };
            if (std::any_of(nearby->begin(), nearby->end(), wouldPull))
                continue;
            shortest = step;
            chosen = pos;
        }
        if (!shortest)
            return false;
        bool const moved = MoveTo(bot->GetMapId(), chosen.GetPositionX(), chosen.GetPositionY(), chosen.GetPositionZ(),
                                  false, false, false, false, MovementPriority::MOVEMENT_COMBAT);
        if (moved)
            LOG_DEBUG("playerbots", "melee flank bot={} entry={} fronts={} remaining=0", bot->GetName(),
                      target->GetEntry(), current);
        return moved;
    }

    float deltaAngle = Position::NormalizeOrientation(target->GetOrientation() - target->GetAngle(bot));
    if (deltaAngle > M_PI)
        deltaAngle -= 2.0f * M_PI;  // -PI..PI

    float tolerable = M_PI_2;

    if (fabs(deltaAngle) > tolerable)
        return false;

    float goodAngle1 = Position::NormalizeOrientation(target->GetOrientation() + M_PI * 3 / 5);
    float goodAngle2 = Position::NormalizeOrientation(target->GetOrientation() - M_PI * 3 / 5);

    float dist = std::max(bot->GetExactDist(target), bot->GetMeleeRange(target) / 2) - bot->GetCombatReach() -
                 target->GetCombatReach();
    std::vector<Position> availablePos;
    float x, y, z;
    target->GetNearPoint(bot, x, y, z, 0.0f, dist, goodAngle1);
    if (bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                       bot->GetPositionZ(), x, y, z))
    {
        /// @todo: movement control now is a mess, prepare to rewrite
        std::list<FleeInfo>& infoList = AI_VALUE(std::list<FleeInfo>&, "recently flee info");
        Position pos(x, y, z);
        float angle = bot->GetAngle(&pos);
        if (CheckLastFlee(angle, infoList))
        {
            availablePos.push_back(Position(x, y, z));
        }
    }
    target->GetNearPoint(bot, x, y, z, 0.0f, dist, goodAngle2);
    if (bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                       bot->GetPositionZ(), x, y, z))
    {
        std::list<FleeInfo>& infoList = AI_VALUE(std::list<FleeInfo>&, "recently flee info");
        Position pos(x, y, z);
        float angle = bot->GetAngle(&pos);
        if (CheckLastFlee(angle, infoList))
        {
            availablePos.push_back(Position(x, y, z));
        }
    }
    if (availablePos.empty())
        return false;
    Position nearest = GetNearestPosition(availablePos);
    return MoveTo(bot->GetMapId(), nearest.GetPositionX(), nearest.GetPositionY(), nearest.GetPositionZ(), false, false,
                  false, true, MovementPriority::MOVEMENT_COMBAT);
}

bool MoveOutOfCollisionAction::Execute(Event /*event*/)
{
    float angle = M_PI * 2000 / frand(1.f, 1000.f);
    float distance = sPlayerbotAIConfig.FollowDistance;
    return MoveTo(bot->GetMapId(), bot->GetPositionX() + cos(angle) * distance,
                  bot->GetPositionY() + sin(angle) * distance, bot->GetPositionZ());
}

bool MoveOutOfCollisionAction::isUseful()
{
    // do not avoid collision on vehicle
    if (botAI->IsInVehicle())
        return false;

    return AI_VALUE2(bool, "collision", "self target") &&
           botAI->GetAiObjectContext()->GetValue<GuidVector>("nearest friendly players")->Get().size() < 15;
}

bool MoveRandomAction::Execute(Event /*event*/)
{
    float distance = sPlayerbotAIConfig.TooCloseDistance + urand(10, 30);

    Map* map = bot->GetMap();
    for (int i = 0; i < 3; ++i)
    {
        float x = bot->GetPositionX();
        float y = bot->GetPositionY();
        float z = bot->GetPositionZ();
        float angle = (float)rand_norm() * static_cast<float>(M_PI);
        x += urand(0, distance) * cos(angle);
        y += urand(0, distance) * sin(angle);

        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                            bot->GetPositionZ(), x, y, z))
            continue;
        if (map->IsInWater(bot->GetPhaseMask(), x, y, z, bot->GetCollisionHeight()))
            continue;

        bool moved = MoveTo(bot->GetMapId(), x, y, z, false, false, false, true);
        if (moved)
            return true;
    }

    return false;
}

bool MoveRandomAction::isUseful() { return !AI_VALUE(GuidPosition, "rpg target"); }

bool MoveInsideAction::Execute(Event /*event*/) { return MoveInside(bot->GetMapId(), x, y, bot->GetPositionZ(), distance); }

bool RotateAroundTheCenterPointAction::Execute(Event /*event*/)
{
    uint32 next_point = GetCurrWaypoint();
    if (MoveTo(bot->GetMapId(), waypoints[next_point].first, waypoints[next_point].second, bot->GetPositionZ(), false,
               false, false, false, MovementPriority::MOVEMENT_COMBAT))
    {
        call_counters += 1;
        return true;
    }
    return false;
}

bool MoveFromGroupAction::Execute(Event event)
{
    float distance = atoi(event.getParam().c_str());
    if (!distance)
        distance = 20.0f;  // flee distance from config is too small for this
    return MoveFromGroup(distance);
}

bool MoveAwayFromCreatureAction::Execute(Event /*event*/)
{
    GuidVector targets = AI_VALUE(GuidVector, "nearest npcs");

    // Find all creatures with the specified Id
    std::vector<Unit*> creatures;
    for (auto const& guid : targets)
    {
        Unit* unit = botAI->GetUnit(guid);
        if (unit && (alive && unit->IsAlive()) && unit->GetEntry() == creatureId)
        {
            creatures.push_back(unit);
        }
    }

    if (creatures.empty())
    {
        return false;
    }

    // Search for a safe position
    const int directions = 8;
    const float increment = 3.0f;
    float bestX = bot->GetPositionX();
    float bestY = bot->GetPositionY();
    float bestZ = bot->GetPositionZ();
    float maxSafetyScore = -1.0f;

    for (int i = 0; i < directions; ++i)
    {
        float angle = (i * 2 * M_PI) / directions;
        for (float distance = increment; distance <= 30.0f; distance += increment)
        {
            float moveX = bot->GetPositionX() + distance * cos(angle);
            float moveY = bot->GetPositionY() + distance * sin(angle);
            float moveZ = bot->GetPositionZ();

            // Check creature distance constraints
            bool isSafeFromCreatures = true;
            float minCreatureDist = std::numeric_limits<float>::max();
            for (Unit* creature : creatures)
            {
                float dist = creature->GetExactDist2d(moveX, moveY);
                if (dist < range)
                {
                    isSafeFromCreatures = false;
                    break;
                }
                if (dist < minCreatureDist)
                {
                    minCreatureDist = dist;
                }
            }

            if (isSafeFromCreatures && bot->IsWithinLOS(moveX, moveY, moveZ))
            {
                // A simple safety score: the minimum distance to any creature. Higher is better.
                if (minCreatureDist > maxSafetyScore)
                {
                    maxSafetyScore = minCreatureDist;
                    bestX = moveX;
                    bestY = moveY;
                    bestZ = moveZ;
                }
            }
        }
    }

    // Move to the best position found
    if (maxSafetyScore > 0.0f)
    {
        return MoveTo(bot->GetMapId(), bestX, bestY, bestZ, false, false, false, false,
                      MovementPriority::MOVEMENT_COMBAT);
    }

    return false;
}

bool MoveAwayFromCreatureAction::isPossible() { return bot->CanFreeMove(); }

bool MoveAwayFromPlayerWithDebuffAction::Execute(Event /*event*/)
{
    Group* const group = bot->GetGroup();

    if (!group)
        return false;

    std::vector<Player*> debuffedPlayers;

    for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
    {
        Player* player = gref->GetSource();
        if (player && player->IsAlive() && player->HasAura(spellId))
        {
            debuffedPlayers.push_back(player);
        }
    }

    if (debuffedPlayers.empty())
    {
        return false;
    }

    // Search for a safe position
    const int directions = 8;
    const float increment = 3.0f;
    float bestX = bot->GetPositionX();
    float bestY = bot->GetPositionY();
    float bestZ = bot->GetPositionZ();
    float maxSafetyScore = -1.0f;

    for (int i = 0; i < directions; ++i)
    {
        float angle = (i * 2 * M_PI) / directions;
        for (float distance = increment; distance <= (range + 5.0f); distance += increment)
        {
            float moveX = bot->GetPositionX() + distance * cos(angle);
            float moveY = bot->GetPositionY() + distance * sin(angle);
            float moveZ = bot->GetPositionZ();

            // Check creature distance constraints
            bool isSafeFromDebuffedPlayer = true;
            float minDebuffedPlayerDistance = std::numeric_limits<float>::max();
            for (Unit* debuffedPlayer : debuffedPlayers)
            {
                float dist = debuffedPlayer->GetExactDist2d(moveX, moveY);
                if (dist < range)
                {
                    isSafeFromDebuffedPlayer = false;
                    break;
                }
                if (dist < minDebuffedPlayerDistance)
                {
                    minDebuffedPlayerDistance = dist;
                }
            }

            if (isSafeFromDebuffedPlayer && bot->IsWithinLOS(moveX, moveY, moveZ))
            {
                // A simple safety score: the minimum distance to any debuffed player. Higher is better.
                if (minDebuffedPlayerDistance > maxSafetyScore)
                {
                    maxSafetyScore = minDebuffedPlayerDistance;
                    bestX = moveX;
                    bestY = moveY;
                    bestZ = moveZ;
                }
            }
        }
    }

    // Move to the best position found
    if (maxSafetyScore > 0.0f)
    {
        return MoveTo(bot->GetMapId(), bestX, bestY, bestZ, false, false, false, false,
                      MovementPriority::MOVEMENT_COMBAT, true);
    }

    return false;
}

bool MoveAwayFromPlayerWithDebuffAction::isPossible() { return bot->CanFreeMove(); }
