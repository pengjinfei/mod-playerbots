/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoSActions.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <list>
#include <string_view>

#include "AreaDefines.h"
#include "G3D/LineSegment.h"
#include "Group.h"
#include "InstanceScript.h"
#include "Log.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "PathGenerator.h"
#include "PerfMonitor.h"
#include "Playerbots.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "Timer.h"
#include "ThreatHelpers.h"

Unit* TribunalPickupProtectorAction::GetTarget() { return HoSTribunal::FindPickupProtectorTarget(botAI); }

bool TribunalPickupProtectorAction::Execute(Event event)
{
    // A queued high-priority pickup must not carry over to an unrelated current target.
    return GetTarget() && CastHandOfReckoningAction::Execute(event);
}

namespace
{
constexpr uint32 SPELL_PETRIFYING_GRIP = 50836;
constexpr int32 STONED_STACKS = 5;
constexpr float TRIBUNAL_GAZE_CLEARANCE = 6.0f;
constexpr float TRIBUNAL_GAZE_ESCAPE_DISTANCE = 12.0f;

float TribunalGazeEscapePathLength(Movement::PointsArray const& points, std::list<Creature*> const& gazes, float startZ)
{
    constexpr float MAX_GAZE_PATH_LENGTH = 30.0f;
    constexpr float FLOOR_TOLERANCE = 4.0f;
    constexpr float DISTANCE_TOLERANCE = 0.1f;
    if (points.size() < 2)
        return std::numeric_limits<float>::infinity();

    float length = 0.0f;
    for (size_t i = 0; i < points.size(); ++i)
    {
        if (std::fabs(points[i].z - startZ) > FLOOR_TOLERANCE)
            return std::numeric_limits<float>::infinity();
        if (i > 0)
            length += (points[i] - points[i - 1]).length();
    }
    if (length > MAX_GAZE_PATH_LENGTH)
        return std::numeric_limits<float>::infinity();

    for (Creature const* gaze : gazes)
    {
        G3D::Vector3 const center(gaze->GetPositionX(), gaze->GetPositionY(), 0.0f);
        if (gaze->GetExactDist2d(points.back().x, points.back().y) < TRIBUNAL_GAZE_CLEARANCE)
            return std::numeric_limits<float>::infinity();
        float clearance = std::min(gaze->GetExactDist2d(points.front().x, points.front().y), TRIBUNAL_GAZE_CLEARANCE);
        for (size_t i = 1; i < points.size(); ++i)
        {
            G3D::Vector3 const from(points[i - 1].x, points[i - 1].y, 0.0f);
            G3D::Vector3 const to(points[i].x, points[i].y, 0.0f);
            auto const segment = G3D::LineSegment::fromTwoPoints(from, to);
            double const distanceSquared =
                from == to ? (center - from).squaredMagnitude() : segment.distanceSquared(center);
            float const minimum = std::max(0.0f, clearance - DISTANCE_TOLERANCE);
            if (distanceSquared < minimum * minimum)
                return std::numeric_limits<float>::infinity();
            if ((to - center).length() >= TRIBUNAL_GAZE_CLEARANCE)
                clearance = TRIBUNAL_GAZE_CLEARANCE;
        }
    }
    return length;
}

constexpr float TRIBUNAL_PATH_START_TOLERANCE = 1.0f;
constexpr float TRIBUNAL_COLLISION_TOLERANCE = 0.1f;

bool IsFiniteTribunalPoint(G3D::Vector3 const& point)
{
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

float TribunalSmashEscapePathLength(Movement::PointsArray const& points, std::list<Creature*> const& sources,
                                    float startZ)
{
    constexpr float MAX_SMASH_PATH_LENGTH = 30.0f;
    constexpr float FLOOR_TOLERANCE = 4.0f;
    if (points.size() < 2)
        return std::numeric_limits<float>::infinity();

    float length = 0.0f;
    for (size_t i = 0; i < points.size(); ++i)
    {
        if (!IsFiniteTribunalPoint(points[i]) || std::fabs(points[i].z - startZ) > FLOOR_TOLERANCE)
            return std::numeric_limits<float>::infinity();
        if (i > 0)
            length += (points[i] - points[i - 1]).length();
    }
    if (!std::isfinite(length) || length > MAX_SMASH_PATH_LENGTH)
        return std::numeric_limits<float>::infinity();

    for (Creature const* source : sources)
    {
        G3D::Vector3 const center(source->GetPositionX(), source->GetPositionY(), 0.0f);
        if (!IsFiniteTribunalPoint(center) ||
            source->GetExactDist2d(points.back().x, points.back().y) < HoSTribunal::SMASH_CLEARANCE)
            return std::numeric_limits<float>::infinity();

        float clearance =
            std::min(source->GetExactDist2d(points.front().x, points.front().y), HoSTribunal::SMASH_CLEARANCE);
        for (size_t i = 1; i < points.size(); ++i)
        {
            G3D::Vector3 const from(points[i - 1].x, points[i - 1].y, 0.0f);
            G3D::Vector3 const to(points[i].x, points[i].y, 0.0f);
            auto const segment = G3D::LineSegment::fromTwoPoints(from, to);
            double const distanceSquared =
                from == to ? (center - from).squaredMagnitude() : segment.distanceSquared(center);
            float const minimum = std::max(0.0f, clearance - TRIBUNAL_COLLISION_TOLERANCE);
            if (distanceSquared < minimum * minimum)
                return std::numeric_limits<float>::infinity();
            clearance = std::min(HoSTribunal::SMASH_CLEARANCE, std::max(clearance, (to - center).length()));
        }
    }
    return length;
}

void CollectTribunalHealerHazards(Player* bot, std::list<Creature*>& sources, std::list<Creature*>& gazes)
{
    bot->GetCreatureListWithEntryInGrid(sources, HoSTribunal::NPC_CUSTODIAN, HoSTribunal::LOCAL_SCAN_RANGE);
    sources.remove_if([bot](Creature const* source) { return !HoSTribunal::IsSmashSource(bot, source); });
    bot->GetCreatureListWithEntryInGrid(gazes, NPC_SEARING_GAZE_TRIGGER, HoSTribunal::LOCAL_SCAN_RANGE);
    gazes.remove_if([bot](Creature const* gaze)
                    { return !gaze->IsAlive() || !bot->IsInMap(gaze) || !bot->InSamePhase(gaze); });
}

bool IsTribunalHealAnchor(Player* bot, Unit* anchor)
{
    return anchor && anchor->IsPlayer() && anchor->IsAlive() && bot->IsInMap(anchor) && bot->InSamePhase(anchor);
}

char const* TribunalHealingPointRejection(PlayerbotAI* botAI, G3D::Vector3 const& point, Unit* healTarget)
{
    Player* bot = botAI->GetBot();
    Unit* tank = botAI->GetAiObjectContext()->GetValue<Unit*>("main tank")->Get();
    float const range = botAI->GetRange("heal") - 2.0f;
    if (!std::isfinite(range) || range <= 0.0f || !IsFiniteTribunalPoint(point) || !IsTribunalHealAnchor(bot, tank) ||
        (healTarget && !IsTribunalHealAnchor(bot, healTarget)))
        return "no_heal_anchor";

    for (Unit* anchor : {tank, healTarget})
    {
        if (!anchor)
            continue;
        if (anchor->GetExactDist(point.x, point.y, point.z) > range)
            return "heal_range";
        if (!bot->GetMap()->isInLineOfSight(point.x, point.y, point.z + bot->GetCollisionHeight(),
                                            anchor->GetPositionX(), anchor->GetPositionY(),
                                            anchor->GetPositionZ() + anchor->GetCollisionHeight(), bot->GetPhaseMask(),
                                            LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
            return "heal_los";
    }
    return nullptr;
}

float MinimumTribunalPathClearance(Movement::PointsArray const& points, std::list<Creature*> const& sources)
{
    float clearance = std::numeric_limits<float>::infinity();
    for (Creature const* source : sources)
    {
        G3D::Vector3 const center(source->GetPositionX(), source->GetPositionY(), 0.0f);
        for (size_t i = 1; i < points.size(); ++i)
        {
            G3D::Vector3 const from(points[i - 1].x, points[i - 1].y, 0.0f);
            G3D::Vector3 const to(points[i].x, points[i].y, 0.0f);
            auto const segment = G3D::LineSegment::fromTwoPoints(from, to);
            double const distanceSquared =
                from == to ? (center - from).squaredMagnitude() : segment.distanceSquared(center);
            clearance = std::min(clearance, static_cast<float>(std::sqrt(distanceSquared)));
        }
    }
    return clearance;
}

char const* TribunalHealerPathRejection(PlayerbotAI* botAI, Movement::PointsArray const& points,
                                        std::list<Creature*> const& sources, std::list<Creature*> const& gazes,
                                        Unit* healTarget, Unit* retreatTarget, float& length)
{
    Player* bot = botAI->GetBot();
    if (points.size() < 2 || !IsFiniteTribunalPoint(points.front()))
        return "path_start";
    G3D::Vector3 const start(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    if ((points.front() - start).length() > TRIBUNAL_PATH_START_TOLERANCE)
        return "path_start";
    length = TribunalSmashEscapePathLength(points, {}, start.z);
    if (!std::isfinite(length))
        return "floor_or_length";
    if (!std::isfinite(TribunalSmashEscapePathLength(points, sources, start.z)))
        return "smash";
    if (!std::isfinite(TribunalGazeEscapePathLength(points, gazes, start.z)))
        return "gaze";
    if (char const* reason = TribunalHealingPointRejection(botAI, points.back(), healTarget))
        return reason;

    bool const alreadyClear = std::all_of(sources.begin(), sources.end(), [bot](Creature const* source)
                                          { return bot->GetExactDist2d(source) >= HoSTribunal::SMASH_CLEARANCE; });
    if (alreadyClear && retreatTarget && retreatTarget->IsInWorld() && bot->IsInMap(retreatTarget) &&
        bot->InSamePhase(retreatTarget) &&
        retreatTarget->GetExactDist2d(points.back().x, points.back().y) < bot->GetExactDist2d(retreatTarget) + 1.0f)
        return "retreat_progress";
    return nullptr;
}

bool TraceTribunalMovementResult(PlayerbotAI* botAI, std::string const& action, char const* reason, bool moved,
                                 Unit* healTarget = nullptr)
{
    if (!sLog->ShouldLog("playerbots.tribunaltaunt", LOG_LEVEL_TRACE))
        return moved;

    Player* bot = botAI->GetBot();
    Unit* current = botAI->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    Unit* tank = botAI->GetAiObjectContext()->GetValue<Unit*>("main tank")->Get();
    Aura const* smash = bot->GetAura(59865);
    Spell const* cast = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    Spell const* channel = bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
    auto const end = bot->movespline->FinalDestination();
    LOG_TRACE("playerbots.tribunaltaunt",
              "tribunal-healer-move app_ms={} action='{}' map={} instance={} bot={} name={} healer={} reason={} "
              "moved={} current={} tank={} heal_target={} pos={:.3f},{:.3f},{:.3f} can_move={} unit_state={} "
              "move_flags={} disable_move={} vehicle={} transport={} smash_aura={} smash_ms={} cast={} channel={} "
              "spline={} spline_finalized={} spline_end={:.3f},{:.3f},{:.3f}",
              getMSTime(), action, bot->GetMapId(), bot->GetInstanceId(), bot->GetGUID().ToString(), bot->GetName(),
              PlayerbotAI::IsHeal(bot), reason, moved, current ? current->GetGUID().ToString() : "none",
              tank ? tank->GetGUID().ToString() : "none", healTarget ? healTarget->GetGUID().ToString() : "none",
              bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), botAI->CanMove(), bot->GetUnitState(),
              bot->GetUnitMovementFlags(), bot->HasUnitFlag(UNIT_FLAG_DISABLE_MOVE), bot->GetVehicle() != nullptr,
              bot->GetDirectTransport() != nullptr, smash != nullptr, smash ? smash->GetDuration() : 0,
              cast ? cast->GetSpellInfo()->Id : 0, channel ? channel->GetSpellInfo()->Id : 0, bot->movespline->GetId(),
              bot->movespline->Finalized(), end.x, end.y, end.z);
    for (Unit const* anchor : {tank, healTarget})
        if (anchor)
            LOG_TRACE("playerbots.tribunaltaunt",
                      "tribunal-healer-anchor app_ms={} bot={} anchor={} pos={:.3f},{:.3f},{:.3f} "
                      "distance3d={:.3f} spline_end_distance3d={:.3f} current_los={}",
                      getMSTime(), bot->GetGUID().ToString(), anchor->GetGUID().ToString(), anchor->GetPositionX(),
                      anchor->GetPositionY(), anchor->GetPositionZ(), bot->GetExactDist(anchor),
                      anchor->GetExactDist(end.x, end.y, end.z), bot->IsWithinLOSInMap(anchor));
    std::list<Creature*> sources;
    bot->GetCreatureListWithEntryInGrid(sources, HoSTribunal::NPC_CUSTODIAN, HoSTribunal::LOCAL_SCAN_RANGE);
    for (Creature const* source : sources)
        if (HoSTribunal::IsSmashSource(bot, source))
            LOG_TRACE("playerbots.tribunaltaunt",
                      "tribunal-healer-smash-source app_ms={} bot={} source={} pos={:.3f},{:.3f},{:.3f} "
                      "distance2d={:.3f} spline_end_distance2d={:.3f}",
                      getMSTime(), bot->GetGUID().ToString(), source->GetGUID().ToString(), source->GetPositionX(),
                      source->GetPositionY(), source->GetPositionZ(), bot->GetExactDist2d(source),
                      source->GetExactDist2d(end.x, end.y));
    return moved;
}

template <typename DestinationCheck>
char const* FindTribunalHealerPath(PlayerbotAI* botAI, Unit* healTarget, Unit* retreatTarget,
                                   Movement::PointsArray& points, float& length, bool traceCandidates,
                                   DestinationCheck const& checkDestination)
{
    PerfMonitorScope scope(sPerfMonitor.acquire(PERF_MON_ACTION, "tribunal healer path selector"));
    Player* bot = botAI->GetBot();
    std::list<Creature*> sources;
    std::list<Creature*> gazes;
    CollectTribunalHealerHazards(bot, sources, gazes);
    if (sources.empty() && gazes.empty())
        return "no_hazard";

    Unit* tank = botAI->GetAiObjectContext()->GetValue<Unit*>("main tank")->Get();
    float const healRange = botAI->GetRange("heal");
    if (!IsTribunalHealAnchor(bot, tank) || (healTarget && !IsTribunalHealAnchor(bot, healTarget)) ||
        !std::isfinite(healRange) || healRange <= 2.0f)
        return "no_heal_anchor";

    G3D::Vector3 const start(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    for (float radius : {5.0f, 10.0f, 15.0f})
    {
        float bestLength = std::numeric_limits<float>::infinity();
        for (uint32 direction = 0; direction < 16; ++direction)
        {
            float const angle = direction * 2.0f * float(M_PI) / 16.0f;
            G3D::Vector3 request(start.x + radius * std::cos(angle), start.y + radius * std::sin(angle), start.z);
            request.z = bot->GetMap()->GetHeight(bot->GetPhaseMask(), request.x, request.y, start.z + 2.0f, true, 6.0f);
            char const* reason = nullptr;
            Movement::PointsArray candidate;
            float candidateLength = std::numeric_limits<float>::infinity();
            if (!IsFiniteTribunalPoint(request) || request.z <= INVALID_HEIGHT || std::fabs(request.z - start.z) > 4.0f)
                reason = "height";
            else
            {
                PathGenerator path(bot);
                PerfMonitorScope navigation(sPerfMonitor.acquire(PERF_MON_ACTION, "tribunal healer navigation"));
                if (!path.CalculatePath(request.x, request.y, request.z) || path.GetPathType() != PATHFIND_NORMAL ||
                    path.GetPath().size() < 2)
                    reason = "path_type";
                else
                    candidate = path.GetPath();
            }
            if (!reason)
            {
                if (!IsFiniteTribunalPoint(candidate.front()) ||
                    (candidate.front() - start).length() > TRIBUNAL_PATH_START_TOLERANCE)
                    reason = "path_start";
                else
                {
                    candidate.front() = start;
                    reason = TribunalHealerPathRejection(botAI, candidate, sources, gazes, healTarget, retreatTarget,
                                                         candidateLength);
                }
            }
            if (!reason)
                reason = checkDestination(candidate.back());
            if (!reason)
            {
                for (size_t i = 1; i < candidate.size(); ++i)
                {
                    auto const& from = candidate[i - 1];
                    G3D::Vector3 checked = candidate[i];
                    if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, from.x, from.y, from.z, checked.x,
                                                                        checked.y, checked.z) ||
                        !IsFiniteTribunalPoint(checked) ||
                        (checked - candidate[i]).length() > TRIBUNAL_COLLISION_TOLERANCE)
                    {
                        reason = "collision";
                        break;
                    }
                }
            }
            if (traceCandidates)
            {
                auto const end = candidate.empty() ? request : candidate.back();
                Unit* tank = botAI->GetAiObjectContext()->GetValue<Unit*>("main tank")->Get();
                float smashDistance = std::numeric_limits<float>::infinity();
                float gazeDistance = std::numeric_limits<float>::infinity();
                for (Creature const* source : sources)
                    smashDistance = std::min(smashDistance, source->GetExactDist2d(end.x, end.y));
                for (Creature const* gaze : gazes)
                    gazeDistance = std::min(gazeDistance, gaze->GetExactDist2d(end.x, end.y));
                LOG_TRACE("playerbots.tribunaltaunt",
                          "tribunal-healer-candidate app_ms={} bot={} radius={} direction={} reason={} "
                          "request={:.3f},{:.3f},{:.3f} end={:.3f},{:.3f},{:.3f} length={:.3f} "
                          "smash_distance={:.3f} gaze_distance={:.3f} min_smash_distance={:.3f} "
                          "min_gaze_distance={:.3f} tank_distance={:.3f} heal_check={}",
                          getMSTime(), bot->GetGUID().ToString(), radius, direction, reason ? reason : "valid",
                          request.x, request.y, request.z, end.x, end.y, end.z, candidateLength, smashDistance,
                          gazeDistance, MinimumTribunalPathClearance(candidate, sources),
                          MinimumTribunalPathClearance(candidate, gazes),
                          tank ? tank->GetExactDist(end.x, end.y, end.z) : -1.0f,
                          TribunalHealingPointRejection(botAI, end, healTarget) ? "rejected" : "valid");
            }
            if (!reason && candidateLength < bestLength)
            {
                bestLength = candidateLength;
                points = std::move(candidate);
            }
        }
        if (!points.empty())
        {
            length = bestLength;
            return nullptr;
        }
    }
    return "no_safe_intersection";
}

uint32 TribunalHealerGazeTier(PlayerbotAI* botAI, Movement::PointsArray const& points,
                              std::list<Creature*> const& sources, float startZ)
{
    if (!std::isfinite(TribunalSmashEscapePathLength(points, sources, startZ)))
        return 2;
    return TribunalHealingPointRejection(botAI, points.back(), nullptr) ? 1 : 0;
}

char const* StartTribunalHealerPath(PlayerbotAI* botAI, Movement::PointsArray& points, Unit* healTarget,
                                    Unit* retreatTarget, float& length, MovementIntent intent)
{
    Player* bot = botAI->GetBot();
    std::list<Creature*> sources;
    std::list<Creature*> gazes;
    CollectTribunalHealerHazards(bot, sources, gazes);
    if (char const* reason =
            TribunalHealerPathRejection(botAI, points, sources, gazes, healTarget, retreatTarget, length))
        return reason;
    G3D::Vector3 const end = points.back();
    // Preserve the checked path instead of letting a two-point spline calculate another route.
    if (points.size() == 2)
        points.insert(points.begin() + 1, (points.front() + end) * 0.5f);
    if (bot->IsSitState())
        bot->SetStandState(UNIT_STAND_STATE_STAND);
    uint32 const previousSpline = bot->movespline->GetId();
    bot->GetMotionMaster()->Clear();
    // shortcut: speed/resume may re-path a two-point remainder; recheck if restart telemetry shows danger.
    if (intent == MovementIntent::POSITIONING)
        bot->GetMotionMaster()->MovePoint(0, end.x, end.y, end.z, FORCED_MOVEMENT_NONE, 0.0f, 0.0f, false, false,
                                          MOTION_SLOT_ACTIVE, std::nullopt, &points);
    else
        bot->GetMotionMaster()->MoveSplinePath(&points);
    if (bot->movespline->GetId() == previousSpline || bot->movespline->Finalized())
        return "spline_not_started";
    auto const actualEnd = bot->movespline->FinalDestination();
    points.back() = actualEnd;
    char const* reason = TribunalHealerPathRejection(botAI, points, sources, gazes, healTarget, retreatTarget, length);
    if (!IsFiniteTribunalPoint(actualEnd) || (actualEnd - end).length() > TRIBUNAL_COLLISION_TOLERANCE || reason)
    {
        bot->GetMotionMaster()->Clear();
        bot->StopMoving();
        return reason ? reason : "spline_endpoint_rejected";
    }
    return nullptr;
}

struct PetrificationWindow
{
    int32 nextTick = 0;
    int32 period = 0;
    int32 stacks = 0;

    int32 TimeLeft() const { return stacks < STONED_STACKS ? nextTick + (STONED_STACKS - 1 - stacks) * period : 0; }

    float Distance(float speed, int32 time) const
    {
        if (period <= 0)
            return speed * time / IN_MILLISECONDS;

        float distance = 0.0f;
        int32 untilTick = nextTick;
        for (int32 stack = stacks; stack < STONED_STACKS && time > 0; ++stack)
        {
            int32 const elapsed = std::min(untilTick, time);
            // Grip reduces run speed by another 20% of the unaffected speed each tick.
            distance += speed * (STONED_STACKS - stack) * elapsed / (STONED_STACKS - stacks);
            time -= elapsed;
            untilTick = period;
        }
        return distance / IN_MILLISECONDS;
    }
};

PetrificationWindow GetPetrificationWindow(Unit const* unit)
{
    if (AuraEffect const* effect = unit->GetAuraEffect(DEBUFF_GROUND_SLAM, EFFECT_0))
    {
        Aura const* grip = unit->GetAura(SPELL_PETRIFYING_GRIP);
        return {std::max(0, effect->GetPeriodicTimer()), effect->GetAmplitude(), grip ? grip->GetStackAmount() : 0};
    }
    return {};
}

G3D::Vector3 ReachableSpreadPoint(Movement::PointsArray const& points, G3D::Vector3 start, float distance)
{
    for (size_t i = 1; i < points.size(); ++i)
    {
        G3D::Vector3 const segment = points[i] - start;
        float const length = segment.length();
        if (distance < length)
            return start + segment * (distance / length);
        distance -= length;
        start = points[i];
    }
    return points.back();
}

G3D::Vector3 SpreadPeerPosition(Unit const* unit, int32 window)
{
    Movement::MoveSpline const& spline = *unit->movespline;
    if (spline.Finalized() || spline.onTransport || spline.isCyclic() || unit->HasUnitState(UNIT_STATE_NOT_MOVE))
        return {unit->GetPositionX(), unit->GetPositionY(), unit->GetPositionZ()};
    if (window < 0)
        return spline.FinalDestination();

    // shortcut: extrapolate the active spline without predicting future path changes.
    float const velocity = spline.Velocity();
    if (velocity <= 0.0f)
        return {unit->GetPositionX(), unit->GetPositionY(), unit->GetPositionZ()};
    float const distance = GetPetrificationWindow(unit).Distance(std::min(velocity, unit->GetSpeed(MOVE_RUN)), window);
    int32 const elapsed =
        static_cast<int32>(std::min(distance * IN_MILLISECONDS / velocity, static_cast<float>(spline.timeElapsed())));
    Movement::MoveSpline projected = spline;
    projected.updateState(elapsed);
    return projected.ComputePosition();
}
}  // namespace

bool ShatterSpreadAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "krystallus");
    if (!boss) { return false; }
    // The tank keeps him where he is; the others spread round them.
    bool const tank = PlayerbotAI::IsTank(bot);
    if (tank || boss->GetVictim() == bot)
    {
        LOG_INFO("playerbots", "krystallus-tank-hold app_ms={} bot={} role_tank={} victim_is_self={}", getMSTime(),
                 bot->GetName(), tank, boss->GetVictim() == bot);
        return false;
    }

