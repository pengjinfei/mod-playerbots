/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "ReachTargetActions.h"
#include "AttackersValue.h"
#include "Event.h"
#include "Group.h"
#include "GroupReference.h"
#include "Log.h"
#include "Map.h"
#include "MoveSpline.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "PositionValue.h"
#include "PullStrategy.h"
#include "ServerFacade.h"
#include <ctime>

bool ReachTargetAction::Execute(Event /*event*/) { return ReachCombatTo(AI_VALUE(Unit*, GetTargetName()), distance); }

bool ReachTargetAction::isUseful()
{
    // do not move while staying
    if (botAI->HasStrategy("stay", botAI->GetState()))
    {
        return false;
    }

    // do not move while casting
    if (bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL) != nullptr)
    {
        return false;
    }
    Unit* target = GetTarget();
    // float dis = distance + CONTACT_DISTANCE;
    if (!target || bot->IsWithinCombatRange(target, distance))  // ServerFacade::instance().IsDistanceGreaterThan(
        return false;                                            // AI_VALUE2(float, "distance", GetTargetName()), distance)

    if (ChasesEnemy() && IsChaseLeashed(target))
        return false;

    return true;
}

// A non-tank that runs after a dps target leaves the group's fight: freshly spawned adds are valid attackers as soon
// as they threaten anyone in the group (AttackersValue looks up to sightDistance away) and "reach spell"/"reach melee"
// have no upper bound, so casters and melee end up alone at the spawn point and the healer follows them there.
// The fight's footprint is heal range around the main tank: an enemy farther than that is not part of the tank's
// fight yet, so nobody but the tank goes to fetch it. Tanks are exempt because picking adds up is their job.
// 追敌的锚点：非坦克看主坦；坦克看治疗（没有活着的治疗就看最近的活着的队友）。坦克豁免过一版（"接小怪是它的活"），
// run 489/5 证明不行：坦克 37 秒 reach melee 去 100 码外刷新点接守卫，自己站到坡道上 (550,327)，两只守卫走下来 30 秒把留在平台上的四人全杀了。
Unit* ReachTargetAction::ChaseAnchor() const
{
    if (!PlayerbotAI::IsTank(bot))
        return AI_VALUE(Unit*, "main tank");

    Group* group = bot->GetGroup();
    Unit* healer = nullptr;
    Unit* nearest = nullptr;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == bot || !member->IsAlive() || member->GetMapId() != bot->GetMapId())
            continue;
        if (PlayerbotAI::IsHeal(member) && (!healer || bot->GetExactDist(member) < bot->GetExactDist(healer)))
            healer = member;
        if (!nearest || bot->GetExactDist(member) < bot->GetExactDist(nearest))
            nearest = member;
    }
    return healer ? healer : nearest;
}

// A melee dps does not run ahead of the tank to an enemy beside a pack nobody pulled. A Hardened Steel Skycaller hit in
// melee leaps 15 yd back: 803 leaps in 168 Halls of Lightning runs, 231 woke another pack, the rogue first in a hundred
// of them, and on heroic wpass811 it had three on it and died in 20 ms, the tank 12 yd behind.
bool ReachTargetAction::WakesPackAhead(PlayerbotAI* botAI, Unit* target)
{
    Player* bot = botAI->GetBot();
    if (PlayerbotAI::IsTank(bot) || !PlayerbotAI::IsMelee(bot) || !bot->GetMap()->IsDungeon())
        return false;

    // From edge to edge: a tank in melee of a large boss is far from its middle.
    constexpr float WITH_TANK = 5.0f;
    AiObjectContext* context = botAI->GetAiObjectContext();
    Unit* tank = AI_VALUE(Unit*, "main tank");
    if (!tank || tank == bot || !tank->IsAlive() || tank->GetMapId() != bot->GetMapId() ||
        tank->GetDistance(target) <= WITH_TANK)
        return false;

    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "possible targets no los"))
    {
        Creature* mob = ObjectAccessor::GetCreature(*bot, guid);
        // Only an aggressive one wakes at a step near it: Novos' adds walk down his stairs defensive.
        if (mob && mob != target && mob->IsAlive() && !mob->IsInCombat() && mob->IsHostileTo(bot) &&
            mob->HasReactState(REACT_AGGRESSIVE) &&
            (mob->CanFly() || mob->GetDistanceZ(target) <= CREATURE_Z_ATTACK_RANGE + mob->m_CombatDistance) &&
            mob->GetExactDist(target) <= mob->GetAggroRange(bot) + mob->m_CombatDistance + CONTACT_DISTANCE)
            return true;
    }
    return false;
}