    bool const slammed = IsShatterPending(bot, boss);
    if (!slammed && !PlayerbotAI::IsRanged(bot) && !PlayerbotAI::IsHeal(bot))
        return false;
    float const radius = slammed ? 40.0f : 20.0f;
    float currentNearest = std::numeric_limits<float>::max();
    GuidVector const members = AI_VALUE(GuidVector, "group members");
    for (auto const& member : members)
    {
        Unit* unit = botAI->GetUnit(member);
        if (unit && unit != bot)
            currentNearest = std::min(currentNearest, bot->GetExactDist2d(unit));
    }

    if (currentNearest >= radius)
        return false;
    auto const priority = MovementPriority::MOVEMENT_COMBAT;
    UpdateMovementState();
    if (!IsMovingAllowed() || bot->HasUnitState(UNIT_STATE_NOT_MOVE) || bot->HasUnitFlag(UNIT_FLAG_DISABLE_MOVE) ||
        bot->IsMovementPreventedByCasting() || bot->GetVehicle() || bot->GetDirectTransport() ||
        IsWaitingForLastMove(priority))
        return false;

    PetrificationWindow const petrification = GetPetrificationWindow(bot);
    int32 const window = petrification.period > 0 ? petrification.TimeLeft() : -1;
    float const budget = window >= 0 ? petrification.Distance(bot->GetSpeed(MOVE_RUN), window) : 0.0f;
    G3D::Vector3 const start(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    std::vector<std::pair<Unit*, G3D::Vector3>> peers;
    peers.reserve(members.size());
    float currentScore = currentNearest;
    for (auto const& member : members)
    {
        Unit* unit = botAI->GetUnit(member);
        if (!unit || unit == bot)
            continue;
        G3D::Vector3 const position = SpreadPeerPosition(unit, window);
        peers.emplace_back(unit, position);
        currentScore = std::min(currentScore, std::hypot(position.x - start.x, position.y - start.y));
    }

    // Spread on Krystallus' platform only: stepping away from the nearest member without bounds took bots over its
    // edge, they fell among the Crystalline Shardlings below and died where the group could not reach them (full
    // runs 2333, 2334). Of the points a step away, the one farthest from every member, within reach of the boss and
    // on the bot's own level (no drop). Bound to his level instead, bots standing 30 yd down the slope had no point to
    // go to, stood together and four died to one Shatter (run 2341).
    constexpr float SPREAD_STEP = 5.0f;
    constexpr float SPREAD_SHORT_STEP = 2.5f;
    constexpr float SPREAD_PREPARATION_STEP = 1.25f;
    constexpr int SPREAD_DIRECTIONS = 12;
    constexpr int SPREAD_STANDARD_CANDIDATES = 4 * SPREAD_DIRECTIONS;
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
    uint32 losRejected = 0;
    // A healer who can see the tank keeps him in sight: spread points below the ledge cost the tank his heals (run 2523).
    Unit* const healTank = PlayerbotAI::IsHeal(bot) ? AI_VALUE(Unit*, "main tank") : nullptr;
    bool const keepTankInSight =
        healTank && healTank != bot && healTank->IsAlive() && bot->IsInMap(healTank) && bot->IsWithinLOSInMap(healTank);
    float bestScore = -1.0f;
    float bestStep = 0.0f;
    G3D::Vector3 bestReachable(0.0f, 0.0f, 0.0f);
    G3D::Vector3 bestEnd(0.0f, 0.0f, 0.0f);
    G3D::Vector3 bestRequest(0.0f, 0.0f, 0.0f);
    Movement::PointsArray bestPath;
    bool bestArc = false;
    for (int i = 0; i < SPREAD_STANDARD_CANDIDATES + SPREAD_DIRECTIONS; ++i)
    {
        if (i % SPREAD_DIRECTIONS == 0 && !bestPath.empty() && bestReachable == bestEnd)
            break;
        bool const preparationStep = i >= SPREAD_STANDARD_CANDIDATES;
        if (i == SPREAD_STANDARD_CANDIDATES &&
            (slammed || !bestPath.empty() || bot->getClass() != CLASS_SHAMAN || !PlayerbotAI::IsRangedDps(bot) ||
             PlayerbotAI::IsHeal(bot) || AI_VALUE(Unit*, "current target")))
            break;

        // A shorter step can stay on the platform when both full-length passes fail on the slope.
        float const step = preparationStep             ? SPREAD_PREPARATION_STEP
                           : i < 2 * SPREAD_DIRECTIONS ? SPREAD_STEP
                                                       : SPREAD_SHORT_STEP;
        bool const arc = (i / SPREAD_DIRECTIONS) % 2 != 0;
        // Keep a last-resort preparation step from moving farther out before the knockback.
        float const candidateRange = preparationStep ? bossDistance : bossRange;
        float const angle = (i % SPREAD_DIRECTIONS) * float(M_PI) / 6.0f;
        float x = bot->GetPositionX() + step * std::cos(angle);
        float y = bot->GetPositionY() + step * std::sin(angle);
        float const candidateDistance = boss->GetExactDist2d(x, y);
        if (candidateDistance > candidateRange)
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
    if (boss->GetExactDist2d(end.x, end.y) > candidateRange ||
        bot->GetExactDist2d(end.x, end.y) > step + SPREAD_BOUNDARY_INSET ||
        !std::all_of(points.begin(), points.end(),
                     [&](G3D::Vector3 const& point) { return validGround(point.z); }) ||
        !validGround(bot->GetMap()->GetHeight(bot->GetPhaseMask(), end.x, end.y, maxZ, true, 6.0f)) ||
        IsDuplicateMove(end.x, end.y, end.z))
    {
        ++pathRejected;
        continue;
    }
    G3D::Vector3 const reachable = window >= 0 ? ReachableSpreadPoint(points, start, budget) : end;
    if (keepTankInSight &&
        !bot->GetMap()->isInLineOfSight(reachable.x, reachable.y, reachable.z + bot->GetCollisionHeight(),
                                        healTank->GetPositionX(), healTank->GetPositionY(),
                                        healTank->GetPositionZ() + healTank->GetCollisionHeight(),
                                        bot->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
    {
        ++losRejected;
        continue;
    }
    float nearest = std::numeric_limits<float>::max();
    float nearestCurrent = std::numeric_limits<float>::max();
    for (auto const& [unit, position] : peers)
    {
        nearestCurrent = std::min(nearestCurrent, unit->GetExactDist2d(reachable.x, reachable.y));
        nearest = std::min(nearest, std::hypot(position.x - reachable.x, position.y - reachable.y));
    }
    nearest = std::min(nearest, nearestCurrent);
    if (nearestCurrent > currentNearest && nearest > currentScore && nearest > bestScore)
    {
        bestScore = nearest;
        bestStep = step;
        bestReachable = reachable;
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
         "request=({:.2f},{:.2f},{:.2f}) nav_z={:.2f} spline_end=({:.2f},{:.2f},{:.2f}) "
         "stone_ms={} budget={:.2f} reachable=({:.2f},{:.2f},{:.2f}) step={:.2f} los_rejected={}",
         getMSTime(), bot->GetName(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bossDistance,
         currentNearest, rangeRejected, groundRejected, bestScore, bestEnd.x, bestEnd.y, moved, slammed,
         bot->GetSpeed(MOVE_RUN), botAI->CanMove(), currentScore, bestArc, boss->GetPositionX(),
         boss->GetPositionY(), boss->GetPositionZ(), pathRejected, bestRequest.x, bestRequest.y, bestRequest.z,
         bestEnd.z, splineEnd.x, splineEnd.y, splineEnd.z, window, budget, bestReachable.x, bestReachable.y,
         bestReachable.z, bestStep, losRejected);
return moved;
    }

namespace
{
// The Shatter does nothing past its 30 yd radius (spell_krystallus_shatter_effect: damage x (r - d) / r): close in on
// the one to heal or be healed only that far, where in sight of it. Walked to 20 yd of the priest, a mage at 41% was
// 12.5 yd from it at the next Shatter and died (h31 realm 3).
bool ShatterSafeSight(Player* bot, Unit* target, float& x, float& y, float& z)
{
    constexpr float SHATTER_RADIUS = 30.0f;
    float const dist = bot->GetExactDist2d(target);
    if (dist <= SHATTER_RADIUS + 1.0f)
        return false;
    float const k = SHATTER_RADIUS / dist;
    x = target->GetPositionX() + (bot->GetPositionX() - target->GetPositionX()) * k;
    y = target->GetPositionY() + (bot->GetPositionY() - target->GetPositionY()) * k;
    z = bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, target->GetPositionZ() + 3.0f, true, 8.0f);
    return z > INVALID_HEIGHT && std::fabs(z - target->GetPositionZ()) <= 4.0f && target->IsWithinLOS(x, y, z + 2.0f);
}
}  // namespace

bool KrystallusHealerReachTankAction::Execute(Event /*event*/)
{
    Unit* tank = AI_VALUE(Unit*, "main tank");
    if (!tank || !tank->IsAlive())
    return false;

// Far off, close to 20 yd (outside the spread radius ring of the tank); if still blind that near, hug him.
float const closeTo = bot->GetExactDist2d(tank) > 25.0f ? 20.0f : 8.0f;
float x, y, z;
bool const safe = ShatterSafeSight(bot, tank, x, y, z);
bool const moved = safe ? MoveTo(bot->GetMapId(), x, y, z) : ReachCombatTo(tank, closeTo);
LOG_INFO("playerbots",
         "krystallus-healer-reach app_ms={} bot={} pos=({:.2f},{:.2f},{:.2f}) tank_dist={:.2f} los={} close_to={:.1f} "
         "shatter_safe={} moved={}",
         getMSTime(), bot->GetName(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
         bot->GetExactDist(tank), bot->IsWithinLOSInMap(tank), closeTo, safe, moved);
return moved;
}

Unit* KrystallusReachHealerAction::FindHealer(PlayerbotAI* botAI)
{
    Player* bot = botAI->GetBot();
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;
    Unit* best = nullptr;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (member && member != bot && member->IsAlive() && bot->IsInMap(member) && PlayerbotAI::IsHeal(member) &&
            (!best || bot->GetExactDist(member) < bot->GetExactDist(best)))
            best = member;
    }
    return best;
}

bool KrystallusReachHealerAction::Execute(Event /*event*/)
{
    Unit* healer = FindHealer(botAI);
    if (!healer)
        return false;
    float x, y, z;
    bool const safe = ShatterSafeSight(bot, healer, x, y, z);
    bool const moved = safe ? MoveTo(bot->GetMapId(), x, y, z) : ReachCombatTo(healer, 20.0f);
    LOG_INFO("playerbots",
             "krystallus-reach-healer app_ms={} bot={} hp={:.0f} healer_dist={:.1f} los={} shatter_safe={} moved={}",
             getMSTime(), bot->GetName(), bot->GetHealthPct(), bot->GetExactDist(healer),
             bot->IsWithinLOSInMap(healer), safe, moved);
    return moved;
}

bool TribunalInterruptStormcallerAction::Execute(Event /*event*/)
{
    std::string spell;
    Unit* stormcaller = HoSTribunal::StormcallerToInterrupt(botAI, bot, spell);
    if (!stormcaller)
        return false;
    // A player stops its own cast to kick; Spell::prepare refuses a new cast over one in progress.
    if (bot->IsNonMeleeSpellCast(false))
        bot->InterruptNonMeleeSpells(false);
    bool const cast = botAI->CastSpell(spell, stormcaller);
    LOG_INFO("playerbots", "tribunal-interrupt-stormcaller app_ms={} bot={} spell={} dist={:.1f} cast={}", getMSTime(),
             bot->GetName(), spell, bot->GetExactDist(stormcaller), cast);
    return cast;
}

bool AvoidLightningRingAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "sjonnir the ironshaper");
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

bool TribunalHealerFleeAction::isUseful()
{
    if (!HoSTribunal::IsHealerActive(botAI))
        return FleeAction::isUseful();
    if (bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
        return false;
    return AI_VALUE(bool, "tribunal healer smash exposure") || FleeAction::isUseful();
}

bool TribunalHealerFleeAction::Execute(Event event)
{
    if (!HoSTribunal::IsHealerActive(botAI))
        return FleeAction::Execute(event);
    auto const finish = [&](char const* reason, bool moved)
    { return TraceTribunalMovementResult(botAI, getName(), reason, moved); };
    auto const priority = MovementPriority::MOVEMENT_COMBAT;
    UpdateMovementState();
    if (!IsMovingAllowed() || bot->HasUnitState(UNIT_STATE_NOT_MOVE) || bot->HasUnitFlag(UNIT_FLAG_DISABLE_MOVE) ||
        bot->GetVehicle() || bot->GetDirectTransport())
        return finish("movement_blocked", false);
    if (bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL) || bot->IsMovementPreventedByCasting())
        return finish("casting", false);
    if (IsWaitingForLastMove(priority))
        return finish("previous_move_pending", false);

    uint32 const now = getMSTime();
    bool const traceCandidates = sLog->ShouldLog("playerbots.tribunaltaunt", LOG_LEVEL_TRACE) &&
                                 (!_lastCandidateTraceMs || getMSTimeDiff(_lastCandidateTraceMs, now) >= 1000);
    if (traceCandidates)
        _lastCandidateTraceMs = now;
    Movement::PointsArray points;
    float length = 0.0f;
    Unit* current = AI_VALUE(Unit*, "current target");
    char const* reason = FindTribunalHealerPath(botAI, nullptr, current, points, length, traceCandidates,
                                                [this](G3D::Vector3 const& end) -> char const*
                                                {
                                                    if (!IsSameFloorDestination(end.x, end.y, end.z, true))
                                                        return "floor";
                                                    return IsDuplicateMove(end.x, end.y, end.z) ? "duplicate" : nullptr;
                                                });
    if (reason && std::string_view(reason) == "no_hazard")
        return finish("parent_no_hazard", FleeAction::Execute(event));
    if (reason)
        return finish(reason, false);
    if (char const* rejected = StartTribunalHealerPath(botAI, points, nullptr, current, length, GetMovementIntent()))
        return finish(rejected, false);
    auto const end = points.back();
    float const delay =
        std::clamp(IN_MILLISECONDS * MoveDelay(length), 0.0f, static_cast<float>(sPlayerbotAIConfig.MaxWaitForMove));
    RecordLastMovement(bot->GetMapId(), end.x, end.y, end.z, delay, priority);
    return finish("started", true);
}

bool TribunalHealerReachToHealAction::Execute(Event event)
{
    if (!HoSTribunal::IsHealerActive(botAI))
        return ReachPartyMemberToHealAction::Execute(event);
    Unit* target = GetTarget();
    auto const finish = [&](char const* reason, bool moved)
    { return TraceTribunalMovementResult(botAI, getName(), reason, moved, target); };
    if (!ReachPartyMemberToHealAction::isUseful())
        return finish("not_useful", false);
    auto const priority = MovementPriority::MOVEMENT_COMBAT;
    UpdateMovementState();
    if (!IsMovingAllowed() || bot->HasUnitState(UNIT_STATE_NOT_MOVE) || bot->HasUnitFlag(UNIT_FLAG_DISABLE_MOVE) ||
        bot->GetVehicle() || bot->GetDirectTransport())
        return finish("movement_blocked", false);
    if (bot->IsMovementPreventedByCasting())
        return finish("casting", false);
    if (IsWaitingForLastMove(priority))
        return finish("previous_move_pending", false);

    uint32 const now = getMSTime();
    bool const traceCandidates = sLog->ShouldLog("playerbots.tribunaltaunt", LOG_LEVEL_TRACE) &&
                                 (!_lastCandidateTraceMs || getMSTimeDiff(_lastCandidateTraceMs, now) >= 1000);
    if (traceCandidates)
        _lastCandidateTraceMs = now;
    Movement::PointsArray points;
    float length = 0.0f;
    char const* reason = FindTribunalHealerPath(botAI, target, nullptr, points, length, traceCandidates,
                                                [this](G3D::Vector3 const& end) -> char const*
                                                {
                                                    if (!IsSameFloorDestination(end.x, end.y, end.z, true))
                                                        return "floor";
                                                    return IsDuplicateMove(end.x, end.y, end.z) ? "duplicate" : nullptr;
                                                });
    if (reason && std::string_view(reason) == "no_hazard")
        return finish("parent_no_hazard", ReachPartyMemberToHealAction::Execute(event));
    if (reason)
        return finish(reason, false);
    if (char const* rejected = StartTribunalHealerPath(botAI, points, target, nullptr, length, GetMovementIntent()))
        return finish(rejected, false);
    auto const end = points.back();
    float const delay =
        std::clamp(IN_MILLISECONDS * MoveDelay(length), 0.0f, static_cast<float>(sPlayerbotAIConfig.MaxWaitForMove));
    RecordLastMovement(bot->GetMapId(), end.x, end.y, end.z, delay, priority);
    return finish("started", true);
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
    // A tank off the room (up the stairs, after a stormcaller or a dark matter) is not followed: it took a shaman to
    // the spawn side and came back through it with four adds (h19 realm 6). The ranged anchor keeps the bot nearby.
    if (tank->GetExactDist2d(HoSTribunal::ROOM_HOLD_X, HoSTribunal::ROOM_HOLD_Y) > HoSTribunal::TANK_LEASH)
    {
        LOG_INFO("playerbots", "tribunal-ranged-los-regain app_ms={} bot={} target={} tank_off_room={:.1f} moved=false",
                 getMSTime(), bot->GetName(), target->GetEntry(),
                 tank->GetExactDist2d(HoSTribunal::ROOM_HOLD_X, HoSTribunal::ROOM_HOLD_Y));
        return false;
    }
    bool const moved = MoveNear(tank, 8.0f);
    LOG_INFO("playerbots", "tribunal-ranged-los-regain app_ms={} bot={} target={} target_dist={:.1f} "
                           "tank_dist={:.1f} bot_pos={:.1f},{:.1f},{:.1f} moved={}",
             getMSTime(), bot->GetName(), target->GetEntry(), bot->GetExactDist(target), tankDistance,
             bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), moved);
    return moved;
}

bool SjonnirStopAttackAction::Execute(Event /*event*/)
{
    bot->AttackStop();
    LOG_INFO("playerbots", "sjonnir-shield-stop app_ms={} bot={} hp={:.0f}", getMSTime(), bot->GetName(),
             bot->GetHealthPct());
    return true;
}

bool TribunalReturnToHoldAction::Execute(Event /*event*/)
{
    // The tank at the stair's foot, the others in the room out of its Cleaves' chain (HoSTribunal::TribunalSpot): all
    // on one spot, a mage 8 yd off the tank died to two Cleaves and a Ground Smash on the tank (h8 realm 5).
    float x, y;
    HoSTribunal::TribunalSpot(bot, x, y);
    float const dist = bot->GetExactDist2d(HoSTribunal::ROOM_HOLD_X, HoSTribunal::ROOM_HOLD_Y);
    if (!MoveTo(bot->GetMapId(), x, y, HoSTribunal::ROOM_HOLD_Z, false, false, false, false,
                MovementPriority::MOVEMENT_NORMAL))
        return false;
    LOG_INFO("playerbots", "tribunal-anchor app_ms={} bot={} dist={:.1f} spot_dist={:.1f}", getMSTime(),
             bot->GetName(), dist, bot->GetExactDist2d(x, y));
    return true;
}

bool TribunalStepOutOfCleaveAction::Execute(Event /*event*/)
{
    // The nearest spot out of every protector's Cleave chain and 10 yd clear of the custodians, in the room, in reach
    // of the tank.
    std::vector<Creature*> const adds = HoSTribunal::CleavingAdds(bot, 30.0f, false);
    float spotX, spotY;
    HoSTribunal::TribunalSpot(bot, spotX, spotY);
    Unit* tank = AI_VALUE(Unit*, "main tank");
    Map* map = bot->GetMap();
    float bestX = 0.0f, bestY = 0.0f, bestZ = 0.0f, bestMove = -1.0f;
    for (float step : { 6.0f, 10.0f, 14.0f })
        for (int k = 0; k < 12; ++k)
        {
            float const angle = float(k) * float(M_PI) / 6.0f;
            float const x = bot->GetPositionX() + step * std::cos(angle);
            float const y = bot->GetPositionY() + step * std::sin(angle);
            // Within its spot's leash, or the ranged anchor walks it back in at once.
            if (std::hypot(x - spotX, y - spotY) > HoSTribunal::RANGED_SPOT_LEASH ||
                (tank && tank != bot && tank->GetExactDist2d(x, y) > 30.0f))
                continue;
            bool clear = true;
            for (Creature* add : adds)
            {
                float const toAdd = add->GetExactDist2d(x, y);
                bool const exposed =
                    add->GetEntry() == 27983
                        ? add->GetVictim() != bot &&
                              (toAdd < 6.0f || HoSTribunal::InCleaveChain(add, x, y, HoSTribunal::CLEAVE_JUMP_CLEAR))
                        : toAdd < HoSTribunal::CLEAVE_CLEAR;
                if (exposed)
                    clear = false;
            }
            if (!clear)
                continue;
            float const z = map->GetHeight(bot->GetPhaseMask(), x, y, bot->GetPositionZ() + 3.0f, true, 6.0f);
            if (z <= INVALID_HEIGHT || std::fabs(z - bot->GetPositionZ()) > 4.0f)
                continue;
            if (bestMove < 0.0f || step < bestMove)
            {
                bestX = x;
                bestY = y;
                bestZ = z;
                bestMove = step;
            }
        }
    if (bestMove < 0.0f)
        return false;
    // As for the dark matter: the move is accepted while casting and the bot stays put; a mage that began a
    // Fireball as it stepped out stood 2 s more among three protectors and died to their Cleaves (h20 realm 5).
    bool const interrupted = bot->IsNonMeleeSpellCast(false);
    if (interrupted)
        bot->InterruptNonMeleeSpells(false);
    if (!MoveTo(bot->GetMapId(), bestX, bestY, bestZ, false, false, false, false, MovementPriority::MOVEMENT_COMBAT))
        return false;
    LOG_INFO("playerbots", "tribunal-step-out app_ms={} bot={} adds={} move={:.0f} interrupted={}", getMSTime(),
             bot->GetName(), adds.size(), bestMove, interrupted);
    return true;
}

bool TheurgistConeStepAsideAction::Execute(Event /*event*/)
{
    int32 const left = HoSTheurgist::ConeCastLeft(bot, bot->GetPositionX(), bot->GetPositionY(), 3.0f, 2.0f);
    if (left < 0 || !IsMovingAllowed() || IsWaitingForLastMove(MovementPriority::MOVEMENT_FORCED))
        return false;
    // Off every line being cast, within 30 yd of the tank to heal or be healed, the nearest first; no further than can
    // be walked before it lands (0.3 s to spare) - too far is not worth the interrupted cast.
    float const walk = float(left - 300) / 1000.0f * bot->GetSpeed(MOVE_RUN);
    Unit* tank = AI_VALUE(Unit*, "main tank");
    GuidVector const nearby = AI_VALUE(GuidVector, "possible targets no los");
    bool interrupted = false;
    int refused = 0;
    for (float step = 2.0f; step <= walk && refused < 3; step += 1.5f)
    {
        for (int k = 0; k < 16 && refused < 3; ++k)
        {
            float const angle = float(k) * float(M_PI) / 8.0f;
            float const x = bot->GetPositionX() + step * std::cos(angle);
            float const y = bot->GetPositionY() + step * std::sin(angle);
            if (HoSTheurgist::ConeCastLeft(bot, x, y, 5.0f, 2.5f) >= 0 ||
                HoSConstruct::InShortCircuit(botAI, x, y, 12.5f))
                continue;
            if (tank && tank != bot && tank->GetExactDist2d(x, y) > 30.0f)
                continue;
            float const z = bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, bot->GetPositionZ() + 3.0f, true, 6.0f);
            if (z <= INVALID_HEIGHT || std::fabs(z - bot->GetPositionZ()) > 3.0f || !bot->IsWithinLOS(x, y, z + 1.5f))
                continue;
            if (tank && PlayerbotAI::IsHeal(bot) && !tank->IsWithinLOS(x, y, z + 1.5f))
                continue;
            Position const at(x, y, z);
            if (std::any_of(nearby.begin(), nearby.end(), [&](ObjectGuid const& guid)
                {
                    Creature* add = ObjectAccessor::GetCreature(*bot, guid);
                    return add && add->IsAlive() && !add->IsInCombat() &&
                           add->GetExactDist(at) <= add->GetAggroRange(bot) + add->m_CombatDistance + CONTACT_DISTANCE;
                }))
                continue;
            if (bot->IsNonMeleeSpellCast(false))
            {
                interrupted = true;
                bot->InterruptNonMeleeSpells(false);
            }
            if (!MoveTo(bot->GetMapId(), x, y, z, false, false, false, false, MovementPriority::MOVEMENT_FORCED))
            {
                ++refused;
                continue;
            }
            LOG_INFO("playerbots", "theurgist-cone-step app_ms={} bot={} move={:.1f} left={} interrupted={}",
                     getMSTime(), bot->GetName(), step, left, interrupted);
            return true;
        }
    }
    LOG_INFO("playerbots", "theurgist-cone-step app_ms={} bot={} none left={}", getMSTime(), bot->GetName(), left);
    return false;
}

bool ConstructShortCircuitStepAction::Execute(Event /*event*/)
{
    // Out of every casting construct's 10 yd (clear 12.5), within 30 yd of the tank, nearest first.
    Unit* tank = AI_VALUE(Unit*, "main tank");
    float bestX = 0.0f, bestY = 0.0f, bestZ = 0.0f, best = -1.0f;
    for (float step : {4.0f, 7.0f, 10.0f, 13.0f})
    {
        for (int k = 0; k < 12; ++k)
        {
            float const angle = float(k) * float(M_PI) / 6.0f;
            float const x = bot->GetPositionX() + step * std::cos(angle);
            float const y = bot->GetPositionY() + step * std::sin(angle);
            if (HoSConstruct::InShortCircuit(botAI, x, y, 12.5f))
                continue;
            if (tank && tank != bot && tank->GetExactDist2d(x, y) > 30.0f)
                continue;
            float const z = bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, bot->GetPositionZ() + 3.0f, true, 6.0f);
            if (z <= INVALID_HEIGHT || std::fabs(z - bot->GetPositionZ()) > 3.0f ||
                !bot->IsWithinLOS(x, y, z + 1.5f))
                continue;
            best = step;
            bestX = x;
            bestY = y;
            bestZ = z;
            break;
        }
        if (best >= 0.0f)
            break;
    }
    if (best < 0.0f)
        return false;
    bool const interrupted = bot->IsNonMeleeSpellCast(false);
    if (interrupted)
        bot->InterruptNonMeleeSpells(false);
    if (!MoveTo(bot->GetMapId(), bestX, bestY, bestZ, false, false, false, false, MovementPriority::MOVEMENT_FORCED))
        return false;
    LOG_INFO("playerbots", "construct-short-circuit-step app_ms={} bot={} move={:.1f} interrupted={}", getMSTime(),
             bot->GetName(), best, interrupted);
    return true;
}