bool ReachTargetAction::IsChaseLeashed(Unit* target) const
{
    if (!target || !bot->GetGroup() || !bot->IsInCombat())
        return false;

    // Nobody holds the target yet: fetching it is the pull, and the healer waits for the tank at the pull point
    // (Anub'Rekhan, prep 38.6 yd: the tank stopped at 27 yd, the boss sat in combat without a threat list). The
    // runaway cases this guard exists for (AN guards 100 yd out) were already attacking the group.
    if (PlayerbotAI::IsTank(bot) && !target->GetVictim())
        return false;

    // An enemy that cannot move never comes to the tank's fight: the tank goes to it, and the others follow the tank.
    // A Chaotic Rift 43 yd from the healer kept the whole group in combat, nobody allowed to reach it, until the stall
    // watchdog stopped the run (the Nexus, my-mac run 100107).
    if (PlayerbotAI::IsTank(bot) && target->HasUnitFlag(UNIT_FLAG_DISABLE_MOVE))
        return false;

    Unit* anchor = ChaseAnchor();
    if (!anchor || anchor == bot || !anchor->IsAlive() || anchor->GetMapId() != bot->GetMapId())
        return false;

    float const leash = botAI->GetRange("heal");
    float const anchorDist = anchor->GetExactDist(target);
    if (WakesPackAhead(botAI, target))
    {
        LOG_DEBUG("playerbots", "reach-leash bot={} action={} target={} refused: pack not pulled, tank {:.1f} yd "
                  "from it, bot {:.1f}", bot->GetName(), name, target->GetName(), anchorDist, bot->GetExactDist(target));
        return true;
    }
    if (anchorDist <= leash)
        return false;

    // Tribunal's active adds may spawn just beyond the healer's nominal range
    // while the tank is already close enough to collect them. Keep the generic
    // anti-runaway guard for distant adds; only admit this tight map/entry/range
    // exception so the tank can finish the short pickup.
    bool const tribunalAdd = target->GetEntry() == 27983 || target->GetEntry() == 27984 || target->GetEntry() == 27985;
    if (PlayerbotAI::IsTank(bot) && bot->GetMapId() == 599 && tribunalAdd &&
        bot->GetExactDist(target) <= 20.0f && anchorDist <= leash + 6.5f)
        return false;

    LOG_DEBUG("playerbots", "reach-leash bot={} action={} target={} refused: anchor={} anchorDist={:.1f} leash={:.1f} "
              "toTarget={:.1f}",
              bot->GetName(), name, target->GetName(), anchor->GetName(), anchorDist, leash, bot->GetExactDist(target));
    return true;
}

std::string const ReachTargetAction::GetTargetName() { return "current target"; }

bool CastReachTargetSpellAction::isUseful()
{
    // do not move while staying
    if (botAI->HasStrategy("stay", botAI->GetState()))
    {
        return false;
    }

    return ServerFacade::instance().IsDistanceGreaterThan(AI_VALUE2(float, "distance", "current target"),
                                                (distance + sPlayerbotAIConfig.ContactDistance));
}

ReachSpellAction::ReachSpellAction(PlayerbotAI* botAI)
    : ReachTargetAction(botAI, "reach spell", botAI->GetRange("spell"))
{
}

ReachPartyMemberToHealAction::ReachPartyMemberToHealAction(PlayerbotAI* botAI)
    : ReachTargetAction(botAI, "reach party member to heal", botAI->GetRange("heal"))
{
}

std::string const ReachPartyMemberToHealAction::GetTargetName() { return "party member to heal no los"; }