bool MaidenTankIntoStormAction::Execute(Event /*event*/)
{
    float x, y;
    if (!HoSMaiden::StormForShock(botAI, bot, x, y))
        return false;
    float const move = bot->GetExactDist2d(x, y);
    if (move >= 0.5f && MoveTo(bot->GetMapId(), x, y, bot->GetPositionZ(), false, false, false, false,
                               MovementPriority::MOVEMENT_FORCED))
        LOG_INFO("playerbots", "maiden-tank-into-storm app_ms={} bot={} move={:.1f}", getMSTime(), bot->GetName(),
                 move);
    // Until it lands nothing else moves the tank: "avoid aoe" would take it straight out again.
    return true;
}

bool MaidenMeleeOutOfStormAction::Execute(Event /*event*/)
{
    Unit* maiden = HoSMaiden::MeleeMaiden(botAI, bot);
    if (!maiden)
        return false;
    std::vector<HoSMaiden::Storm> const storms = HoSMaiden::Storms(bot);
    float x = 0.0f, y = 0.0f, z = bot->GetPositionZ();
    bool const inReach = HoSMaiden::MeleeSpotOutOfStorm(bot, maiden, storms, x, y, z);
    if (!inReach)
    {
        // She stands deep in it: out of the storm the bot is in, straight away from its centre; the multiplier holds
        // "reach melee" until a spot by her is clear.
        for (HoSMaiden::Storm const& storm : storms)
        {
            float const d = std::hypot(bot->GetPositionX() - storm.x, bot->GetPositionY() - storm.y);
            if (d >= storm.r + 0.5f)
                continue;
            float const angle = d > 0.1f ? std::atan2(bot->GetPositionY() - storm.y, bot->GetPositionX() - storm.x)
                                         : maiden->GetAngle(bot);
            x = storm.x + (storm.r + 2.0f) * std::cos(angle);
            y = storm.y + (storm.r + 2.0f) * std::sin(angle);
            break;
        }
    }
    if (bot->GetExactDist2d(x, y) < 1.0f)
        return false;
    if (!MoveTo(bot->GetMapId(), x, y, z, false, false, false, false, MovementPriority::MOVEMENT_FORCED))
        return false;
    LOG_INFO("playerbots", "maiden-melee-out-of-storm app_ms={} bot={} storms={} in_reach={} move={:.1f}",
             getMSTime(), bot->GetName(), storms.size(), inReach, bot->GetExactDist2d(x, y));
    return true;
}

bool TribunalMeleeOutOfCleaveAction::Execute(Event /*event*/)
{
    // A spot in melee reach of its target, behind it and out of every other protector's Cleave chain, nearest first.
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target || !target->IsAlive())
        return false;
    std::vector<Creature*> const adds = HoSTribunal::CleavingAdds(bot, 25.0f, true);
    float const reach = target->GetCombatReach() + 1.0f;
    Map* map = bot->GetMap();
    float bestX = 0.0f, bestY = 0.0f, bestZ = 0.0f, bestMove = -1.0f;
    for (int k = 0; k < 16; ++k)
    {
        float const angle = float(k) * float(M_PI) / 8.0f;
        float const x = target->GetPositionX() + reach * std::cos(angle);
        float const y = target->GetPositionY() + reach * std::sin(angle);
        Position const at(x, y, target->GetPositionZ());
        if (target->HasInArc(float(M_PI), &at))
            continue;
        bool clear = true;
        for (Creature* add : adds)
            if (add != target && HoSTribunal::InCleaveChain(add, x, y, HoSTribunal::CLEAVE_JUMP_EXPOSED))
                clear = false;
        if (!clear)
            continue;
        float const z = map->GetHeight(bot->GetPhaseMask(), x, y, bot->GetPositionZ() + 3.0f, true, 6.0f);
        if (z <= INVALID_HEIGHT || std::fabs(z - bot->GetPositionZ()) > 4.0f)
            continue;
        float const move = bot->GetExactDist2d(x, y);
        if (bestMove < 0.0f || move < bestMove)
        {
            bestX = x;
            bestY = y;
            bestZ = z;
            bestMove = move;
        }
    }
    // No such spot (protectors on all sides of the tank): the rear, as before.
    if (bestMove < 0.0f)
    {
        float const behind = target->GetOrientation() + float(M_PI);
        bestX = target->GetPositionX() + reach * std::cos(behind);
        bestY = target->GetPositionY() + reach * std::sin(behind);
        bestZ = target->GetPositionZ();
    }
    // Already there: nothing better to do, leave the tick to the attacks (a move in place each tick starved them).
    if (bot->GetExactDist2d(bestX, bestY) < 1.0f)
        return false;
    if (!MoveTo(bot->GetMapId(), bestX, bestY, bestZ, false, false, false, false, MovementPriority::MOVEMENT_COMBAT))
        return false;
    LOG_INFO("playerbots", "tribunal-melee-out-of-cleave app_ms={} bot={} adds={} move={:.1f} clear={}", getMSTime(),
             bot->GetName(), adds.size(), bot->GetExactDist2d(bestX, bestY), bestMove >= 0.0f);
    return true;
}