// The combat engine has no follow, and "party member to heal" names nobody beyond twice the heal range or above 70%
// beyond once: a boss put the whole zone in combat, the priest switched engines at the gathering point and stood there
// for 50 s at full mana while the tank fought 80-125 yd on and died (the Nexus, heroic-unified-2026-12-16 g1 realm 7;
// 23 such stretches in 200 runs). A healer goes where the fight is, whatever the health bars say: to the tank, else to
// the nearest teammate under attack, and stops once one of them is in reach. Five-man dungeon groups only for now.
Unit* ReachPartyMemberToHealAction::FightOutOfReach(PlayerbotAI* botAI)
{
    Player* bot = botAI->GetBot();
    Group* group = bot->GetGroup();
    if (!group || group->isRaidGroup() || !bot->GetMap()->IsDungeon() || !bot->IsInCombat() ||
        !PlayerbotAI::IsHeal(bot) || bot->GetVehicle() ||
        bot->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING))
        return nullptr;

    float const range = botAI->GetRange("heal");
    Unit* goal = nullptr;
    float nearest = 0.0f;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        // Under attack, not merely flagged: a boss puts the whole zone in combat, the teammate at the healer's side
        // too.
        if (!member || member == bot || !member->IsAlive() || !member->IsInMap(bot) || !member->IsInCombat() ||
            !AttackersValue::IsUnderAttack(member))
            continue;

        float const distance = bot->GetDistance2d(member);
        if (distance <= range && bot->IsWithinLOSInMap(member))
            return nullptr;

        bool const tank = PlayerbotAI::IsTank(member);
        if (!goal || (tank && !PlayerbotAI::IsTank(goal->ToPlayer())) ||
            (tank == PlayerbotAI::IsTank(goal->ToPlayer()) && distance < nearest))
        {
            goal = member;
            nearest = distance;
        }
    }
    return goal;
}

Unit* ReachPartyMemberToHealAction::GetTarget()
{
    Unit* target = AI_VALUE(Unit*, GetTargetName());
    return target ? target : FightOutOfReach(botAI);
}

bool ReachPartyMemberToHealAction::isUseful()
{
    if (botAI->HasStrategy("stay", botAI->GetState()))
        return false;

    if (bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL) != nullptr)
        return false;

    Unit* target = GetTarget();
    if (!target)
        return false;

    // 距离够但看不见 —— 基类在这里返回 false，于是治疗原地站着（实测德雷德一段 20 秒：
    // 满血、不动、法杖平A、法力在回，18 码外的坦克被磨死）。这种情况要移动。
    if (!bot->IsWithinLOSInMap(target))
        return true;

    return !bot->IsWithinCombatRange(target, distance);
}

// A healthy puller already running back to the healer will pass anyone chasing the old casting spot.
static bool ReturningToHealer(PlayerbotAI* botAI, Unit* target)
{
    Player* bot = botAI->GetBot();
    Player* tank = target->ToPlayer();
    Group* group = bot->GetGroup();
    if (!tank || !group || group->isRaidGroup() || !group->IsLeader(tank->GetGUID()) || !bot->IsInCombat() ||
        !bot->GetMap()->IsNonRaidDungeon() || !tank->IsAlive() || !bot->IsInMap(tank) || !PlayerbotAI::IsHeal(bot) ||
        !PlayerbotAI::IsTank(tank) || tank->GetHealthPct() < sPlayerbotAIConfig.AlmostFullHealth || !tank->isMoving() ||
        tank->GetTransport() || tank->GetVehicle() || tank->HasUnitState(UNIT_STATE_LOST_CONTROL | UNIT_STATE_ROOT) ||
        !tank->movespline || tank->movespline->Finalized())
        return false;

    PlayerbotAI* leaderAI = GET_PLAYERBOT_AI(tank);
    PullStrategy const* pull = PullStrategy::Get(leaderAI);
    if (!pull || !pull->HasPullStarted() || time(nullptr) - pull->GetPullStartTime() >= PullStrategy::GetMaxPullTime())
        return false;

    Unit* mob = pull->GetTarget();
    if (!mob || !mob->IsInCombat() || tank->IsFalling() || bot->GetVehicle() || bot->GetTransport())
        return false;

    PositionMap const& positions = botAI->GetAiObjectContext()->GetValue<PositionMap&>("position")->Get();
    auto const it = positions.find("stay");
    if (it == positions.end())
        return false;
    PositionInfo stay = it->second;
    if (!stay.isSet() || stay.mapId != bot->GetMapId())
        return false;

    G3D::Vector3 const end = tank->movespline->FinalDestination();
    Position const camp(stay.x, stay.y, stay.z);
    return bot->GetExactDist(camp) <= ATTACK_DISTANCE && camp.GetExactDist(end.x, end.y, end.z) <= ATTACK_DISTANCE &&
           tank->GetExactDist(camp) > ATTACK_DISTANCE &&
           bot->GetExactDist(end.x, end.y, end.z) < bot->GetExactDist(tank);
}