bool TribunalFleeDarkMatterAction::Execute(Event /*event*/)
{
    G3D::Vector3 landing;
    if (!HoSTribunal::DarkMatterLanding(bot, landing))
        return false;
    // Out of its reach on this floor, at the spot nearest the room's: fled straight away from it, a shaman it was
    // falling on went up to where the protectors come down and two of them killed it (h8 realm 3).
    Map* map = bot->GetMap();
    // Not across it: off its landing point, only on the bot's own side.
    bool const under = bot->GetExactDist2d(landing.x, landing.y) < 3.0f;
    float const away = std::atan2(bot->GetPositionY() - landing.y, bot->GetPositionX() - landing.x);
    bool const tank = PlayerbotAI::IsTank(bot);
    float const clear = tank ? HoSTribunal::DARK_MATTER_TANK_CLEAR : HoSTribunal::DARK_MATTER_CLEAR;
    // Each towards its own spot: the tank on the side the waves come from, the others on the far side. Towards the
    // room's hold a mage fled onto the tank's spot under three protectors and died to two Cleaves (h27 realm 6).
    float refX = HoSTribunal::ROOM_HOLD_X, refY = HoSTribunal::ROOM_HOLD_Y;
    HoSTribunal::TribunalSpot(bot, refX, refY);
    // Nor into a Cleave chain: a protector's front half within its jump of the point, or a custodian's reach.
    std::vector<Creature*> const adds =
        tank ? std::vector<Creature*>() : HoSTribunal::CleavingAdds(bot, 45.0f, false);
    auto const exposed = [&](float x, float y)
    {
        for (Creature* add : adds)
        {
            if (add->GetVictim() == bot)
                continue;
            bool const custodian = add->GetEntry() == HoSTribunal::NPC_CUSTODIAN;
            if (custodian ? add->GetExactDist2d(x, y) < HoSTribunal::CLEAVE_CLEAR
                          : HoSTribunal::InCleaveChain(add, x, y, HoSTribunal::CLEAVE_JUMP_CLEAR))
                return true;
        }
        return false;
    };
    float bestX = 0.0f, bestY = 0.0f, bestZ = 0.0f, bestDist = -1.0f;
    for (int step = 0; step < 12; ++step)
    {
        float const angle = float(step) * float(M_PI) / 6.0f;
        if (!under && std::cos(angle - away) < 0.0f)
            continue;
        float const x = landing.x + clear * std::cos(angle);
        float const y = landing.y + clear * std::sin(angle);
        float const z = map->GetHeight(bot->GetPhaseMask(), x, y, bot->GetPositionZ() + 3.0f, true, 6.0f);
        if (z <= INVALID_HEIGHT || std::fabs(z - bot->GetPositionZ()) > 4.0f || exposed(x, y))
            continue;
        float const toRoom = std::hypot(x - refX, y - refY);
        if (bestDist < 0.0f || toRoom < bestDist)
        {
            bestX = x;
            bestY = y;
            bestZ = z;
            bestDist = toRoom;
        }
    }
    if (bestDist < 0.0f)
        return false;
    // A channel holds the bot in place though the move is accepted: a mage kept channelling Blizzard under it for
    // three seconds and died (h9 realm 8); half the hits left on the ranged came mid-cast (h5-h9).
    bool const interrupted = bot->IsNonMeleeSpellCast(false);
    if (interrupted)
        bot->InterruptNonMeleeSpells(false);
    if (!MoveTo(bot->GetMapId(), bestX, bestY, bestZ, false, false, false, false, MovementPriority::MOVEMENT_FORCED))
        return false;
    LOG_INFO("playerbots", "tribunal-dark-matter app_ms={} bot={} landing=({:.1f},{:.1f}) dist={:.1f} "
             "dest=({:.1f},{:.1f},{:.1f}) to_room={:.1f} interrupted={}", getMSTime(), bot->GetName(), landing.x,
             landing.y, bot->GetExactDist2d(landing.x, landing.y), bestX, bestY, bestZ, bestDist, interrupted);
    return true;
}