bool ReachPartyMemberToHealAction::Execute(Event /*event*/)
{
    Unit* target = GetTarget();
    if (!target)
        return false;

    if (ReturningToHealer(botAI, target))
    {
        LOG_DEBUG("playerbots", "heal reach bot={} waiting for returning tank hp={:.1f}", bot->GetName(),
                  target->GetHealthPct());
        return false;
    }

    if (bot->IsWithinLOSInMap(target))
        return ReachCombatTo(target, distance);

    if (WalkIntoSight(target))
        return true;

    // 看不见就往目标走：寻路会绕过遮挡，视线一恢复触发器就不再亮、动作自己停下。
    // ⚠ 这里**不能**用 distance（= 治疗距离，40 码）：`ReachCombatTo` 一进门就判
    // 「已经在这个距离内」→ 直接返回 false。第一版写成 max(8, distance*0.5) = 20 码，
    // 而治疗本来就站在 17–19 码，实测 6 次推入 6 次 FAILED，一步没走。
    // 先靠到 8 码；若已经在 10 码（加双方体型）内还是看不见（贴着柱子），直接走向目标本人。
    // Measured as ReachCombatTo measures, combat reaches included: with the bare 2d distance a healer 10-11 yd from the
    // tank asked for 8 yd, ReachCombatTo took that as reached (8 + 3 yd of reach), and it stood out of sight 15 s while
    // the tank died (Pit of Saron pack 1586, pos_fw realm 8).
    float const reach = bot->GetCombatReach() + target->GetCombatReach();
    if (bot->GetExactDist(target) > 10.0f + reach)
    {
        if (ReachCombatTo(target, 8.0f))
            return true;
    }
    // Close and still out of sight: walk onto the target itself. ReachCombatTo stops 2 yd + both reaches short, which from
    // 5.6 yd was a 0.6 yd step still behind what was in the way; the priest stood 5-9 yd from the tank 20 s, the tank at
    // 6%, and it died (Pit of Saron first ambush by the Forge, pos_hold1441 realm 5). Sight back, the trigger goes out.
    else if (MoveTo(target->GetMapId(), target->GetPositionX(), target->GetPositionY(), target->GetPositionZ(), false,
                    false, false, false, MovementPriority::MOVEMENT_COMBAT))
        return true;
    return StepIntoSight(target);
}

// Along the way to the target, only as far as it comes into sight and reach. The trigger going out does not stop a walk
// already ordered: 121 walks in 390 runs ended on the tank, and one took the priest, in sight of it from 6 yd off, into
// two Arcane Explosions (Oculus, hdrop60 realm 4). No such spot on the way, or still standing where the last such walk
// was ordered (blocked): the caller goes on as before, and gets to StepIntoSight.
bool ReachPartyMemberToHealAction::WalkIntoSight(Unit* target)
{
    if (!IsMovingAllowed() || IsWaitingForLastMove(MovementPriority::MOVEMENT_COMBAT) ||
        bot->GetExactDist(_walkedIntoSightFrom) < 0.5f)
        return false;

    PathGenerator path(bot);
    if (!path.CalculatePath(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ(), false) ||
        path.GetPathType() != PATHFIND_NORMAL)
        return false;

    G3D::Vector3 const goal(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ());
    auto const& points = path.GetPath();
    // A yard at a time, from the first yard on (where it stands is out of sight), to the third in a row that sees the
    // target: at the very edge a yard moved by the tank breaks the cast.
    uint32 seen = 0;
    float skip = 1.0f;
    for (size_t i = 1; i < points.size(); ++i)
    {
        G3D::Vector3 const leg = points[i] - points[i - 1];
        float const length = leg.length();
        for (; skip <= length; skip += 1.0f)
        {
            G3D::Vector3 const at = points[i - 1] + leg * (skip / length);
            bool const sees = (at - goal).length() <= distance &&
                   bot->GetMap()->isInLineOfSight(at.x, at.y, at.z + bot->GetCollisionHeight(), goal.x, goal.y,
                                                  goal.z + target->GetCollisionHeight(), bot->GetPhaseMask(),
                                                  LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing);
            seen = sees ? seen + 1 : 0;
            if (seen < 3)
                continue;
            if (!MoveTo(target->GetMapId(), at.x, at.y, at.z, false, false, false, false,
                        MovementPriority::MOVEMENT_COMBAT))
                return false;
            _walkedIntoSightFrom = bot->GetPosition();
            return true;
        }
        skip -= length;
    }
    return false;
}

// The walk got nowhere: what is in the way is a game object, which the navmesh does not know; the walk toward the
// target is cut short against it and the same end point is then refused as a duplicate, tick after tick. Step round it
// to floor that sees the target, as a player would. The Ancient Nerubian Device stood between the priest and the tank
// 14-18 yd off; the priest stood behind it 20 s healing nobody and the tank died (Ahn'kahet, ak-run-2026-12-13 b2 realm
// 2 trace, b3 realm 6; 8 of the 9 tank deaths on those platforms, in 18 runs out of 89).
// Not while a walk is under way or movement is barred (no search then), and only within healing range: farther off,
// the walk there is the job, not a detour round a corner.
bool ReachPartyMemberToHealAction::StepIntoSight(Unit* target)
{
    if (!IsMovingAllowed() || IsWaitingForLastMove(MovementPriority::MOVEMENT_COMBAT) ||
        bot->GetExactDist(target) > distance)
        return false;
    Map* map = bot->GetMap();
    float const tz = target->GetPositionZ();
    float bestDistance = 0.0f, bestX = 0.0f, bestY = 0.0f, bestZ = 0.0f;
    bool found = false;
    for (float const radius : {6.0f, 10.0f, 14.0f})
        for (uint32 i = 0; i < 16; ++i)
        {
            float const angle = target->GetAngle(bot) + float(i) * float(M_PI) / 8.0f;
            float const x = target->GetPositionX() + radius * std::cos(angle);
            float const y = target->GetPositionY() + radius * std::sin(angle);
            float const floor = map->GetHeight(bot->GetPhaseMask(), x, y, tz + 3.0f, true, 6.0f);
            // The target's floor only: not off the edge of a platform or a ledge onto the floor below.
            if (floor <= INVALID_HEIGHT || std::fabs(floor - tz) > 3.0f)
                continue;
            float const away = bot->GetExactDist(x, y, floor);
            // Not where it stands: that is out of sight already (the trigger's own check, M2 models included).
            if (away < 1.0f || (found && away >= bestDistance))
                continue;
            if (!map->isInLineOfSight(x, y, floor + 2.0f, target->GetPositionX(), target->GetPositionY(), tz + 2.0f,
                                      bot->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
                continue;
            found = true;
            bestDistance = away;
            bestX = x;
            bestY = y;
            bestZ = floor;
        }
    if (!found)
        return false;
    return MoveTo(target->GetMapId(), bestX, bestY, bestZ, false, false, false, false,
                  MovementPriority::MOVEMENT_COMBAT);
}

ReachPartyMemberToResurrectAction::ReachPartyMemberToResurrectAction(PlayerbotAI* botAI)
    : ReachTargetAction(botAI, "reach party member to resurrect", botAI->GetRange("spell"))
{
}

std::string const ReachPartyMemberToResurrectAction::GetTargetName() { return "party member to resurrect"; }

bool ReachPartyMemberToResurrectAction::isUseful()
{
    Unit* target = AI_VALUE(Unit*, GetTargetName());
    if (target && !bot->IsWithinLOSInMap(target, VMAP::ModelIgnoreFlags::M2))
        return true;
    return ReachTargetAction::isUseful();
}

bool ReachPartyMemberToResurrectAction::Execute(Event event)
{
    Unit* target = AI_VALUE(Unit*, GetTargetName());
    if (!target || bot->IsWithinLOSInMap(target, VMAP::ModelIgnoreFlags::M2))
        return ReachTargetAction::Execute(event);
    // Far off: walk to the body.
    if (bot->GetExactDist2d(target) > RESURRECT_SIGHT_NEAR)
        return MoveTo(target->GetMapId(), target->GetPositionX(), target->GetPositionY(), target->GetPositionZ(),
                      false, false, false, true, MovementPriority::MOVEMENT_NORMAL);
    // Beside it and still out of sight: a body on a rim is not seen from the floor just under it (Taldaram's
    // platform, the healer 1.7 yd off, runs 2033, 2034). Step round it to floor that sees it, as a player would.
    for (float const radius : {3.0f, 6.0f})
        for (uint32 i = 0; i < 8; ++i)
        {
            float const angle = target->GetAngle(bot) + float(i) * float(M_PI) / 4.0f;
            float const x = target->GetPositionX() + radius * std::cos(angle);
            float const y = target->GetPositionY() + radius * std::sin(angle);
            float const floor =
                bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, target->GetPositionZ() + 3.0f, true, 6.0f);
            if (floor <= INVALID_HEIGHT)
                continue;
            if (!bot->GetMap()->isInLineOfSight(x, y, floor + 2.0f, target->GetPositionX(), target->GetPositionY(),
                                                target->GetPositionZ() + 1.0f, bot->GetPhaseMask(),
                                                LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::M2))
                continue;
            return MoveTo(target->GetMapId(), x, y, floor, false, false, false, true,
                          MovementPriority::MOVEMENT_NORMAL);
        }
    return false;
}