bool TribunalFleeSearingGazeAction::Execute(Event /*event*/)
{
    uint32 const started = getMSTime();
    Creature* gaze = bot->FindNearestCreature(NPC_SEARING_GAZE_TRIGGER, 5.0f);
    if (!gaze)
    {
        LOG_TRACE("playerbots.tribunaltaunt", "tribunal-gaze-action app_ms={} bot={} guid={} result=no_gaze", started,
                  bot->GetName(), bot->GetGUID().ToString());
        return false;
    }

    LOG_TRACE("playerbots.tribunaltaunt",
              "tribunal-gaze-action app_ms={} bot={} guid={} result=begin gaze={} distance2d={:.3f}", started,
              bot->GetName(), bot->GetGUID().ToString(), gaze->GetGUID().ToString(), bot->GetExactDist2d(gaze));
    auto const finish = [&](char const* reason, bool moved)
    {
        auto const end = bot->movespline->FinalDestination();
        LOG_TRACE("playerbots.tribunaltaunt",
                  "tribunal-gaze-action app_ms={} started_ms={} bot={} guid={} result=end gaze={} reason={} moved={} "
                  "spline={} spline_finalized={} spline_end={:.3f},{:.3f},{:.3f}",
                  getMSTime(), started, bot->GetName(), bot->GetGUID().ToString(), gaze->GetGUID().ToString(), reason,
                  moved, bot->movespline->GetId(), bot->movespline->Finalized(), end.x, end.y, end.z);
        return TraceTribunalMovementResult(botAI, getName(), reason, moved);
    };
    auto const priority = MovementPriority::MOVEMENT_COMBAT;
    UpdateMovementState();
    if (!IsMovingAllowed() || bot->HasUnitState(UNIT_STATE_NOT_MOVE) || bot->HasUnitFlag(UNIT_FLAG_DISABLE_MOVE) ||
        bot->GetVehicle() || bot->GetDirectTransport())
        return finish("movement_blocked", false);
    if (bot->IsMovementPreventedByCasting())
        return finish("casting", false);
    if (IsWaitingForLastMove(priority))
        return finish("previous_move_pending", false);

    constexpr uint32 CANDIDATE_COUNT = 16;
    constexpr float PATH_START_TOLERANCE = 1.0f;
    constexpr float FLOOR_TOLERANCE = 4.0f;
    constexpr float COLLISION_TOLERANCE = 0.1f;
    bool const preferHealerSafety = HoSTribunal::IsHealerActive(botAI);
    std::list<Creature*> smashSources;
    if (preferHealerSafety)
    {
        bot->GetCreatureListWithEntryInGrid(smashSources, HoSTribunal::NPC_CUSTODIAN, HoSTribunal::LOCAL_SCAN_RANGE);
        smashSources.remove_if([this](Creature const* source) { return !HoSTribunal::IsSmashSource(bot, source); });
    }
    bool const traceCandidates = sLog->ShouldLog("playerbots.tribunaltaunt", LOG_LEVEL_TRACE) &&
                                 (!_lastCandidateTraceMs || getMSTimeDiff(_lastCandidateTraceMs, started) >= 1000);
    if (traceCandidates)
        _lastCandidateTraceMs = started;
    std::list<Creature*> gazes;
    bot->GetCreatureListWithEntryInGrid(gazes, NPC_SEARING_GAZE_TRIGGER, 30.0f + TRIBUNAL_GAZE_CLEARANCE);
    gazes.remove(gaze);
    gazes.remove_if(
        [this](Creature const* other)
        {
            return !other->IsAlive() || !bot->IsInMap(other) || !bot->InSamePhase(other) ||
                   std::fabs(other->GetPositionZ() - bot->GetPositionZ()) > TRIBUNAL_GAZE_CLEARANCE;
        });
    gazes.push_front(gaze);
    G3D::Vector3 const start(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    Movement::PointsArray points;
    float length = 0.0f;
    uint32 selectedTier = 3;
    uint32 selectedDirection = 0;
    float const startAngle = gaze->GetAngle(bot);
    for (uint32 i = 0; i < CANDIDATE_COUNT; ++i)
    {
        int32 const offset = int32((i + 1) / 2) * (i % 2 ? 1 : -1);
        float const angle = startAngle + offset * 2.0f * float(M_PI) / CANDIDATE_COUNT;
        float const x = gaze->GetPositionX() + TRIBUNAL_GAZE_ESCAPE_DISTANCE * std::cos(angle);
        float const y = gaze->GetPositionY() + TRIBUNAL_GAZE_ESCAPE_DISTANCE * std::sin(angle);
        float const z = bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, bot->GetPositionZ() + 2.0f, true, 6.0f);
        auto const traceRejection = [&](char const* reason)
        {
            if (traceCandidates)
                LOG_TRACE(
                    "playerbots.tribunaltaunt",
                    "tribunal-gaze-rejection app_ms={} bot={} candidate={} reason={} request={:.3f},{:.3f},{:.3f}",
                    getMSTime(), bot->GetGUID().ToString(), i, reason, x, y, z);
        };
        if (!IsFiniteTribunalPoint({x, y, z}) || z <= INVALID_HEIGHT ||
            std::fabs(z - bot->GetPositionZ()) > FLOOR_TOLERANCE)
        {
            traceRejection("height");
            continue;
        }

        PathGenerator path(bot);
        if (!path.CalculatePath(x, y, z) || path.GetPathType() != PATHFIND_NORMAL || path.GetPath().size() < 2)
        {
            traceRejection("path_type");
            continue;
        }
        Movement::PointsArray candidate = path.GetPath();
        if (!std::all_of(candidate.begin(), candidate.end(), IsFiniteTribunalPoint) ||
            (candidate.front() - start).length() > PATH_START_TOLERANCE)
        {
            traceRejection("path_start_or_nonfinite");
            continue;
        }
        candidate.front() = start;
        G3D::Vector3 const& end = candidate.back();
        float const candidateLength = TribunalGazeEscapePathLength(candidate, gazes, bot->GetPositionZ());
        if (!std::isfinite(candidateLength))
        {
            traceRejection("gaze_geometry_or_length");
            continue;
        }
        if (!IsSameFloorDestination(end.x, end.y, end.z, true))
        {
            traceRejection("floor");
            continue;
        }

        bool collisionFree = true;
        for (size_t j = 1; j < candidate.size(); ++j)
        {
            G3D::Vector3 const& from = candidate[j - 1];
            G3D::Vector3 checked = candidate[j];
            if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, from.x, from.y, from.z, checked.x, checked.y,
                                                                checked.z) ||
                !IsFiniteTribunalPoint(checked) || (checked - candidate[j]).length() > COLLISION_TOLERANCE)
            {
                collisionFree = false;
                break;
            }
        }
        if (traceCandidates)
            LOG_TRACE("playerbots.tribunaltaunt",
                      "tribunal-gaze-route app_ms={} bot={} guid={} candidate={} collision_free={} "
                      "request={:.3f},{:.3f},{:.3f} end={:.3f},{:.3f},{:.3f} path_length={:.3f} gaze_distance={:.3f}",
                      getMSTime(), bot->GetName(), bot->GetGUID().ToString(), i, collisionFree, x, y, z, end.x, end.y,
                      end.z, candidateLength, gaze->GetExactDist2d(end.x, end.y));
        if (!collisionFree)
        {
            traceRejection("collision");
            continue;
        }
        if (IsDuplicateMove(end.x, end.y, end.z))
        {
            traceRejection("duplicate");
            continue;
        }
        uint32 const tier = preferHealerSafety ? TribunalHealerGazeTier(botAI, candidate, smashSources, start.z) : 0;
        if (tier < selectedTier)
        {
            points = candidate;
            length = candidateLength;
            selectedTier = tier;
            selectedDirection = i;
        }
        if (tier == 0)
            break;
    }
    if (points.empty())
        return finish("no_safe_path", false);

    LOG_TRACE("playerbots.tribunaltaunt",
              "tribunal-gaze-choice app_ms={} bot={} healer_preference={} tier={} candidate={} "
              "path_length={:.3f} residual_smash_risk={} residual_heal_risk={}",
              getMSTime(), bot->GetGUID().ToString(), preferHealerSafety, selectedTier, selectedDirection, length,
              preferHealerSafety && selectedTier == 2, preferHealerSafety && selectedTier > 0);

    G3D::Vector3 const end = points.back();
    // Preserve the validated path; two-point MoveSplinePath would calculate another path.
    if (points.size() == 2)
        points.insert(points.begin() + 1, (points.front() + end) * 0.5f);
    if (bot->IsSitState())
        bot->SetStandState(UNIT_STAND_STATE_STAND);
    uint32 const previousSpline = bot->movespline->GetId();
    bot->GetMotionMaster()->Clear();
    bot->GetMotionMaster()->MoveSplinePath(&points);
    if (bot->movespline->GetId() == previousSpline || bot->movespline->Finalized())
        return finish("spline_not_started", false);
    G3D::Vector3 const actualEnd = bot->movespline->FinalDestination();
    Movement::PointsArray actualPoints = points;
    actualPoints.back() = actualEnd;
    bool const rejectedPreference =
        preferHealerSafety &&
        ((selectedTier <= 1 && !std::isfinite(TribunalSmashEscapePathLength(actualPoints, smashSources, start.z))) ||
         (selectedTier == 0 && TribunalHealingPointRejection(botAI, actualEnd, nullptr)));
    if (!IsFiniteTribunalPoint(actualEnd) || (actualEnd - end).length() > COLLISION_TOLERANCE || rejectedPreference ||
        std::any_of(gazes.begin(), gazes.end(), [&](Creature const* other)
                    { return other->GetExactDist2d(actualEnd.x, actualEnd.y) < TRIBUNAL_GAZE_CLEARANCE; }))
    {
        bot->GetMotionMaster()->Clear();
        bot->StopMoving();
        return finish("spline_endpoint_rejected", false);
    }
    float const delay =
        std::clamp(IN_MILLISECONDS * MoveDelay(length), 0.0f, static_cast<float>(sPlayerbotAIConfig.MaxWaitForMove));
    RecordLastMovement(bot->GetMapId(), end.x, end.y, end.z, delay, priority);
    return finish("started", true);
}
