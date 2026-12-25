/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "DungeonRunActions.h"

#include <algorithm>
#include <cmath>

#include "AttackersValue.h"
#include "ConditionMgr.h"
#include "DetourNavMeshQuery.h"
#include "DungeonRouteMgr.h"
#include "EncounterHelpers.h"
#include "InstanceScript.h"
#include "LastMovementValue.h"
#include "ObjectMgr.h"
#include "PathGenerator.h"
#include "Playerbots.h"
#include "PositionValue.h"
#include "PullStrategy.h"
#include "RtiTargetValue.h"
#include "ScriptMgr.h"
#include "SpellDefines.h"
#include "SpellMgr.h"

// Mana the group waits for. Not that of a tank bot with nothing left to drink: standing does not bring it back, the
// blows of the next fight do. A paladin out of water stayed at 20-46% and the leader - itself - waited on its own
// mana until the run was aborted (Nexus, heroic-unified-2026-12-16 hw3 realm 5). One that can drink is still waited
// for: it only sits down on a tick the leader does not walk.
static bool WaitsForMana(Player* member, float pct)
{
    if (member->getPowerType() != POWER_MANA || !member->GetMaxPower(POWER_MANA) ||
        member->GetPowerPct(POWER_MANA) >= pct)
        return false;

    PlayerbotAI* memberAI = GET_PLAYERBOT_AI(member);
    return !memberAI || !PlayerbotAI::IsTank(member) || memberAI->HasCheat(BotCheatMask::food) ||
           memberAI->GetAiObjectContext()->GetValue<uint32>("item count", "drink")->Get() > 0;
}

// The stop short of a pack on the way the leader walks to it: back from the pack along the path to `target`, the
// first path point `shortOf` away from every one of `members`. Only for a whole path; false leaves `stop` alone.
// The stop used to be a point on the straight line from the pack to the leader at the pack's height. Under Utgarde
// Pinnacle's pack 650, which stands on a platform the leader reaches by a ramp winding up below it, that point hung
// in the air off the platform's edge: the move to it was resolved to the floor 30 yd below, the leader walked down
// the ramp, stood under the stop, took the pack itself as the goal and walked up again - 1 to 21 times a run, and
// the pack was given up in 7 of 44 runs (heroic-unified-2026-12-16 fix9).
static bool StopShortOnPath(Player* bot, Unit* target, std::vector<Position> const& members, float shortOf,
                            float drop, Position& stop)
{
    PathGenerator path(bot);
    if (!path.CalculatePath(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ(), false) ||
        path.GetPathType() != PATHFIND_NORMAL || path.GetPath().size() < 2)
        return false;
    Movement::PointsArray const& points = path.GetPath();
    auto const clear = [&](G3D::Vector3 const& point)
    {
        for (Position const& member : members)
            if (member.GetExactDist(point.x, point.y, point.z) < shortOf)
                return false;
        return true;
    };
    // Whole path points only (4 yd apart, each on the ground): a point between two can lie half a yard off the
    // ground at a ramp's end, and the move there is then resolved to another floor.
    for (std::size_t i = points.size() - 1; i > 0; --i)
    {
        if (!clear(points[i]))
            continue;
        // Not a way through a pit the navmesh has and the floor has not: a stop on a ramp lies between the two
        // heights.
        if (points[i].z < std::min(bot->GetPositionZ(), target->GetPositionZ()) - drop)
            return false;
        stop.Relocate(points[i].x, points[i].y, points[i].z);
        return true;
    }
    // Inside that range of a member already: where the leader stands, and the caller walks on at the pack.
    stop.Relocate(points.front().x, points.front().y, points.front().z);
    return true;
}

// The route's awaited creature (await=) alive within the item's radius, nearest the bot: a Violet Hold portal open.
static Creature* AwaitedCreature(Player* bot, DungeonRouteItem const& item, float sight)
{
    if (item.awaitEntries.empty())
        return nullptr;
    std::list<Creature*> awaited;
    bot->GetCreatureListWithEntryInGrid(awaited, item.awaitEntries, sight + item.radius);
    Creature* nearest = nullptr;
    for (Creature* creature : awaited)
        if (creature->IsAlive() && creature->GetExactDist(item.x, item.y, item.z) <= item.radius &&
            (!nearest || bot->GetExactDist(creature) < bot->GetExactDist(nearest)))
            nearest = creature;
    return nearest;
}

bool DungeonRunAdvanceAction::isUseful()
{
    if ((!bot->IsAlive() || bot->IsInCombat()) && (_backtracking || _backtrackWaitSinceMs))
        ReleaseGroup();
    if (!bot->IsAlive())
        _spotItem = UINT32_MAX;  // run back after a death (body beside the spot too): its wait starts anew
    // Let the existing recovery approach combat holders excluded by the target selector's LOS check.
    // Not while charmed: the packs read as friends, so every summoned pack left was taken as cleared - the Argent
    // Priestess mind-controlled the leader mid-fight and the east soldiers were never pulled (toc-1208c realm 4).
    return bot->IsAlive() && !bot->IsCharmed() &&
           (!bot->IsInCombat() || AI_VALUE_REF(GuidVector, "attackers").empty()) &&
           DungeonRouteMgr::instance().Get(bot->GetMapId());
}

// A boss the route gives no hold for is fought where it stands, as a party does. Pulled like trash it is brought to the
// pull position, where the others wait on one point: once the leader's stop lay outside his aggro radius Ingvar was
// pulled every time, his Cleave hit the party in 14 of 15 pulls and his Smash killed the healer (Utgarde Keep, q13
// realm 3, wipe); walked up to, 0 of 30. Trash listed with the boss is still pulled.
static bool BossFoughtWhereItStands(DungeonRouteItem const& item, Unit const* target)
{
    if (!item.boss || item.hold || item.fight || item.stay)
        return false;

    auto const isBoss = [&item](uint32 entry)
    { return std::find(item.bossEntries.begin(), item.bossEntries.end(), entry) != item.bossEntries.end(); };
    if (isBoss(target->GetEntry()))
        return true;

    // BossSummon starts the encounter itself. Pulling its trigger back takes the boss out of the arena.
    if (TempSummon const* summon = target->ToTempSummon())
    {
        ObjectGuid const owner = summon->GetSummonerGUID();
        return owner.IsCreature() && isBoss(owner.GetEntry());
    }
    return false;
}

bool DungeonRunAdvanceAction::Execute(Event /*event*/)
{
    DungeonRoute const* route = DungeonRouteMgr::instance().Get(bot->GetMapId());
    if (!route)
        return false;

    // The no-progress window counts only the time this action ran. A fighting leader does not run it at all, so the
    // refresh below never saw Forgemaster Garfrost's fight and the window ran out on the first tick after it (Pit of
    // Saron, 2 of 4 runs with the refresh alone).
    uint32 const runMs = getMSTime();
    if (_stuckSinceMs && _lastRunMs && getMSTimeDiff(_lastRunMs, runMs) > STUCK_RUN_GAP_MS)
    {
        // Never past now: a start later than the clock reads as a 49-day wrap and the window is over at once.
        _stuckSinceMs = std::min(_stuckSinceMs + getMSTimeDiff(_lastRunMs, runMs), runMs);
        LOG_DEBUG("playerbots", "dungeon-run bot={} no-progress window held over a {}ms gap", bot->GetName(),
                  getMSTimeDiff(_lastRunMs, runMs));
    }
    _lastRunMs = runMs;

    // Kept for a pull that is over (the pull multiplier keeps this action off while one is on) and did not end in a
    // fight: the group comes again before anything below waits on it. Left held, a member that could not come to the
    // pull position kept the leader at "yd from the hold point", which nothing times out.
    if (_heldForPull)
        ReleaseGroup();

    // Back from far off (the run back after a wipe, a teleport) a pull spot's wait starts anew; fights at the spot
    // count as waiting there. Restarted after every fight, the Nexus leader's wait at the Crystalline Protector's
    // spot never ran out: the garden's Crystalline Frayers cannot die before Ormorok (they turn into seed pods and
    // get up again) and kept coming about once a minute, and the run stood there until the harness stopped it
    // (nx_rift realms 1 and 4). Only ticks this action runs count (not while the leader has attackers).
    uint32 const tickMs = getMSTime();
    if (_spotItem < route->items.size() && getMSTimeDiff(_spotLastMs, tickMs) > SPOT_GAP_MS)
    {
        DungeonRouteItem const& spot = route->items[_spotItem];
        float const away = bot->GetExactDist2d(spot.fromX, spot.fromY);
        if (away > SPOT_RESTART_DISTANCE)
        {
            LOG_DEBUG("playerbots", "dungeon-run bot={} pull spot wait of item={} restarted: back from {:.0f} yd off",
                      bot->GetName(), _spotItem, away);
            _spotItem = UINT32_MAX;
        }
    }
    _spotLastMs = tickMs;

    // Joined part way along the route (players who brought the group there, a test started at a later stretch): go
    // on from the nearest node on the leader's floor; what lies behind it is not walked back to.
    if (!_started)
    {
        _started = true;
        _startAlong = StartAlong(*route);
        if (_startAlong > 0.0f)
        {
            SET_AI_VALUE(float, "dungeon run progress", _startAlong);
            LOG_DEBUG("playerbots", "dungeon-run bot={} joins the route at {:.0f} yd", bot->GetName(), _startAlong);
        }
    }

    UpdateProgress(*route);
    // The pack the crowd-control gate pinned is done: stop signalling a pending pull to the trash-cc strategy.
    ObjectGuid const pinned = AI_VALUE(ObjectGuid, "pull target");
    if (pinned)
    {
        Unit* unit = botAI->GetUnit(pinned);
        if (!unit || !unit->IsAlive())
            context->GetValue<ObjectGuid>("pull target")->Set(ObjectGuid::Empty);
    }
    // Down a hole ahead of the group: bring the rest down before anything else (they are out of range above).
    if (_dropItem < route->items.size())
    {
        DungeonRouteItem const& drop = route->items[_dropItem];
        // Still above: the step over was cut short (run 1865: the leader stayed on the ledge while it pushed the
        // others). Step over again.
        if (bot->GetPositionZ() > drop.z - DROP_DEPTH)
        {
            PushOverDrop(drop);
            StepOverDrop(drop);
            return true;
        }
        if (PushOverDrop(drop))
            return false;
        _dropItem = UINT32_MAX;
    }
    // On the way to a landing point: the group is strung out in the air, so nothing else until all are down.
    if (_flyItem < route->items.size())
    {
        if (!FlyOver(route->items[_flyItem], _flyItem))
            return true;
        _fliesDone.insert(_flyItem);
        _flyItem = UINT32_MAX;
    }
    // Over a walkway ahead of the group: bring everyone over before anything else (on the far side the navmesh has no
    // way back to them).
    if (_crossItem < route->items.size())
    {
        if (!CrossOver(route->items[_crossItem], _crossItem))
            return true;
        _crossesDone.insert(_crossItem);
        _crossItem = UINT32_MAX;
        _crossTry = UINT32_MAX;
        _crossGatheredItem = UINT32_MAX;
    }
    // Waiting yields the tick: eating, drinking, resurrecting and rebuffing are other actions.
    std::string waitReason;
    Player* dead = nullptr;
    Player* fighting = nullptr;
    // Waves wait only so long: the Violet Hold's invaders walk to the seal, not to the group, and with the group
    // waiting on a dead mage they broke it and the event started over (run 2319). Not at all left the healer no
    // time between portals to resurrect anyone, and the group was worn down (runs 2322-2325). Waves that stand where
    // they spawn wait longer (wavewait=): leaving a drinking member 150 yd back, the tank fought Salramm with half the
    // group's damage for 3.5 minutes and the fight drifted into the Infinite Corruptor (Culling, run 2551).
    Unit* waveTarget = nullptr;
    GameObject* waveObject = nullptr;
    uint32 waveIndex = 0;
    DungeonRouteItem const* wave = nullptr;
    bool ready = GroupReady(waitReason, dead, fighting);
    // The no-progress window is for a group that stands ready and does not fight. It ran through Forgemaster
    // Garfrost's fight, itself about 90 s, and the boss item was given up while he was being killed (Pit of Saron,
    // heroic-unified-2026-12-16 f5 realms 2 and 3).
    if (fighting && _stuckSinceMs)
        _stuckSinceMs = getMSTime();
    if (!ready)
        wave = NextItem(*route, waveTarget, waveObject, waveIndex);
    // An escort walking between its offers does not wait for the group, so neither does the leader: only the dead
    // and the fighting hold it. Arthas walks Fire Street from one offer to the next past five packs; the leader
    // stopped for the drinkers after one of them and Arthas walked into the next alone and died (cos-1207f realm 7).
    // Before the offer the group still rests: the "!" waits for it.
    // GroupReady stops at the first reason: a drinker found first would hide a member under attack behind it.
    auto const anyDeadOrFighting = [this]()
    {
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->GetSource())
                if (member->IsInWorld() && member->GetMapId() == bot->GetMapId() &&
                    (!member->IsAlive() || (member->IsInCombat() && AttackersValue::IsUnderAttack(member))))
                    return true;
        return false;
    };
    if (!ready && !dead && !fighting && wave && wave->gossipEntry && wave->until && !anyDeadOrFighting())
        if (Creature* npc = GossipNpc(*wave))
            if (!npc->HasNpcFlag(UNIT_NPC_FLAG_GOSSIP))
            {
                if (TraceDue())
                    LOG_DEBUG("playerbots", "dungeon-run bot={} with {} on its escort, not waiting: {}",
                              bot->GetName(), npc->GetName(), waitReason);
                ready = true;
                waitReason.clear();
            }
    // Nor does a wave that has shown where it comes from (await=) wait for the resting: a Violet Hold portal lets its
    // elites out 10 s after it opens whether the leader stands on it or not. Stopped for a drinker 27 yd short of it,
    // the leader left them to whoever sat nearest: 7 squads of 31 went for someone else, the mage to 9% (heroic-unified
    // wj0 realm 3, wj1 realm 3). The fighting still hold it, and the dead where they can be resurrected (GroupReady).
    if (!ready && !dead && !fighting && wave && wave->repeat && !waveTarget &&
        AwaitedCreature(bot, *wave, SUMMON_SIGHT))
    {
        InstanceScript* instance = bot->GetInstanceScript();
        bool const encounterInProgress = instance && instance->IsEncounterInProgress();
        bool held = false;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref && !held; ref = ref->next())
            if (Player* member = ref->GetSource())
                held = member->IsInWorld() && member->GetMapId() == bot->GetMapId() &&
                       (member->IsAlive() ? member->IsInCombat() && AttackersValue::IsUnderAttack(member)
                                          : !encounterInProgress);
        if (!held)
        {
            ready = true;
            waitReason.clear();
        }
    }
    // Meet the moving member's floor (Ahn'kahet item 52, realm 3 run 2472); also twilight hold, run 2462.
    static constexpr float BACKTRACK_DISTANCE_PROGRESS = 10.0f;
    auto const resetBacktrack = [this]()
    {
        _backtracking = false;
        _backtrackWaitSinceMs = 0;
        _backtrackItem = UINT32_MAX;
    };
    // Waiting stops the walk already under way, whatever is waited for, not only a wave (below): a path issued while
    // the group was ready runs on for up to a node's length. The leader walked 110 yd off a platform to the next
    // packs while the priest stayed behind looting and drinking, and died there alone (Ahn'kahet, ak-run-2026-12-13
    // b2 realms 5 and 8). Only this action's own walk: looting or going to drink while waiting is left alone, or the
    // two would undo each other every tick.
    auto const stopWalk = [this]()
    {
        EncounterHelpers::StopWalkIssuedBy(bot, *context->GetValue<LastMovement&>("last movement"), getName());
    };
    bool const distanceWaiting = !ready && waitReason.ends_with(" yd away");
    if (distanceWaiting && bot->GetGroup())
        FetchStillStragglers();
    if (_backtracking || distanceWaiting)
    {
        Group* group = bot->GetGroup();
        bool canRegroup = group && bot->IsAlive() && !bot->IsInCombat();
        bool resourcesReady = true, gathered = true;
        Player* straggler = nullptr;
        float farthest = 0.0f;
        if (group)
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->GetSource();
                if (!member || !member->IsInWorld() || member->GetMapId() != bot->GetMapId() || !member->IsAlive())
                {
                    canRegroup = false;
                    continue;
                }
                canRegroup = canRegroup && !member->IsInCombat();
                if ((member->IsSitState() && (member->GetInterruptMask() & AURA_INTERRUPT_FLAG_NOT_SEATED) &&
                     (member->HasAuraType(SPELL_AURA_MOD_POWER_REGEN) || member->HasAuraType(SPELL_AURA_MOD_REGEN))) ||
                    member->GetHealthPct() < READY_HEALTH_PCT || WaitsForMana(member, READY_MANA_PCT))
                    resourcesReady = false;
                float const distance = bot->GetDistance(member);
                bool const offFloor = std::fabs(member->GetPositionZ() - bot->GetPositionZ()) > NODE_AHEAD_FLOOR;
                bool const away = distance > GROUP_RANGE;
                gathered = gathered && !away && !offFloor;
                if ((_backtracking ? away || offFloor : away && offFloor) && (!straggler || distance > farthest))
                {
                    straggler = member;
                    farthest = distance;
                }
            }
        if (!canRegroup)
            resetBacktrack();
        else if (_backtracking && gathered)
        {
            bot->StopMoving();
            LOG_DEBUG("playerbots", "dungeon-run bot={} backtrack gathered item={}", bot->GetName(), _backtrackItem);
            ReleaseGroup();
            _stuckSinceMs = 0;
            _stuckWindows = 0;
            return false;  // GroupReady is checked again next tick, before the hold and its watchdog.
        }
        else if (!_backtracking && (!resourcesReady || !straggler || !wave))
            resetBacktrack();
        else
        {
            if (!resourcesReady)
            {
                stopWalk();
                return false;
            }
            uint32 const now = getMSTime();
            if (!_backtracking)
            {
                if (!_backtrackWaitSinceMs || _backtrackItem != waveIndex ||
                    farthest < _backtrackClosest - BACKTRACK_DISTANCE_PROGRESS)
                {
                    _backtrackItem = waveIndex;
                    _backtrackWaitSinceMs = now;
                    _backtrackClosest = farthest;
                    if (!botAI->HasStrategy("dungeon run", BOT_STATE_COMBAT))
                        botAI->ChangeStrategy("+dungeon run", BOT_STATE_COMBAT);
                }
                if (getMSTimeDiff(_backtrackWaitSinceMs, now) >= STUCK_PROGRESS_MS)
                {
                    ReleaseGroup();
                    _backtracking = true;
                    _backtrackItem = waveIndex;
                    _backtrackMinAlong = std::max(0.0f, wave->along - BACKTRACK_RANGE);
                    _stuckSinceMs = 0;
                    _stuckWindows = 0;
                    LOG_DEBUG("playerbots", "dungeon-run bot={} backtrack enter item={} member={} min_along={:.0f}",
                              bot->GetName(), _backtrackItem, straggler->GetName(), _backtrackMinAlong);
                }
            }
            if (_backtracking)
            {
                if (!straggler || _backtrackItem >= route->items.size())
                    return false;
                auto const inAir = [this](DungeonRouteNode const& node)
                {
                    return bot->GetExactDist2d(node.x, node.y) < AIR_NODE_RANGE &&
                           std::fabs(node.z - bot->GetPositionZ()) > AIR_NODE_HEIGHT;
                };
                float const maxAlong = route->items[_backtrackItem].along;
                uint32 goal = UINT32_MAX, first = UINT32_MAX, last = UINT32_MAX;
                float nearest = 0.0f, anchorDistance = BACKTRACK_RANGE;
                bool const anchoring = _backtrackNode == UINT32_MAX;
                for (uint32 i = 0; i < route->nodes.size(); ++i)
                {
                    DungeonRouteNode const& node = route->nodes[i];
                    if (node.along < _backtrackMinAlong || node.along > maxAlong || inAir(node))
                        continue;
                    float const distance = straggler->GetExactDist(node.x, node.y, node.z);
                    bool const sameFloor = std::fabs(node.z - straggler->GetPositionZ()) <= NODE_AHEAD_FLOOR;
                    first = std::min(first, i);
                    last = i;
                    if (sameFloor && (goal == UINT32_MAX || distance < nearest))
                    {
                        goal = i;
                        nearest = distance;
                    }
                    float const fromLeader = anchoring ? bot->GetExactDist(node.x, node.y, node.z) : anchorDistance;
                    if (anchoring && std::fabs(node.z - bot->GetPositionZ()) <= NODE_AHEAD_FLOOR &&
                        fromLeader < anchorDistance)
                    {
                        anchorDistance = fromLeader;
                        _backtrackNode = i;
                    }
                }
                bool const limited = goal == UINT32_MAX;
                if (limited && first != UINT32_MAX)
                    goal =
                        straggler->GetExactDist(route->nodes[first].x, route->nodes[first].y, route->nodes[first].z) <
                                straggler->GetExactDist(route->nodes[last].x, route->nodes[last].y,
                                                        route->nodes[last].z)
                            ? first
                            : last;
                if (_backtrackNode < route->nodes.size() && goal < route->nodes.size())
                {
                    DungeonRouteNode const& current = route->nodes[_backtrackNode];
                    // Finish this adjacent step before selecting the next one, including when the member passes us.
                    if (bot->GetExactDist(current.x, current.y, current.z) <= STOP_REACHED && _backtrackNode != goal)
                    {
                        if (TraceDue())
                            LOG_DEBUG("playerbots", "dungeon-run bot={} backtrack reached node={:.0f} item={}",
                                      bot->GetName(), current.along, _backtrackItem);
                        int32 const direction = goal > _backtrackNode ? 1 : -1;
                        do
                            _backtrackNode = uint32(int32(_backtrackNode) + direction);
                        while (_backtrackNode != goal && inAir(route->nodes[_backtrackNode]));
                    }
                    DungeonRouteNode const& next = route->nodes[_backtrackNode];
                    if (!inAir(next) && bot->GetExactDist(next.x, next.y, next.z) > STOP_REACHED)
                        return MoveTo(bot->GetMapId(), next.x, next.y, next.z, false, false, false, false,
                                      MovementPriority::MOVEMENT_NORMAL);
                }
                bot->StopMoving();
                if (TraceDue())
                    LOG_DEBUG("playerbots", "dungeon-run bot={} backtrack {} item={} node={} goal={} - waiting",
                              bot->GetName(), limited ? "limit" : "at rendezvous", _backtrackItem, _backtrackNode,
                              goal);
                return false;
            }
        }
    }
    else
        resetBacktrack();
    bool const waveWaiting = !ready && wave && wave->repeat && waveTarget;
    if (!waveWaiting)
        _waveWaitSinceMs = 0;
    else if (!_waveWaitSinceMs)
        _waveWaitSinceMs = getMSTime();
    if (!ready && !(waveWaiting && getMSTimeDiff(_waveWaitSinceMs, getMSTime()) >=
                                       (wave->waveWaitMs ? wave->waveWaitMs : WAVE_WAIT_MS)))
    {
        // The walk at an awaited portal is over as well: on its clock the moves to the member below were refused.
        if (_awaitWalk && (dead || fighting))
        {
            stopWalk();
            _awaitWalk = false;
        }
        // Go to a member something is fighting out of the leader's sight: the Azure Magus caught the priest 16 yd off
        // the entrance corridor while the others had walked on 40 yd round the corner, and the leader waited there
        // for eight minutes while the priest fought him alone (run 1936).
        // One only channelled on, nothing swinging at it, is freed at the channeler: straight on where the path stops
        // short of its sight, as Taldaram's platform is an object the navmesh does not have (Ahn'kahet, hu7 realm 4).
        Unit* const channeler = !dead && fighting && fighting != bot && fighting->getAttackers().empty()
                                    ? AttackersValue::ChannelerOn(fighting)
                                    : nullptr;
        if (channeler)
        {
            bool const walked = MoveTo(channeler->GetMapId(), channeler->GetPositionX(), channeler->GetPositionY(),
                                       channeler->GetPositionZ(), false, false, false, false,
                                       MovementPriority::MOVEMENT_NORMAL);
            bool const stepped = !walked && botAI->CanMove() && bot->movespline->Finalized() &&
                                 !IsWaitingForLastMove(MovementPriority::MOVEMENT_NORMAL) &&
                                 !bot->IsWithinLOSInMap(channeler) &&
                                 bot->GetDistance(channeler) < CHANNELER_STEP_RANGE &&
                                 StepTowards(channeler->GetPositionX(), channeler->GetPositionY());
            if (walked || stepped || TraceDue())
                LOG_DEBUG("playerbots", "dungeon-run bot={} to {} channelling on {} dist={:.1f} los={} walked={} "
                          "stepped={}", bot->GetName(), channeler->GetName(), fighting->GetName(),
                          bot->GetDistance(channeler), bot->IsWithinLOSInMap(channeler), walked, stepped);
        }
        else if (!dead && fighting && fighting != bot &&
                 (bot->GetDistance(fighting) > 10.0f || !bot->IsWithinLOSInMap(fighting)))
            MoveTo(fighting->GetMapId(), fighting->GetPositionX(), fighting->GetPositionY(), fighting->GetPositionZ(),
                   false, false, false, false, MovementPriority::MOVEMENT_NORMAL);
        // To what holds a member in combat for long: a Mindless Servant off the walkway, out of everyone's sight,
        // kept the priest in combat at full health and the leader beside her waited until the run was stopped
        // (Utgarde Pinnacle, my-mac run 100239); a Strategist stood 18 yd off the tank, out of its sight, the same
        // way (Utgarde Keep, run 100123). Walked to, it is in sight and fought.
        // One standing close by behind a corner is gone to at once: it will not come, and unseen it is no target. A
        // Strategist behind the forge took 26k off the rogue in 10 s with the tank idle 10 yd off (Utgarde Keep heroic,
        // hpass861 realm 3). Those on their way, as the Tribunal's waves, are waited for.
        uint32 const nowMs = getMSTime();
        if (dead || !fighting)
            _fightingSince = ObjectGuid::Empty;
        else
        {
            if (fighting->GetGUID() != _fightingSince)
            {
                _fightingSince = fighting->GetGUID();
                _fightingSinceMs = nowMs;
            }
            Unit* holder = nullptr;
            for (Unit* attacker : fighting->getAttackers())
                if (attacker && attacker->IsAlive() && attacker->GetMapId() == bot->GetMapId() &&
                    (!holder || bot->GetDistance(attacker) < bot->GetDistance(holder)))
                    holder = attacker;
            bool const inSight = holder && bot->IsWithinLOSInMap(holder);
            bool const heldLong = getMSTimeDiff(_fightingSinceMs, nowMs) >= HELD_IN_COMBAT_MS;
            bool const behindCorner = holder && !inSight && !holder->isMoving() &&
                                      bot->GetDistance(holder) <= UNSEEN_HOLDER_RANGE &&
                                      bot->GetDistance(fighting) <= 10.0f && bot->IsWithinLOSInMap(fighting);
            if (holder && (behindCorner || (heldLong && (bot->GetDistance(holder) > 5.0f || !inSight))))
            {
                if (TraceDue())
                    LOG_DEBUG("playerbots", "dungeon-run bot={} to {} holding {} in combat dist={:.1f} los={}",
                              bot->GetName(), holder->GetName(), fighting->GetName(), bot->GetDistance(holder),
                              inSight);
                MoveTo(holder->GetMapId(), holder->GetPositionX(), holder->GetPositionY(), holder->GetPositionZ(),
                       false, false, false, false, MovementPriority::MOVEMENT_NORMAL);
            }
        }
        // Take the group to a dead member so the healers are in range and in sight of the body: a rogue who died
        // on the ledge above the ramp lay 34 yd away and 11 yd up and was never resurrected (run 1810).
        // A member who released its spirit stands wherever its ghost is; the body is what gets resurrected.
        if (dead)
        {
            WorldLocation const body = dead->HasPlayerFlag(PLAYER_FLAGS_GHOST) ? dead->GetCorpseLocation()
                                                                                 : dead->GetWorldLocation();
            if (body.GetMapId() == bot->GetMapId() && bot->GetDistance(body) > 10.0f)
            {
                bool const moved = MoveTo(bot->GetMapId(), body.GetPositionX(), body.GetPositionY(),
                                          body.GetPositionZ(), false, false, false, false,
                                          MovementPriority::MOVEMENT_NORMAL);
                if (TraceDue())
                {
                    LastMovement& lastMove = *context->GetValue<LastMovement&>("last movement");
                    LOG_DEBUG("playerbots", "dungeon-run bot={} to body of {} dist={:.1f} moved={} can_move={} "
                              "last_priority={} last_age_ms={}", bot->GetName(), dead->GetName(),
                              bot->GetDistance(body), moved, botAI->CanMove(), uint32(lastMove.priority),
                              getMSTimeDiff(lastMove.msTime, getMSTime()));
                }
            }
        }
        if (!dead && !fighting && wave && RestAtHold(*wave, waveIndex))
            return true;
        // Waiting for a wave also stops the walk to it: sent 192 yd to Salramm a tick before the priest sat down to
        // drink, the leader walked on "waiting" and pulled him with her 127 yd behind (Culling, cos-1207f realm 1).
        if (!dead && !fighting)
            stopWalk();
        uint32 const now = getMSTime();
        if (getMSTimeDiff(_lastWaitLogMs, now) >= WAIT_LOG_INTERVAL_MS)
        {
            _lastWaitLogMs = now;
            LOG_DEBUG("playerbots", "dungeon-run bot={} waiting: {} progress={:.0f}", bot->GetName(), waitReason,
                      AI_VALUE(float, "dungeon run progress"));
            if (dead)
                LOG_DEBUG("playerbots", "dungeon-run bot={} dead member {} death_state={} ghost={} rez_requested={} "
                          "dist={:.1f}", bot->GetName(), dead->GetName(), uint32(dead->getDeathState()),
                          dead->HasPlayerFlag(PLAYER_FLAGS_GHOST), dead->isResurrectRequested(),
                          bot->GetDistance(dead));
        }
        return false;
    }

    Unit* target = nullptr;
    GameObject* object = nullptr;
    uint32 index = 0;
    DungeonRouteItem const* item = NextItem(*route, target, object, index);
    _openAlong = item ? item->along : 0.0f;
    // A pack the route fights at a hold point: the group waits there and the leader pulls alone, as players stand
    // round the corner while the tank goes for the pull. Following the leader to the pull, the others were caught in
    // the pack (Kolurg, Nexus run 1963; Ahn'kahet's crawlers, run 1972).
    // On the first approach the group follows the leader to the hold before being told to stay. Sent there
    // ahead, members took their own ways: from Amanitar's cave the next hold point lay 157 yd off and the mage's move
    // found no path (Ahn'kahet, run 2118); from Taldaram's room the mage stood over the ledge 23 yd above it, its way
    // down the ramp the leader's (run 2127). Not while any of the group still fights: the tank out of combat with the
    // Nexus rift's surges on the others, the group was held again out of sight of the rift, which was never killed and
    // kept summoning them for seven minutes (run 2124).
    // 拉脱了、怪还在的包：不用 target 也要走到集合点守着（下面的 StuckWithoutProgress 给出等待上限）。
    // 没有这条，「等它回来」的 item 会落到函数末尾的 `!target && ...` 早返回，人站在原地、
    // 既不守集合点也没有看门狗 —— 位置对但没有任何机制把它拉出来。
    // Only a pack this item itself pulled: "anyone held" let it pick Drak'Tharon's scenery corpses (unselectable,
    // never pulled) next to a held pack and wait on them forever (DTK pack 302, runs after 2026-11-04).
    bool const waitingForPack = !target && item && item->hold && _pullAttempts.count(index) && AnySpawnAlive(*item);
    // Waiting by an open portal (await=) the group goes with the leader, not held at the hold point: held in the middle
    // they stood 60 yd off while the tank waited at the portal, and a mage drinking there was the nearest when its
    // elites stepped out (Violet Hold, vh_keeperback realm 5). Off the portal itself is the dungeon strategy's.
    bool const awaiting = item && item->repeat && !target && AwaitedCreature(bot, *item, SUMMON_SIGHT);
    // Something to fight while the leader still walks at the awaited portal: that walk is over. Left on its clock,
    // the next move (to the hold below) was refused and the leader walked on up the ramp past three elites coming
    // down it, which went for the mage behind (heroic-unified-2026-12-16 a0 realm 1, dead).
    if (_awaitWalk && target && bot->isMoving())
    {
        LOG_DEBUG("playerbots", "dungeon-run bot={} walk to the awaited portal ended item={} target={} dist={:.1f}",
                  bot->GetName(), index, target->GetName(), bot->GetDistance(target));
        stopWalk();
    }
    _awaitWalk = false;
    if (item && item->hold && (target || waitingForPack) && !GroupFighting() && !awaiting)
    {
        bool const heldHere =
            !_held.empty() && _holdX == item->holdX && _holdY == item->holdY && _holdZ == item->holdZ;
        if (_returningToHold && !heldHere)
            ReleaseGroup();
        if ((!heldHere || _returningToHold) && bot->GetExactDist(item->holdX, item->holdY, item->holdZ) > HOLD_ARRIVED)
        {
            bool moved = MoveTo(bot->GetMapId(), item->holdX, item->holdY, item->holdZ, false, false, false, false,
                                MovementPriority::MOVEMENT_NORMAL);
            // On a repeat pull past a patrol, return together to the hold the group already used.
            // Following the turning tank sent the rogue into the patrol behind it (HoL r15, realm 1).
            if (moved && !heldHere && item->stay && item->awaySpawn && _pullAttempts.count(index) && bot->GetGroup())
            {
                bool close = true;
                for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                    if (Player* member = ref->GetSource();
                        member && (member->IsInCombat() || member->GetMapId() != bot->GetMapId() ||
                                   member->GetExactDist(item->holdX, item->holdY, item->holdZ) > GROUP_RANGE))
                    {
                        close = false;
                        break;
                    }
                if (close)
                {
                    HoldGroupAt(*item);
                    _returningToHold = true;
                    LOG_DEBUG("playerbots", "dungeon-run bot={} regroup on return item={}", bot->GetName(), index);
                }
            }
            if (!moved && _returningToHold)
            {
                if (!bot->movespline->Finalized() && (IsDuplicateMove(item->holdX, item->holdY, item->holdZ) ||
                                                      IsWaitingForLastMove(MovementPriority::MOVEMENT_NORMAL)))
                    return true;
                ReleaseGroup();
            }
            // The hold point out of the leader's reach: left on Taldaram's lowered platform it stands 44 yd from the
            // Twilight hall's hold point and 28 yd above it, and every move straight there was refused for eight
            // minutes (Ahn'kahet, run 2402). The route's own nodes lead to that hold point, so walk them instead.
            if (!moved)
            {
                // A pending order to return to the group is not a failed path. Stepping ahead can pull the next pack.
                // Keep the progress timeout: a partial path can keep accepting the same unreachable destination.
                float const progress = AI_VALUE(float, "dungeon run progress");
                bool const duplicate = IsDuplicateMove(item->holdX, item->holdY, item->holdZ);
                bool const waiting = IsWaitingForLastMove(MovementPriority::MOVEMENT_NORMAL);
                if ((duplicate || waiting) &&
                    (!bot->movespline->Finalized() || !StuckWithoutProgress(index, progress, *item)))
                {
                    if (TraceDue())
                        LOG_DEBUG("playerbots", "dungeon-run bot={} hold pending item={} dup={} wait={} moving={}",
                                  bot->GetName(), index, duplicate, waiting, !bot->movespline->Finalized());
                    _holdRefusedItem = UINT32_MAX;
                    return false;
                }
                moved = MoveToFloorNodeAhead(*route, progress) != nullptr;
                // Neither can be walked to: the leader stopped on Gundrak's pool stairs to wait for the group, the
                // last step down to the hold point was refused from there and the route has no node past it - the
                // same order every tick until the run was stopped (heroic-unified f4 realm 3, ws2 realm 3). Walked
                // away from like a hold the group never gathers at, on a clock of its own: the stuck window can be
                // old from the walk here, and one refused tick is no dead end. Not a boss - the run ends with it.
                uint32 const now = getMSTime();
                if (moved || _holdRefusedItem != index)
                {
                    _holdRefusedItem = moved ? UINT32_MAX : index;
                    _holdRefusedSinceMs = now;
                }
                else if (!item->boss && bot->movespline->Finalized() &&
                         getMSTimeDiff(_holdRefusedSinceMs, now) >= STUCK_PROGRESS_MS)
                {
                    _holdRefusedItem = UINT32_MAX;
                    _pullAttempts[index] = MAX_PULL_ATTEMPTS;
                    LOG_DEBUG("playerbots", "dungeon-run bot={} skip item={} along={:.0f} target={} - hold out of "
                              "reach", bot->GetName(), index, item->along, target ? target->GetName() : "object");
                }
            }
            else
                _holdRefusedItem = UINT32_MAX;
            if (TraceDue())
                LOG_DEBUG("playerbots", "dungeon-run bot={} leading the group to the hold point of item={} moved={}",
                          bot->GetName(), index, moved);
            return moved;
        }
        _returningToHold = false;
        // Returning from a side boss can outlast the progress window. Count arrival once, never a loop.
        if (bot->GetExactDist(item->holdX, item->holdY, item->holdZ) <= HOLD_ARRIVED &&
            _reachedHolds.insert(index).second && _stuckItem == index && _stuckSinceMs)
        {
            LOG_DEBUG("playerbots", "dungeon-run bot={} reached hold item={} after {}ms", bot->GetName(), index,
                      getMSTimeDiff(_stuckSinceMs, runMs));
            _stuckSinceMs = runMs;
        }
        if (!HoldGroupAt(*item))
        {
            // The group never gathers: stragglers left on the floor above the hold point sit there as long as the
            // leader waits, and nothing asks whether the wait is going anywhere. Ahn'kahet's Twilight hall: two
            // members stuck on node 826, 43 yd off and a floor up, held the leader at (497.3,-806.1,-24.2) for eight
            // minutes. The stuck watchdog further down covers every other shape but is never reached from here - this
            // return comes first (the boss-untouchable branch's own comment notes the same for its shape). Ask it
            // here too: a hold the group cannot come to is walked away from, not waited out.
            float const heldProgress = AI_VALUE(float, "dungeon run progress");
            if (StuckWithoutProgress(index, heldProgress, *item))
            {
                bool const walked = ++_stuckWindows <= STUCK_WALK_WINDOWS &&
                                    MoveToFloorNodeAhead(*route, heldProgress) != nullptr;
                if (!walked)
                {
                    _pullAttempts[index] = MAX_PULL_ATTEMPTS;
                    LOG_DEBUG("playerbots", "dungeon-run bot={} skip item={} along={:.0f} target={} - hold never "
                              "gathered", bot->GetName(), index, item->along, target ? target->GetName() : "object");
                }
                return walked;
            }
            if (TraceDue())
                LOG_DEBUG("playerbots", "dungeon-run bot={} sending the group to the hold point of item={}",
                          bot->GetName(), index);
            return false;
        }
    }
    else
        ReleaseGroup();
    // The boss is there but cannot be attacked yet: wait for it where the route says.
    if (item && item->boss && !target)
    {
        if (item->hold && !AtHold(*item))
            return MoveTo(bot->GetMapId(), item->holdX, item->holdY, item->holdZ, false, false, false, false,
                          MovementPriority::MOVEMENT_NORMAL);
        // 站到集合点上了、boss 还是不可打：等一会儿可以，无限等不行。耶戈达（AK item 49）就死在这 ——
        // 她的集合点离入会者中心 24.8 码，而入会者要 26 码内才起身，跪着时 IsValidAttackTarget() 为假，
        // NearestLivingMember 恒空，事件永不开始（realm2 run2429 与 realm3 run2442 各 45 次
        // `waiting for boss item=49`，坦克钉在 (366.2,-729.8,-16.2) 一直耗到 8 分钟 route stalled）。
        // 真人这时是走上去把事件开起来，不是站着等。超时后朝 boss 走；走不过去就顺路线的同层节点往前。
        uint32 const nowMs = getMSTime();
        if (_bossWaitItem != index)
        {
            _bossWaitItem = index;
            _bossWaitSinceMs = nowMs;
        }
        if (getMSTimeDiff(_bossWaitSinceMs, nowMs) >= BOSS_ATTACKABLE_WAIT_MS)
        {
            bool moved = MoveTo(bot->GetMapId(), item->x, item->y, item->z, false, false, false, false,
                                MovementPriority::MOVEMENT_NORMAL);
            if (!moved)
                moved = MoveToFloorNodeAhead(*route, AI_VALUE(float, "dungeon run progress")) != nullptr;
            if (TraceDue())
                LOG_DEBUG("playerbots", "dungeon-run bot={} boss item={} not attackable for {}ms, walking in moved={}",
                          bot->GetName(), index, BOSS_ATTACKABLE_WAIT_MS, moved);
            if (moved)
                return true;
        }
        else if (TraceDue())
            LOG_DEBUG("playerbots", "dungeon-run bot={} waiting for boss item={} to be attackable", bot->GetName(),
                      index);
        return false;
    }
    if (!item || (!target && !item->object && !item->drop && !item->cross && !item->fly && !item->waitMs &&
                  !item->gossipEntry &&
                  item->summonEntries.empty()))
    {
        if (TraceDue())
            LOG_DEBUG("playerbots", "dungeon-run bot={} route cleared progress={:.0f}", bot->GetName(),
                      AI_VALUE(float, "dungeon run progress"));
        return false;
    }

    float const progress = AI_VALUE(float, "dungeon run progress");
    if (object && bot->IsWithinDistInMap(object, object->GetInteractionDistance() - 1.0f))
        return UseObject(*item, index, object);

    if (item->waitMs)
    {
        if (bot->GetExactDist(item->x, item->y, item->z) > 3.0f)
            return MoveTo(bot->GetMapId(), item->x, item->y, item->z, false, false, false, false,
                          MovementPriority::MOVEMENT_NORMAL);
        uint32 const now = getMSTime();
        // Only time stood there counts: a fight in between restarts it. Pit of Saron's wait for the Krick scene ran
        // through a 240 s Ick fight and was over when Ick died; the leader reached the first ambush's trigger 60 s
        // before Tyrannus reached his mark, the ambush never came and neither did the second (pos_rock r4).
        if (_waitItem != index || getMSTimeDiff(_waitLastMs, now) > WAIT_GAP_MS)
        {
            _waitItem = index;
            _waitSinceMs = now;
        }
        _waitLastMs = now;
        if (getMSTimeDiff(_waitSinceMs, now) < item->waitMs)
            return false;
        _waitsDone.insert(index);
        LOG_DEBUG("playerbots", "dungeon-run bot={} waited item={} along={:.0f}", bot->GetName(), index, item->along);
        return false;
    }

    // Talk to an event's starter, as a player clicks the gossip option: Lieutenant Sinclari opens the Violet Hold.
    if (item->gossipEntry)
    {
        if (item->gossipWaitBossActive)
        {
            uint32 const bossId = *item->gossipWaitBossActive;
            InstanceScript const* instance = bot->GetInstanceScript();
            if (!instance || bossId >= instance->GetEncounterCount())
            {
                if (TraceDue())
                    LOG_DEBUG("playerbots", "dungeon-run bot={} gossip item={} invalid wait_boss_active={}",
                              bot->GetName(), index, bossId);
            }
            else if (instance->GetBossState(bossId) == IN_PROGRESS)
            {
                if (TraceDue())
                    LOG_DEBUG("playerbots",
                              "dungeon-run bot={} gossip item={} along={:.0f} waiting for boss={} state=IN_PROGRESS "
                              "app_ms={}",
                              bot->GetName(), index, item->along, bossId, getMSTime());
                return false;
            }
        }

        Creature* npc = GossipNpc(*item);
        if (!npc && TraceDue())
            LOG_DEBUG("playerbots", "dungeon-run bot={} gossip item={} entry={} not within {:.0f} yd (alive)",
                      bot->GetName(), index, item->gossipEntry, SUMMON_SIGHT);
        // An escort fights its way on and the group fights with it: what attacks the escort attacks no one of the
        // group, so nothing else engages it. Arthas fought Fire Street alone, the leader beside him and the group out
        // of combat for five minutes, and died twice; each time he started the street over (Culling, run 2550).
        // What it is only in combat with counts too: an escort walks no waypoint while in combat, and three Risen
        // Zombies that engaged Arthas on his way to the Town Hall stood 200 yd back at full health, attacking no one,
        // and held him there until the run was stopped (run 2553). Out of reach, the leader goes to it.
        if (item->until && npc && npc->IsInCombat())
        {
            Unit* foe = nullptr;
            auto const consider = [this, &foe](Unit* unit)
            {
                if (unit && unit->IsInWorld() && unit->IsAlive() && bot->IsValidAttackTarget(unit) &&
                    (!foe || bot->GetDistance(unit) < bot->GetDistance(foe)))
                    foe = unit;
            };
            for (Unit* attacker : npc->getAttackers())
                consider(attacker);
            for (auto const& [guid, reference] : npc->GetCombatManager().GetPvECombatRefs())
                consider(reference->GetOther(npc));
            bool const attacked = foe && Attack(foe);
            bool const moved = foe && !attacked &&
                               MoveTo(foe->GetMapId(), foe->GetPositionX(), foe->GetPositionY(), foe->GetPositionZ(),
                                      false, false, false, false, MovementPriority::MOVEMENT_NORMAL);
            if (attacked || moved)
            {
                if (TraceDue())
                    LOG_DEBUG("playerbots", "dungeon-run bot={} gossip item={} defending {} from {} dist={:.1f} {}",
                              bot->GetName(), index, npc->GetName(), foe->GetName(), bot->GetDistance(foe),
                              attacked ? "attack" : "approach");
                return true;
            }
        }
        // The range a player talks from, as the core checks it: Jaina's escape post sits off the navmesh and the
        // leader's path ends 4.99 yd from her, out of a 4 yd centre-to-centre limit, so the escape never started
        // (hor g219b realms 4, 6, 8).
        if (!npc || !npc->IsWithinDistInMap(bot, INTERACTION_DISTANCE))
        {
            float const x = npc ? npc->GetPositionX() : item->x;
            float const y = npc ? npc->GetPositionY() : item->y;
            float const z = npc ? npc->GetPositionZ() : item->z;
            return MoveTo(bot->GetMapId(), x, y, z, false, false, false, false, MovementPriority::MOVEMENT_NORMAL);
        }
        // Not offering it yet (walking an escort, a fight still on): wait by it, as a player waits for the "!" to
        // come back. Brann Bronzebeard offers the Tribunal of Ages only once his escort reaches it.
        if (!npc->HasNpcFlag(UNIT_NPC_FLAG_GOSSIP))
        {
            if (TraceDue())
                LOG_DEBUG("playerbots", "dungeon-run bot={} gossip item={} waiting for {} to offer it", bot->GetName(),
                          index, npc->GetName());
            return false;
        }
        // An option the menu would not show this player (its conditions) is not clicked: the Trial of the Champion's
        // announcer offers the joust only to a player on a mount, as the client lists it.
        GossipMenuItemsMapBounds const options = sObjectMgr->GetGossipMenuItemsMapBounds(item->gossipMenu);
        for (auto option = options.first; option != options.second; ++option)
            if (option->second.OptionID == item->gossipOption &&
                !sConditionMgr->IsObjectMeetToConditions(bot, npc, option->second.Conditions))
            {
                if (TraceDue())
                    LOG_DEBUG("playerbots", "dungeon-run bot={} gossip item={} {} option={} not offered to it",
                              bot->GetName(), index, npc->GetName(), item->gossipOption);
                return false;
            }
        if (!sScriptMgr->OnGossipSelect(bot, npc, item->gossipMenu, item->gossipOption) && npc->AI())
            npc->AI()->sGossipSelect(bot, item->gossipMenu, item->gossipOption);
        _gossipsDone.insert(index);
        LOG_DEBUG("playerbots", "dungeon-run bot={} gossip item={} {} menu={} option={}", bot->GetName(), index,
                  npc->GetName(), item->gossipMenu, item->gossipOption);
        return true;
    }

    // Waves with none in the room: wait at the hold point for the next; without one (a hold point holds the group
    // back from the pull), at the item's own point - the Culling of Stratholme's waves stand 100-250 yd apart.
    if (item->repeat && !target)
    {
        // Unless the next has shown where it comes from: a Violet Hold portal opens 10 s before its keeper or elites
        // step out, and players are standing there when they do. Waited for in the middle, the invaders walked past
        // the group to the seal and broke it over the event (vh-wave-2026-12-07: realms 1 and 6, pull-near 7).
        if (!item->awaitEntries.empty())
        {
            Creature* nearest = AwaitedCreature(bot, *item, SUMMON_SIGHT);
            if (nearest)
            {
                if (TraceDue())
                    LOG_DEBUG("playerbots", "dungeon-run bot={} wave item={} awaited at {} ({:.1f},{:.1f},{:.1f}) dist={:.1f}",
                              bot->GetName(), index, nearest->GetName(), nearest->GetPositionX(),
                              nearest->GetPositionY(), nearest->GetPositionZ(), bot->GetExactDist(nearest));
                if (bot->GetExactDist(nearest) > AWAIT_ARRIVED)
                {
                    _awaitWalk = true;
                    return MoveTo(nearest->GetMapId(), nearest->GetPositionX(), nearest->GetPositionY(),
                                  nearest->GetPositionZ(), false, false, false, false, MovementPriority::MOVEMENT_NORMAL);
                }
                return false;
            }
        }
        if (item->hold ? !AtHold(*item) : bot->GetExactDist(item->x, item->y, item->z) > 5.0f)
            return item->hold ? MoveTo(bot->GetMapId(), item->holdX, item->holdY, item->holdZ, false, false, false,
                                       false, MovementPriority::MOVEMENT_NORMAL)
                              : MoveTo(bot->GetMapId(), item->x, item->y, item->z, false, false, false, false,
                                       MovementPriority::MOVEMENT_NORMAL);
        if (TraceDue())
        {
            LOG_DEBUG("playerbots", "dungeon-run bot={} waiting for the next wave of item={}", bot->GetName(), index);
            // What of the wave is still about but cannot be fought: a wave that never ends holds the next one back.
            std::list<Creature*> left;
            bot->GetCreatureListWithEntryInGrid(left, item->summonEntries, SUMMON_SIGHT + item->radius);
            for (Creature* creature : left)
                if (creature->IsAlive())
                    LOG_DEBUG("playerbots", "dungeon-run bot={} wave item={} left: {} entry={} at ({:.1f},{:.1f},{:.1f}) "
                              "dist={:.1f} seen={} attackable={} combat={}", bot->GetName(), index,
                              creature->GetName(), creature->GetEntry(), creature->GetPositionX(),
                              creature->GetPositionY(), creature->GetPositionZ(), bot->GetExactDist(creature),
                              bot->CanSeeOrDetect(creature), bot->IsValidAttackTarget(creature),
                              creature->IsInCombat());
        }
        return false;
    }

    // A hole to jump down (Azjol-Nerub: from Hadronox's pit into the pool of Anub'arak's cavern, 360 yd below; the
    // water takes the fall as it does for a player). Walk to the rim, then everyone steps over; gravity does the rest.
    if (item->drop)
    {
        // Walk to the rim on the navmesh; a path aimed at the hole itself ends wherever the navmesh has a floor
        // under it - z 0 here - and took the tank straight down through the level (run 1867).
        if (bot->GetExactDist(item->rimX, item->rimY, item->rimZ) > DROP_AT_RIM)
            return MoveTo(bot->GetMapId(), item->rimX, item->rimY, item->rimZ, false, false, false, false,
                          MovementPriority::MOVEMENT_NORMAL);
        _dropItem = index;
        PushOverDrop(*item);
        StepOverDrop(*item);
        LOG_DEBUG("playerbots", "dungeon-run bot={} drop item={} along={:.0f} at ({:.1f},{:.1f},{:.1f})",
                  bot->GetName(), index, item->along, item->x, item->y, item->z);
        return true;
    }

    // A walkway the navmesh does not have: Gundrak's way to Gal'darah is the centre's keystone, raised once the three
    // altars are used - a game object. The path went down into the pit under it instead, ended under his room and
    // the tank fell through the map (run 2159). The group gathers at its start and walks straight over it together.
    if (item->cross)
    {
        if (!CrossOver(*item, index))
            return true;
        _crossesDone.insert(index);
        _crossItem = UINT32_MAX;
        _crossTry = UINT32_MAX;
        _crossGatheredItem = UINT32_MAX;
        return false;
    }

    // Platforms with no way between them on foot: the Oculus rings, where the Centrifuge Constructs and Varos are
    // fought on foot (the drakes' spells only take the flying adds and Eregos - conditions) and the drakes carry the
    // group from one to the next.
    if (item->fly)
    {
        if (!FlyOver(*item, index))
            return true;
        _fliesDone.insert(index);
        _flyItem = UINT32_MAX;
        return false;
    }

    // A pack the encounter sends by itself: stand and wait for it. Krik'thir sends his watchers one at a time once
    // the first is engaged; the leader pulling the next one as well brought two groups at once and wiped (run 1856).
    if (item->sent)
    {
        uint32 const now = getMSTime();
        if (_sentItem != index)
        {
            _sentItem = index;
            _sentSinceMs = now;
        }
        // Summoned, arrived and standing: it is not coming. Pit of Saron's ambushers walk to their marks on the ramp to
        // the tunnel and wait there; they are pulled down from below once in place.
        bool const settled = target && !item->summonEntries.empty() && !target->isMoving() && !target->IsInCombat();
        if (!settled && getMSTimeDiff(_sentSinceMs, now) < SENT_WAIT_MS)
        {
            // Wait where the route says: Hadronox has to be met on the upper platform, where she webs the tunnel doors
            // shut; met halfway down the ramp she kept eating the crypt fiends that poured out and never died (run
            // 1868). Only while waiting: once the pack stands, the pull spot is the place, and sent back to the hold
            // from it every tick the leader stood under Pit of Saron's first ambush and never pulled (run 2270).
            if (item->hold && !AtHold(*item))
                return MoveTo(bot->GetMapId(), item->holdX, item->holdY, item->holdZ, false, false, false, false,
                              MovementPriority::MOVEMENT_NORMAL);
            if (TraceDue())
                LOG_DEBUG("playerbots", "dungeon-run bot={} holding for sent item={} target={} waited={}ms",
                          bot->GetName(), index, target ? target->GetName() : "-",
                          getMSTimeDiff(_sentSinceMs, now));
            return false;
        }
    }

    // A pack with a pull spot is pulled from there, as a tank stops in a doorway: walking the route into the room
    // took the leader from first sight of Kolurg's escort (36 yd) to 20 yd of it in one step, and Kolurg came too
    // (run 1923). Away from the spot, nothing else is pulled on the way.
    bool atSpot = false;
    bool spotRefused = false;
    // A patrol passing the spot comes with whatever is pulled there: wait where the group holds until it has walked
    // off. Going down to the swarmers' spot as the lower room's patrol passed 22 yd from it brought the patrol and the
    // squad it walks through (Ahn'kahet, run 2057, wipe).
    // Far off is not walked off: a patrol at the far end of its walk is back in seconds. Ahn'kahet's lower room patrol
    // is 40 yd from the swarmers' spot for 23 s of its 55, out and back; leaving the hold late in those the leader had
    // the swarmers 6-8 s before it stood at the foot of the ramp again, the others still coming down past it, and it
    // saw one of them first in 5 runs of 5 (the tank in 25 of 26 with 14 s or more; heroic-unified fix18, u3 realm 8:
    // its Web Winder pulled the priest into the next pack). With ":leaving" the leader does not set off while it walks
    // back at the spot; on the way down the distance alone decides, as before. One standing still far off is not
    // waited for: nothing here ends a wait for a patrol that never moves again.
    if (target && item->from && item->awaySpawn && bot->GetExactDist(item->fromX, item->fromY, item->fromZ) > 3.0f)
    {
        Position const spot(item->fromX, item->fromY, item->fromZ);
        // Anywhere within the hold's arrival range, where the hold step leaves the leader.
        bool const settingOff = item->awayLeaving && item->hold &&
                                bot->GetExactDist(item->holdX, item->holdY, item->holdZ) <= HOLD_ARRIVED;
        auto const bounds = bot->GetMap()->GetCreatureBySpawnIdStore().equal_range(item->awaySpawn);
        for (auto itr = bounds.first; itr != bounds.second; ++itr)
        {
            Creature* patrol = itr->second;
            if (!patrol || !patrol->IsAlive() || patrol->IsInCombat())
                continue;
            bool const far = patrol->GetExactDist2d(item->fromX, item->fromY) >= item->awayDistance;
            if (far && !(settingOff && patrol->isMoving() && patrol->HasInArc(float(M_PI), &spot)))
                continue;
            if (TraceDue())
                LOG_DEBUG("playerbots",
                          "dungeon-run bot={} waiting for {} to walk off the spot of item={} dist={:.1f}{}",
                          bot->GetName(), patrol->GetName(), index,
                          patrol->GetExactDist2d(item->fromX, item->fromY), far ? " coming back" : "");
            return false;
        }
    }
    // The wait at the spot over and the pack still out of reach: walk at it from here, not back to the spot. Sent back
    // to it every other tick, the leader went to and fro between the spot and the stop short until the approach timed
    // out and the pack was given up: Halls of Lightning's pack 579 Firestorm, wandering 33-40 yd off the spot, was left
    // alive in 6 runs of 6 (hol_579), the "walked to after a while" below never happening. Back at the item after a
    // fight the wait starts anew (Execute resets it).
    uint32 const spotNow = getMSTime();
    bool const spotWaitOver = target && item->from && _spotItem == index &&
                              getMSTimeDiff(_spotSinceMs, spotNow) >=
                                  (item->spotWaitMs ? item->spotWaitMs : SPOT_WAIT_MS);
    if (spotWaitOver)
    {
        if (TraceDue())
            LOG_DEBUG("playerbots", "dungeon-run bot={} spot wait over for item={}: walking at {} dist={:.1f}",
                      bot->GetName(), index, target->GetName(), bot->GetDistance(target));
    }
    if (target && item->from && !spotWaitOver)
    {
        // Over the spot counts as at it: a spot written at the floor's height under a ledge (z -31.6 for -25.1) kept
        // the leader 6.5 yd "away" standing on it, the move went nowhere and the spot was taken as refused, and the
        // leader walked at the patrol it was to wait for (Ahn'kahet, run 2025).
        if (bot->GetExactDist2d(item->fromX, item->fromY) > 3.0f ||
            std::fabs(bot->GetPositionZ() - item->fromZ) > SPOT_HEIGHT_TOLERANCE)
        {
            // The wait for a patrol is where the group holds, not out at the spot. Utgarde Pinnacle's lower hall: the
            // spot is 19-21 yd from the patrol's path, and in 81 runs of 138 the two Berserkers walked up to the tank
            // waiting on it and called the pack beside them - three Terrifys, the tank feared into the next pack (q15
            // realm 8, 4 deaths). On every approach, a retry after the crowd-control gate too, and anywhere within the
            // hold's arrival range, where the hold step leaves the leader. Farther out the leader walks on: the same
            // test waits at the spot, as before.
            if (item->hold && PatrolNotWalkedOff(*item, index, target) &&
                bot->GetExactDist(item->holdX, item->holdY, item->holdZ) <= HOLD_ARRIVED)
                return !AtHold(*item) && MoveTo(bot->GetMapId(), item->holdX, item->holdY, item->holdZ, false, false,
                                                false, false, MovementPriority::MOVEMENT_NORMAL);
            if (MoveTo(bot->GetMapId(), item->fromX, item->fromY, item->fromZ, false, false, false, false,
                       MovementPriority::MOVEMENT_NORMAL))
                return true;
            // Not refused, only not yet: the move there under way, or another one still running out. Walking at the
            // pack instead started a move of its own every tick, the spot was "refused" again for waiting on it, and
            // the leader stood under Pit of Saron's first ambush for ten minutes (runs 2259, 2264).
            if (IsDuplicateMove(item->fromX, item->fromY, item->fromZ) ||
                IsWaitingForLastMove(MovementPriority::MOVEMENT_NORMAL))
                return false;
            // Refused (another floor from where the leader stands): walk the route on towards it instead. On a ledge
            // over Ahn'kahet's lower room the spot 18 yd below was refused every tick and the run stood still
            // (run 2013).
            spotRefused = true;
        }
        else
            atSpot = true;
    }
    // A pack whose aggro reaches past the default pull distance is engaged from farther, before anyone walks into
    // it: Krik'thir's first watcher group aggroed while the leader was still closing in, before any crowd control.
    // At a spot the route's own pull distance still holds: a patrol is pulled only at the end of its walk, away from
    // the squad it passes (Ahn'kahet's lower room, run 1969).
    float const pullDistance = item->pullDistance > 0.0f ? item->pullDistance
                               : atSpot                  ? PULL_FROM_SPOT_DISTANCE
                                                         : PULL_DISTANCE;
    // At the spot, any member of the pack in reach and in sight is the one pulled, not only the nearest: from
    // Drak'Tharon's spot over the Scourge Brutes the nearest was out of sight, the leader waited two minutes there and
    // then walked into the four of them, wipe in 12 s (run 2216); the Nexus squad before Telestra the same (runs 2188,
    // 2192).
    if (atSpot && !(bot->GetDistance(target) <= pullDistance && bot->IsWithinLOSInMap(target)))
        if (Map* map = bot->GetMap())
            for (uint32 spawnId : item->spawnIds)
            {
                auto const bounds = map->GetCreatureBySpawnIdStore().equal_range(spawnId);
                for (auto itr = bounds.first; itr != bounds.second; ++itr)
                {
                    Creature* member = itr->second;
                    if (member && member->IsAlive() && bot->IsValidAttackTarget(member) &&
                        bot->GetDistance(member) <= pullDistance && bot->IsWithinLOSInMap(member))
                    {
                        target = member;
                        break;
                    }
                }
                if (bot->GetDistance(target) <= pullDistance && bot->IsWithinLOSInMap(target))
                    break;
            }
    // At the spot with the pack out of reach: wait there, as players wait in a doorway for a patrol to come by. Walking
    // after it took the tank past the next squad (Ahn'kahet's first hall, run 1965), and a step off the spot sent the
    // leader straight back to it. A pack that never comes is walked to after a while.
    if (atSpot && !(bot->GetDistance(target) <= pullDistance && bot->IsWithinLOSInMap(target)))
    {
        uint32 const now = getMSTime();
        if (_spotItem != index)
        {
            _spotItem = index;
            _spotSinceMs = now;
        }
        // A patrol whose loop takes longer than the default wait: Halls of Lightning's south Vanguard pair was walked to
        // after 60 s, beside the squad it passes, and both came (my-mac run 100259).
        if (getMSTimeDiff(_spotSinceMs, now) < (item->spotWaitMs ? item->spotWaitMs : SPOT_WAIT_MS))
        {
            // Waiting for a patrol can outlast the stall window. Give the approach a chance once the wait ends.
            if (_stuckItem == index && _stuckSinceMs)
                _stuckSinceMs = now;
            if (TraceDue())
                LOG_DEBUG("playerbots", "dungeon-run bot={} waiting at the pull spot of item={} for {} dist={:.1f}",
                          bot->GetName(), index, target->GetName(), bot->GetDistance(target));
            return false;
        }
    }
    // A patrol walking past the pack comes with it: wait until it is far off and walking away before the
    // crowd-control chain starts (once it has, the casters may already be casting). Drak'Tharon's first hall: the
    // south Belcher on the near half of its loop, 7 yd from the north corner's tormentor, came within 2-7 s with the
    // tormentors of the west corner behind it - 6 wipes (my-mac runs 100063-100098). Far off alone was not enough: let
    // go at 17 yd on its way back, it was there 2 s after the pull (run 100099).
    if (target && _ccGateTarget != target->GetGUID() && PatrolNotWalkedOff(*item, index, target))
        return false;
    // Nothing to show for a whole window while the group stands ready and nobody fights. The harness' stall watchdog
    // cannot see this shape: the tank keeps moving a few yards every tick, which is progress to it while the run goes
    // nowhere (Ahn'kahet, run 2402: 84 minutes of "approach item=41 ... moved=true" 150 yd from the pack it was after,
    // until the run was stopped by hand; after a pull the same shape left the leader standing, run 2401). A player
    // would have gone round the obstacle or given the pack up long before. Walk the nearest node on the leader's own
    // floor; when even that is refused, give up on the item - a boss that stays unhittable never reaches here (the
    // "waiting for boss item to be attackable" branch above returns first, and the encounter's own fix belongs there).
    if (StuckWithoutProgress(index, progress, *item))
    {
        // Walk at it for STUCK_WALK_WINDOWS windows, then give the item up; when that leaves nothing to walk at, stand
        // still. Walking on moves the tank a few yards every tick, which is progress to the harness' watchdog, so a
        // leader that keeps doing it never looks stalled and the run stays up for hours (Ahn'kahet, run 2409: 7445 s,
        // stopped by hand). A quiet end is worth more than an endless run: standing still lets the harness report it.
        bool const walked = ++_stuckWindows <= STUCK_WALK_WINDOWS &&
                            MoveToFloorNodeAhead(*route, progress) != nullptr;
        if (!walked)
        {
            _pullAttempts[index] = MAX_PULL_ATTEMPTS;
            LOG_DEBUG("playerbots", "dungeon-run bot={} skip item={} along={:.0f} target={} - no progress for {}s",
                      bot->GetName(), index, item->along, target ? target->GetName() : "object",
                      STUCK_PROGRESS_MS / 1000);
        }
        return walked;
    }

    if (target && !spotRefused && bot->GetDistance(target) <= pullDistance && bot->IsWithinLOSInMap(target))
    {
        // A pack of three or more gets the trash crowd-control chain first; the leader stands still until the
        // casters have it held (see CcGateOpen). One pull attempt is counted per gate, not per waiting tick.
        // Not where the sapper is seen first: the rogue walking up to Kolurg's escort was hit at 7 yd and the whole
        // group came while the tank stood at the doorway spot, so nothing was pulled back round the bend (run 1929).
        bool nearestDeferred = false;
        if (!item->noCc && !CcGateOpen(*item, target, nearestDeferred))
        {
            // Waiting for the casters is done standing. A stop still out of reach walks on at the pack itself, and
            // that walk went on through the wait, into the pack.
            Creature const* creature = target->ToCreature();
            if (creature && bot->GetExactDist2d(target) < creature->GetAttackDistance(bot) + PULL_PARTY_SPREAD)
                stopWalk();
            return true;
        }
        // Off the mount and pull in the same tick: the outdoor stretch before Ingvar lets the bots ride, and every
        // pull spell failed with "not mounted" until the boss was skipped as unpullable (normal, run 1898); a
        // dismount that yielded the tick was undone by "check mount state" every time (run 1900).
        if (bot->IsMounted())
        {
            WorldPacket packet;
            bot->GetSession()->HandleCancelMountAuraOpcode(packet);
            bot->RemoveAurasByType(SPELL_AURA_MOUNTED);
        }
        // The skull only when it marks this pack: a skull left on a Crystalline Keeper of another pack had the leader
        // pull that one from 100 yd short of the item, and the Keepers, Tenders and Frayers there came (Nexus, run 2007).
        Unit* pullUnit = TrashCcIconUnit(botAI, TRASH_CC_SKULL_ICON);
        if (!pullUnit || !pullUnit->IsAlive() || !InItem(*item, pullUnit))
            pullUnit = target;
        // A sheep can already be the skull when only its caster is in combat (Ahn'kahet pack 1745, runs 2454/2459).
        // Pull a loose member of this item instead; keep the old target only when none is left.
        auto controlled = [&](Unit* unit)
        {
            if (TrashCcIncapacitated(unit, bot))
                return true;
            for (uint8 icon : TRASH_CC_ICONS)
                if (TrashCcIconUnit(botAI, icon) == unit)
                    return true;
            return false;
        };
        // A skull is a kill priority, not proof that the tank can pull it from here.
        if (controlled(pullUnit) || (pullUnit != target && !bot->IsWithinLOSInMap(pullUnit)))
        {
            Unit* best = nullptr;
            bool bestInReach = false;
            float bestDistance = 0.0f;
            auto consider = [&](Creature* member)
            {
                if (!member || !member->IsAlive() || !InItem(*item, member) || !bot->IsValidAttackTarget(member) ||
                    controlled(member))
                    return;
                float const distance = bot->GetDistance(member);
                bool const inReach = distance <= pullDistance && bot->IsWithinLOSInMap(member);
                if (!best || (inReach && !bestInReach) || (inReach == bestInReach && distance < bestDistance))
                {
                    best = member;
                    bestInReach = inReach;
                    bestDistance = distance;
                }
            };
            if (!item->summonEntries.empty())
            {
                std::list<Creature*> creatures;
                bot->GetCreatureListWithEntryInGrid(creatures, item->summonEntries, SUMMON_SIGHT + item->radius);
                for (Creature* member : creatures)
                    consider(member);
            }
            else if (Map* map = bot->GetMap())
                for (uint32 spawnId : item->spawnIds)
                {
                    auto const bounds = map->GetCreatureBySpawnIdStore().equal_range(spawnId);
                    for (auto itr = bounds.first; itr != bounds.second; ++itr)
                        consider(itr->second);
                }
            if (best)
                pullUnit = best;

            // A mark waiting for combat can follow an instant single-target hit. Don't move or break active CC.
            if (best && !bestInReach && nearestDeferred && !bot->IsWithinLOSInMap(best) &&
                !bot->IsWithinMeleeRange(target) && bot->getClass() == CLASS_PALADIN &&
                (botAI->HasStrategy("prot", BOT_STATE_COMBAT) || botAI->HasStrategy("prot", BOT_STATE_NON_COMBAT)))
            {
                uint32 const hand = AI_VALUE2(uint32, "spell id", "hand of reckoning");
                SpellInfo const* spell = sSpellMgr->GetSpellInfo(hand);
                if (spell &&
                    bot->GetExactDist(target) <= bot->GetSpellMaxRangeForTarget(target, spell) - CONTACT_DISTANCE &&
                    botAI->CanCastSpell(hand, target))
                    pullUnit = target;
            }
        }
        uint32& attempts = _pullAttempts[index];
        // Walking up to a boss this comes by every tick until it fights: one attempt, not one a tick.
        if (!BossFoughtWhereItStands(*item, pullUnit) || AI_VALUE(Unit*, "current target") != pullUnit)
            ++attempts;
        LOG_DEBUG("playerbots", "dungeon-run bot={} pull item={} along={:.0f} target={} attempt={} progress={:.0f}",
                  bot->GetName(), index, item->along, pullUnit->GetName(), attempts, progress);
        if (!Pull(*route, *item, pullUnit, progress))
            return false;

        // A sap can leave only a blocked shot. On a retry, keep the pull point and step sideways, never into the pack.
        if (attempts > 1 && _heldForPull && !item->boss && !item->from && !item->hold && !item->clearSpawn &&
            item->summonEntries.empty() && !bot->IsInCombat() && !bot->isMoving() && !bot->IsInWater() &&
            !bot->IsFlying() && !bot->IsFalling() && !bot->GetVehicle() && !pullUnit->isMoving() &&
            !pullUnit->IsInWater() && !pullUnit->IsInCombat() && !controlled(pullUnit) &&
            !bot->IsWithinLOSInMap(pullUnit))
        {
            PullStrategy* strategy = PullStrategy::Get(botAI);
            if (!strategy || strategy->GetTarget() != pullUnit)
                return true;
            float const range = strategy->GetRange();
            if (bot->GetExactDist(pullUnit) > range)
                return true;

            float const angle = bot->GetRelativeAngle(pullUnit);
            for (float side : {float(M_PI_2), -float(M_PI_2)})
            {
                Position const step = bot->GetFirstCollisionPosition(SMOOTH_PATH_STEP_SIZE, angle + side);
                if (bot->GetExactDist2d(step) < bot->GetCombatReach() ||
                    std::fabs(step.GetPositionZ() - bot->GetPositionZ()) > bot->GetCombatReach() ||
                    step.GetExactDist(_holdX, _holdY, _holdZ) > PULL_BACK_MAX_DISTANCE ||
                    pullUnit->GetExactDist(step) > range ||
                    bot->GetMap()->IsInWater(bot->GetPhaseMask(), step.GetPositionX(), step.GetPositionY(),
                                             step.GetPositionZ(), bot->GetCollisionHeight()))
                    continue;

                Position eye = step;
                eye.m_positionZ += bot->GetCollisionHeight();
                Position const hit = pullUnit->GetHitSpherePointFor(eye);
                if (!bot->GetMap()->isInLineOfSight(eye.GetPositionX(), eye.GetPositionY(), eye.GetPositionZ(),
                                                    hit.GetPositionX(), hit.GetPositionY(), hit.GetPositionZ(),
                                                    bot->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS,
                                                    VMAP::ModelIgnoreFlags::Nothing))
                    continue;

                auto const unsafe = [&](ObjectGuid const& guid)
                {
                    Creature* mob = ObjectAccessor::GetCreature(*bot, guid);
                    return mob && mob->IsAlive() && !TrashCcIncapacitated(mob, bot) &&
                           mob->GetExactDist(step) <=
                               mob->GetAggroRange(bot) + mob->m_CombatDistance + CONTACT_DISTANCE;
                };
                GuidVector const& nearby = context->GetValue<GuidVector>("possible targets no los")->Get();
                if (std::any_of(nearby.begin(), nearby.end(), unsafe))
                    continue;

                PathGenerator path(bot);
                if (path.CalculatePath(step.GetPositionX(), step.GetPositionY(), step.GetPositionZ(), false) &&
                    path.GetPathType() == PATHFIND_NORMAL &&
                    path.getPathLength() <= SMOOTH_PATH_STEP_SIZE + CONTACT_DISTANCE &&
                    MoveTo(bot->GetMapId(), step.GetPositionX(), step.GetPositionY(), step.GetPositionZ(), false, false,
                           false, false, MovementPriority::MOVEMENT_NORMAL))
                {
                    LOG_DEBUG("playerbots", "dungeon-run bot={} sidestep item={} target={} to=({:.2f},{:.2f},{:.2f})",
                              bot->GetName(), index, pullUnit->GetName(), step.GetPositionX(), step.GetPositionY(),
                              step.GetPositionZ());
                    WaitForReach(path.getPathLength());
                    break;
                }
            }
        }
        return true;
    }

    // Where the item is: the pack member, the object, or - an object not loaded yet - the route's position for it.
    Position const destination = target ? target->GetPosition()
                                 : object ? object->GetPosition()
                                          : Position(item->x, item->y, item->z);
    std::string const name = target ? target->GetName() : object ? object->GetName() : "object";
    float const distance = target ? bot->GetDistance(target) : bot->GetExactDist(destination);

    // Walk the skeleton up to the pack: the next node about STEP yd ahead, never past the pack itself.
    float const goal = std::min(progress + STEP, item->along);
    DungeonRouteNode const* next = nullptr;
    for (DungeonRouteNode const& node : route->nodes)
    {
        if (node.along < goal)
            continue;
        // A node straight above or below (a stair landing over the leader's head) projects onto the leader's own
        // floor and the move goes nowhere (run 1784 stood under node 937 for 8 minutes); aim past it.
        if (bot->GetExactDist2d(node.x, node.y) < 8.0f && std::fabs(node.z - bot->GetPositionZ()) > 4.0f &&
            node.along < item->along)
            continue;
        // A node high in the air over the leader's floor: the travel node of a boss that floats (Taldaram's at z 42,
        // 30 yd over his lowered platform) is not walked to - every move there was refused (Ahn'kahet, run 1989).
        if (bot->GetExactDist2d(node.x, node.y) < AIR_NODE_RANGE &&
            std::fabs(node.z - bot->GetPositionZ()) > AIR_NODE_HEIGHT && node.along < item->along)
            continue;
        next = &node;
        break;
    }
    // Past the last node before the pack, or the pack sits off the skeleton (a forge around a corner): walk to the
    // pack itself on the navmesh. MoveNear only picks points in sight and fails for a target behind a wall.
    // A node already inside pull range of the pack is walked at as the pack itself, so the stop short below holds:
    // node 630 lies 16 yd from Telestra's first mage-hunter group and the leader walked into it (run 1927).
    // A pack nearer than the next node is walked at too: the leader reached the Twilight hall by its pull spots, the
    // route behind it, and walked back and forth to the nodes under Taldaram's platform for half an hour while the
    // last Twilight Apostle stood 24 yd off (Ahn'kahet, run 2223).
    bool const toTarget = !next || next->along > item->along || bot->GetDistance(next->x, next->y, next->z) < 3.0f ||
                          (target && target->GetExactDist(next->x, next->y, next->z) < pullDistance) ||
                          (target && distance < NEAR_TARGET && distance < bot->GetDistance(next->x, next->y, next->z));
    // Give up on a pack (never a boss) the leader cannot get closer to while walking straight at it - an unreachable
    // ledge: 45 s of continuous walking without gaining 2 yd. Walking the route nodes does not count; a leader that
    // cannot follow the route is a route problem and the stall watchdog reports it (run 1784 skipped Skarvald).
    if (toTarget && !item->boss && ApproachTimedOut(index, distance))
    {
        // A wave's member out of reach from here: back to the hold point and on from there. The Violet Hold leader
        // walked into Ichoron's pool after a Portal Guardian on the ledge above, the move up was refused from the pool
        // and the guardians of every later wave were given up with the item; the portal never closed (run 2288). Back
        // to the wave item's own point (the middle of the room) and on from there.
        if (item->repeat)
        {
            _approachSinceMs = getMSTime();
            return MoveTo(bot->GetMapId(), item->x, item->y, item->z, false, false, false, false,
                          MovementPriority::MOVEMENT_NORMAL);
        }
        _pullAttempts[index] = MAX_PULL_ATTEMPTS;
        LOG_DEBUG("playerbots", "dungeon-run bot={} skip item={} along={:.0f} target={} - no closer than {:.0f} yd",
                  bot->GetName(), index, item->along, name, _approachBest);
        return false;
    }
    // Straight at a pack, stop short of it and pull on the next tick: walking at the pack member itself took the
    // leader from 36 yd to 15 yd of the mage hunters past Telestra within one tick, inside their aggro (run 1925).
    // Out of sight there, the next tick walks on at the member.
    Position approach = destination;
    // A wave's member whose stop short lay in a pool under its ledge: from the middle of the room, straight at it -
    // the path up the ramps is whole from there.
    bool const direct = item->repeat && target && _waveDirect.count(target->GetGUID());
    bool onPath = false;
    if (toTarget && target && distance > pullDistance && !direct)
    {
        float const angle = target->GetAngle(bot);
        // 20 yd, the aggro radius of a level 80 mob itself, for a stop on the straight line. A stop farther out on that
        // line was tried and taken back: from it the leader gave up Utgarde Pinnacle's pack 650 (3 of 10 runs) and
        // Utgarde Keep's pack 701 (2 of 8), walking to and fro 29-32 yd from a ghoul it could not see, neither ever
        // before in 25 runs (heroic-unified-2026-12-16 fix4, fix5).
        float const shortOf = pullDistance - PULL_APPROACH_MARGIN;
        float aggro = target->IsCreature() ? target->ToCreature()->GetAttackDistance(bot) : 0.0f;
        float x = target->GetPositionX() + shortOf * std::cos(angle);
        float y = target->GetPositionY() + shortOf * std::sin(angle);
        // Short of every member, not only the one walked at: a spread pack's steward stood 5 yd nearer the leader,
        // 15 yd from the stop, and pulled the pack before the leader did (run 1939).
        float deficit = 0.0f;
        std::vector<Position> members{ target->GetPosition() };
        if (Map* map = bot->GetMap())
            for (uint32 spawnId : item->spawnIds)
            {
                auto const bounds = map->GetCreatureBySpawnIdStore().equal_range(spawnId);
                // Not one that cannot be fought yet: the frozen Drakkari Colossus kept the stop at the leader's
                // own spot, and it stood there out of sight of the Living Mojo it was to pull (Gundrak, runs 2203,
                // 2205).
                for (auto itr = bounds.first; itr != bounds.second; ++itr)
                    if (itr->second && itr->second->IsAlive() && bot->IsValidAttackTarget(itr->second))
                    {
                        deficit = std::max(deficit, shortOf - itr->second->GetExactDist2d(x, y));
                        members.push_back(itr->second->GetPosition());
                        aggro = std::max(aggro, itr->second->GetAttackDistance(bot));
                    }
            }
        x += deficit * std::cos(angle);
        y += deficit * std::sin(angle);
        // The target's height, not a ground search: where the collision model has no floor (Ahn'kahet's ledges) the
        // search found the void under the map and the tank walked straight down through the ledge (run 1968). The
        // path search puts the point on the navmesh.
        approach.Relocate(x, y, target->GetPositionZ());
        // On the way the leader walks there, where that way is whole; the point on the straight line only without.
        // On that way the stop is outside what the pack comes for, with room for the party: the others come to rest
        // up to 4 yd nearer than the leader, and with it standing 19-24 yd off a member was seen before it in 108 of
        // 625 fights (Utgarde Pinnacle, 38 runs), from 24 yd on in 8 of 118. Never so far that the pull is out of
        // reach: the stop is a path point, up to a step of the path beyond the distance asked for.
        float const reach = pullDistance + bot->GetCombatReach() + target->GetCombatReach() - SMOOTH_PATH_STEP_SIZE;
        float const outside = std::max(shortOf, std::min(aggro + PULL_PARTY_SPREAD, reach));
        onPath = StopShortOnPath(bot, target, members, outside, STOP_LEVEL_DROP, approach);
        // On the pack's level: a stop over a hole puts the path's end on the floor below. The stop past Taldaram's
        // second ramp lay over the space under it; the navmesh took the tank down to z -23, from where no path
        // led back up, and the run stood still (Ahn'kahet, run 2050). Above it alike: a stop over the cave tunnel
        // before Amanitar took the tank along a ledge 20 yd over the beasts it was to pull (run 2073). Step towards
        // the pack until the path ends on its level.
        // Off the navmesh alike: the stop short of the first Soulguard pair of the Forge of Souls lay over the
        // chasm in the entrance hall, the path search gave a straight line to it, and the tank walked into the air
        // and fell 213 yd (run 2206). Inside a floor as well: the stop short of a Scourge Hulk in Svala's hall lay in
        // the floor of the walkway 18 yd over it, and the tank sank into it and fell to z -176 (Utgarde Pinnacle,
        // my-mac run 100192).
        bool onLevel = onPath;
        for (uint32 step = 0; !onLevel && step < STOP_LEVEL_TRIES; ++step)
        {
            PathGenerator path(bot);
            if (!path.CalculatePath(approach.GetPositionX(), approach.GetPositionY(), approach.GetPositionZ(), false) ||
                path.GetPath().empty())
            {
                onLevel = true;
                break;
            }
            bool const offNavmesh = path.GetPathType() & (PATHFIND_NOT_USING_PATH | PATHFIND_SHORTCUT);
            if (!offNavmesh && std::fabs(path.GetPath().back().z - target->GetPositionZ()) <= STOP_LEVEL_DROP)
            {
                onLevel = true;
                break;
            }
            approach.Relocate(approach.GetPositionX() - STOP_LEVEL_STEP * std::cos(angle),
                              approach.GetPositionY() - STOP_LEVEL_STEP * std::sin(angle), target->GetPositionZ());
        }
        // No stop on the pack's level within the tries: the pack itself is walked at, the path search finds the way
        // down (Utgarde Pinnacle, my-mac run 100192).
        if (!onLevel)
            approach.Relocate(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ());
        // Already at the stop and still out of reach: on at the member, as out of sight there.
        // A stop on the path has its own height, and under a winding ramp the leader passes below it.
        // Standing still under it is at it all the same: the move there was resolved to the floor below.
        bool const under = bot->GetExactDist2d(approach.GetPositionX(), approach.GetPositionY()) < STOP_REACHED;
        if (onPath ? bot->GetExactDist(approach) < STOP_REACHED || (under && bot->movespline->Finalized()) : under)
            approach = destination;
    }
    if (!toTarget && RejoinRoute(*route, *next, progress))
    {
        stopWalk();
        return true;
    }
    LastMovement const& lastMove = AI_VALUE(LastMovement&, "last movement");
    Position const wasGoing(lastMove.lastMoveToX, lastMove.lastMoveToY, lastMove.lastMoveToZ);
    bool moved = toTarget ? MoveTo(bot->GetMapId(), approach.GetPositionX(), approach.GetPositionY(),
                                   approach.GetPositionZ(), false, false, false, false,
                                   MovementPriority::MOVEMENT_NORMAL)
                          : MoveTo(bot->GetMapId(), next->x, next->y, next->z, false, false, false, false,
                                   MovementPriority::MOVEMENT_NORMAL);
    // The stop short refused, the member itself: a stop by a wandering Tunneling Ghoul in Utgarde Keep was refused
    // every tick and the leader stood ten minutes (run 2230).
    if (!moved && toTarget && target && approach.GetExactDist(destination) > 0.5f)
        moved = MoveTo(bot->GetMapId(), destination.GetPositionX(), destination.GetPositionY(),
                       destination.GetPositionZ(), false, false, false, false, MovementPriority::MOVEMENT_NORMAL);
    // A wave's member refused from where the leader stands (a pool below its ledge): back to the wave item's own
    // point (the middle of the room), from where the room's ways lead everywhere.
    if (!moved && item->repeat && target)
        _waveDirect.insert(target->GetGUID());
    if (!moved && item->repeat && bot->GetExactDist(item->x, item->y, item->z) > 5.0f)
        moved = MoveTo(bot->GetMapId(), item->x, item->y, item->z, false, false, false, false,
                       MovementPriority::MOVEMENT_NORMAL);
    // The node a step ahead refused, the nearest one ahead instead: up the ramp from Jedoga's room the path to the
    // node 36 yd on dived to a level 60 yd below and the leader stood at the ramp's middle ten minutes (Ahn'kahet,
    // run 2088); the node 18 yd on is reached straight up the ramp.
    if (!moved && !toTarget)
        for (DungeonRouteNode const& node : route->nodes)
        {
            if (node.along <= progress || node.along >= next->along)
                continue;
            if (bot->GetExactDist(node.x, node.y, node.z) < 3.0f)
                continue;
            moved = MoveTo(bot->GetMapId(), node.x, node.y, node.z, false, false, false, false,
                           MovementPriority::MOVEMENT_NORMAL);
            if (moved)
                next = &node;
            break;
        }
    // Nothing anywhere between the leader and the node ahead, and that node unwalkable: Taldaram's travel node at
    // z 42 stands 62 yd sideways of the Twilight hall, past AIR_NODE_RANGE, so it became the node ahead while the
    // leader stood 66 yd under it - every move to it refused, and the one-node-ahead fallback has no node at all
    // between 859 and 901 to try, so the leader stood still (Ahn'kahet, run 2401; the 826-947 yd stalls before it).
    if (!moved && !toTarget)
        if (DungeonRouteNode const* onFloor = MoveToFloorNodeAhead(*route, progress))
        {
            moved = true;
            next = onFloor;
        }
    // Every path refused, so walk a step straight towards where the route wants the leader and re-path from there:
    // a player under WASD always has this and never becomes unable to move, while a bot is left with the path search
    // alone. It is not only off the navmesh that this matters: on Taldaram's lowered platform the leader stands on a
    // navmesh island of its own, with the Twilight hall's floor on another, so a polygon is under it while every
    // move is still refused (runs 1981, 2401, 2402 - the 826-947 yd stalls).
    // Not while the last accepted move is still on its clock: then the moves above were not refused, the leader was
    // stopped short by something else. 135 of 139 straight steps in 22 Utgarde Pinnacle runs were that - the leader
    // short of mana, the drink stopping it to sit down and this step walking it on before it sat, tick after tick;
    // on a ramp the step straight at a pack overhead goes down the ramp (heroic-unified-2026-12-16 fix9).
    // A few ticks of that and the step is taken after all: an accepted move can also go nowhere (a path that ends
    // where it starts), and the drink sits down on the first tick it is let.
    bool const stopped = !moved && bot->movespline->Finalized();
    bool const onClock = stopped && IsWaitingForLastMove(MovementPriority::MOVEMENT_NORMAL);
    _stoppedOnClock = onClock ? _stoppedOnClock + 1 : 0;
    if (stopped && (!onClock || _stoppedOnClock > STOPPED_ON_CLOCK_TICKS))
    {
        moved = StepTowards(toTarget ? approach.GetPositionX() : next->x, toTarget ? approach.GetPositionY() : next->y);
        if (moved)
            LOG_DEBUG("playerbots", "dungeon-run bot={} straight step item={} to={} at=({:.1f},{:.1f},{:.1f}) "
                      "towards=({:.1f},{:.1f})", bot->GetName(), index, toTarget ? "target" : "node",
                      bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
                      toTarget ? approach.GetPositionX() : next->x, toTarget ? approach.GetPositionY() : next->y);
    }
    // Where the walk really goes, and unthrottled when that jumps while walking at the pack: the leader ran up and
    // down a ramp for 45 s under Utgarde Pinnacle's pack 650 with one line in ten seconds and no place in it.
    bool const turned = toTarget && moved && wasGoing.GetExactDist(lastMove.lastMoveToX, lastMove.lastMoveToY,
                                                                   lastMove.lastMoveToZ) > APPROACH_TURN;
    if (turned || TraceDue())
        LOG_DEBUG("playerbots", "dungeon-run bot={} approach item={} target={} dist={:.1f} los={} to={} moved={} "
                  "progress={:.0f} at=({:.1f},{:.1f},{:.1f}) going=({:.1f},{:.1f},{:.1f}){}{}", bot->GetName(), index,
                  name, distance, target ? bot->IsWithinLOSInMap(target) : true, toTarget ? "target" : "node", moved,
                  progress, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), lastMove.lastMoveToX,
                  lastMove.lastMoveToY, lastMove.lastMoveToZ, onPath ? " stop=path" : "", turned ? " turned" : "");
    return moved;
}

// Use an object on the route the way a client click does. The Nexus' containment spheres must be used after their
// bosses die before Keristrasza leaves her prison; bots never click objects on their own.
bool DungeonRunAdvanceAction::UseObject(DungeonRouteItem const& item, uint32 index, GameObject* object)
{
    uint32& attempts = _pullAttempts[index];
    if (++attempts > MAX_USE_ATTEMPTS)
    {
        attempts = MAX_PULL_ATTEMPTS;
        LOG_DEBUG("playerbots", "dungeon-run bot={} skip item={} along={:.0f} object={} - still usable after {} uses",
                  bot->GetName(), index, item.along, object->GetName(), MAX_USE_ATTEMPTS);
        return false;
    }
    LOG_DEBUG("playerbots", "dungeon-run bot={} use item={} along={:.0f} object={} attempt={}", bot->GetName(), index,
              item.along, object->GetName(), attempts);
    WorldPacket packet(CMSG_GAMEOBJ_USE);
    packet << object->GetGUID();
    bot->GetSession()->HandleGameObjectUseOpcode(packet);
    return true;
}

void DungeonRunAdvanceAction::StepOverDrop(DungeonRouteItem const& item)
{
    if (!bot->movespline->Finalized())
        return;
    if (bot->GetExactDist(item.rimX, item.rimY, item.rimZ) > DROP_AT_RIM)
        MoveTo(bot->GetMapId(), item.rimX, item.rimY, item.rimZ, false, false, false, false,
               MovementPriority::MOVEMENT_NORMAL);
    else
        // Jump, as a player does: a straight walk to the hole stopped at the web's edge for all five (run 1875).
        bot->GetMotionMaster()->MoveJump(item.x, item.y, item.z + DROP_JUMP_HEIGHT, DROP_JUMP_SPEED_XY,
                                         DROP_JUMP_SPEED_Z);
}

// Where a unit is along a walkway: 0 at its start, 1 at its end; and whether it stands on its line at its height,
// not in a pit under it, beside it or above it.
static constexpr float WALKWAY_ABOVE = 5.0f;
static float AlongWalkway(Unit const* unit, DungeonRouteItem const& item, float width, float below, bool& on)
{
    float const dx = item.x - item.fromX;
    float const dy = item.y - item.fromY;
    float const length = std::sqrt(dx * dx + dy * dy);
    if (length < 0.1f)
    {
        on = false;
        return 1.0f;
    }
    float const ux = unit->GetPositionX() - item.fromX;
    float const uy = unit->GetPositionY() - item.fromY;
    float const t = (ux * dx + uy * dy) / (length * length);
    float const side = std::fabs(ux * dy - uy * dx) / length;
    float const height = item.fromZ + std::clamp(t, 0.0f, 1.0f) * (item.z - item.fromZ);
    on = side <= width && unit->GetPositionZ() >= height - below && unit->GetPositionZ() <= height + WALKWAY_ABOVE;
    return t;
}

bool DungeonRunAdvanceAction::CrossOver(DungeonRouteItem const& item, uint32 index)
{
    // Not over after two minutes of crossing (a gap - a fight, a wait - starts the clock again): said in the log, as
    // the crossing yields every tick ahead of the route's own stall checks. Nothing is reset: members not over are
    // sent again every tick anyway, and a leader sent back to the start from the far end walks down into the channel.
    uint32 const now = getMSTime();
    if (_crossTry != index || getMSTimeDiff(_crossLastMs, now) > WAIT_GAP_MS)
    {
        _crossTry = index;
        _crossSinceMs = now;
        // After a gap (a fight on the walkway, a wipe) everyone gathers again before the next try.
        _crossGatheredItem = UINT32_MAX;
        _crossGatherSinceMs = now;
    }
    _crossLastMs = now;
    if (getMSTimeDiff(_crossSinceMs, now) > CROSS_TIMEOUT_MS)
    {
        LOG_DEBUG("playerbots", "dungeon-run bot={} cross item={} not over after {} s", bot->GetName(), index,
                  CROSS_TIMEOUT_MS / 1000);
        _crossSinceMs = now;
    }
    // To the start on the navmesh first, as the group follows; on the walkway already, over from there (a fight
    // drifted the group back onto Gundrak's keystone, gd g10 realm 8).
    if (_crossItem != index)
    {
        bool on = false;
        float const along = AlongWalkway(bot, item, CROSS_AT_START, CROSS_BELOW, on);
        if (bot->GetExactDist(item.fromX, item.fromY, item.fromZ) > CROSS_AT_START && !(on && along >= 0.0f &&
                                                                                         along < 1.0f))
        {
            MoveTo(bot->GetMapId(), item.fromX, item.fromY, item.fromZ, false, false, false, false,
                   MovementPriority::MOVEMENT_NORMAL);
            return false;
        }
        _crossItem = index;
        _crossGatherSinceMs = now;  // the wait for the others below counts from the leader's arrival
        LOG_DEBUG("playerbots", "dungeon-run bot={} cross item={} along={:.0f} to ({:.1f},{:.1f},{:.1f})",
                  bot->GetName(), index, item.along, item.x, item.y, item.z);
    }
    Group* group = bot->GetGroup();
    if (!group)
        return true;
    auto const crossing = [this](Player* member)
    {
        return member && member->IsAlive() && member->GetMapId() == bot->GetMapId() &&
               (member == bot || GET_PLAYERBOT_AI(member));
    };
    // Past the end at the walkway's height and near it: on the far side (not the entrance, past it as well).
    auto const isAcross = [&item](Player const* member, float along)
    {
        return member->GetExactDist(item.x, item.y, item.z) <= CROSS_ARRIVED ||
               (along >= 1.0f && member->GetPositionZ() >= item.z - CROSS_BELOW &&
                member->GetExactDist2d(item.x, item.y) <= GROUP_RANGE);
    };
    // Over together, as a party walks a bridge: nobody sets out until everyone alive stands at the start (or is on the
    // walkway or over it already). The leader used to set out at once; with two members still 10 yd behind on the
    // stairs, the rhino standing on Gundrak's keystone took the first one past it, the fight began with the group on
    // both banks and the rhino charged the shaman left on the near one, 45 yd from the tank (lv1 realm 3, dead).
    // CROSS_GATHER_MS at most, counted while the leader itself stands there: a member that cannot come does not hold
    // the others.
    if (_crossGatheredItem != index)
    {
        auto const ready = [&item, &isAcross](Player const* member)
        {
            bool on = false;
            float const along = AlongWalkway(member, item, CROSS_AT_START, CROSS_BELOW, on);
            return member->GetExactDist(item.fromX, item.fromY, item.fromZ) <= CROSS_AT_START ||
                   (on && along >= 0.0f) || isAcross(member, along);
        };
        if (!ready(bot))
            _crossGatherSinceMs = now;
        bool gathered = true;
        for (GroupReference* ref = group->GetFirstMember();
             ref && gathered && getMSTimeDiff(_crossGatherSinceMs, now) < CROSS_GATHER_MS; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (crossing(member))
                gathered = ready(member);
        }
        if (gathered)
        {
            _crossGatheredItem = index;
            LOG_DEBUG("playerbots", "dungeon-run bot={} cross item={} setting out after {} ms", bot->GetName(), index,
                      getMSTimeDiff(_crossGatherSinceMs, now));
        }
    }
    bool across = true;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!crossing(member))
            continue;
        bool on = false;
        float const along = AlongWalkway(member, item, CROSS_AT_START, CROSS_BELOW, on);
        if (isAcross(member, along))
            continue;
        across = false;
        // Mid-walk: let it finish; a new order every tick restarted it.
        if (!member->movespline->Finalized())
            continue;
        // Neither at the start nor on the walkway: to the start on the navmesh. In the controlled slot, so the
        // member's own follow movement does not replace it. One on the walkway goes on from where it stands: sent to
        // the start, its path began in the channel under it.
        if (member->GetExactDist(item.fromX, item.fromY, item.fromZ) > CROSS_AT_START &&
            !(on && along >= 0.0f && along < 1.0f))
        {
            member->GetMotionMaster()->MovePoint(0, item.fromX, item.fromY, item.fromZ, FORCED_MOVEMENT_NONE, 0.0f,
                                                 0.0f, true, true, MOTION_SLOT_CONTROLLED);
            continue;
        }
        if (_crossGatheredItem != index)
            continue;
        // At the start: straight over the walkway, as players walk it. A point move is pathfound whatever it is told,
        // and the navmesh's way went down into the channel under Gundrak's keystone, swam it and ended with a 10 yd
        // straight climb onto the far bank, where members stuck under it (gd g8 realm 5). A given path of three points
        // is walked as it is.
        Movement::PointsArray const path = {
            G3D::Vector3(member->GetPositionX(), member->GetPositionY(), member->GetPositionZ()),
            G3D::Vector3((member->GetPositionX() + item.x) / 2, (member->GetPositionY() + item.y) / 2,
                         (member->GetPositionZ() + item.z) / 2),
            G3D::Vector3(item.x, item.y, item.z)};
        MotionMaster* motion = member->GetMotionMaster();
        MovementGeneratorType const prior = motion->GetMotionSlotType(MOTION_SLOT_CONTROLLED);
        motion->MoveCharge(item.x, item.y, item.z, member->GetSpeed(MOVE_RUN), 0, &path);
        // A cast can delay the spline start. Only a newly accepted crossing replaces the old follow intent.
        if (prior == POINT_MOTION_TYPE || motion->GetMotionSlotType(MOTION_SLOT_CONTROLLED) != POINT_MOTION_TYPE)
            continue;

        if (PlayerbotAI* memberAI = GET_PLAYERBOT_AI(member))
        {
            LastMovement& move = memberAI->GetAiObjectContext()->GetValue<LastMovement&>("last movement")->Get();
            move.intent = MovementIntent::TACTICAL;
            move.issuer = "dungeon crossing";
        }
    }
    return across;
}

bool DungeonRunAdvanceAction::FlyOver(DungeonRouteItem const& item, uint32 index)
{
    uint32 const now = getMSTime();
    if (_flyItem != index)
    {
        _flyItem = index;
        _flySinceMs = now;
        _flyArrivedMs = 0;
        _flyWanted = true;
        LOG_DEBUG("playerbots", "dungeon-run bot={} fly item={} along={:.0f} to ({:.1f},{:.1f},{:.1f})",
                  bot->GetName(), index, item.along, item.x, item.y, item.z);
    }
    bool allUp = true, allThere = true, anyUp = false;
    if (Group* group = bot->GetGroup())
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (!member || member == bot || !member->IsAlive() || member->GetMapId() != bot->GetMapId() ||
                !GET_PLAYERBOT_AI(member))
                continue;
            Unit* mount = member->GetVehicleBase();
            anyUp = anyUp || mount;
            allUp = allUp && mount;
            allThere = allThere && (mount ? mount : member)->GetExactDist(item.x, item.y, item.z) <= FLY_GATHER;
        }
    Unit* mount = bot->GetVehicleBase();
    if (_flyWanted && bot->GetExactDist(item.x, item.y, item.z) > FLY_ARRIVED)
    {
        // Mounting is the dungeon strategy's (it sees WantsToFly); the others mount after the leader.
        if (!mount || (!allUp && getMSTimeDiff(_flySinceMs, now) < FLY_MOUNT_WAIT_MS))
            return false;
        // Straight through the air: MoveTo paths only for a mount that cannot fly.
        if (!mount->CanFly())
        {
            mount->SetCanFly(true);
            mount->SendMovementFlagUpdate();
        }
        MoveTo(bot->GetMapId(), item.x, item.y, item.z, false, false, false, false, MovementPriority::MOVEMENT_NORMAL);
        return false;
    }
    if (_flyWanted)
    {
        _flyWanted = false;
        _flyArrivedMs = now;
    }
    bool const late = getMSTimeDiff(_flyArrivedMs, now) >= FLY_GATHER_WAIT_MS;
    if (mount)
    {
        // Off first once the others are round: they get off after the leader (Landing()).
        if (!allThere && !late)
            return false;
        LOG_DEBUG("playerbots", "dungeon-run bot={} fly item={} landed, getting off (all there={})", bot->GetName(),
                  index, allThere);
        bot->ExitVehicle();
        return false;
    }
    if (anyUp && getMSTimeDiff(_flyArrivedMs, now) < 2 * FLY_GATHER_WAIT_MS)
        return false;
    LOG_DEBUG("playerbots", "dungeon-run bot={} fly item={} group down (still up={})", bot->GetName(), index, anyUp);
    return true;
}

// A member out of range that stands still with nothing hitting it is walked over to the leader. One whose combat
// flag outlives its fight stays in the combat engine, which has no follow, and the leader waited for it until the run
// stalled: Azjol-Nerub an_ncaoe realm 4, the priest 38 yd off and 13 yd up the ramp with a path of 58 yd to the
// tank, kept in combat by Hadronox fighting the door adds 70 yd away. The regrouping below skips any member in
// combat, so it never came for her either. Only on a whole navmesh path, and not a member sitting down to drink.
void DungeonRunAdvanceAction::FetchStillStragglers()
{
    static constexpr uint32 STILL_MS = 8000;
    static constexpr float STILL_MOVED = 1.0f;
    uint32 const now = getMSTime();
    for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == bot)
            continue;
        if (!member->IsInWorld() || member->GetMapId() != bot->GetMapId() || !member->IsAlive() ||
            !GET_PLAYERBOT_AI(member) || bot->GetDistance(member) <= GROUP_RANGE ||
            AttackersValue::IsUnderAttack(member) || member->IsSitState() || member->IsNonMeleeSpellCast(false))
        {
            _stillSince.erase(member->GetGUID());
            continue;
        }
        auto it = _stillSince.find(member->GetGUID());
        if (it == _stillSince.end() || it->second.first.GetExactDist(member) > STILL_MOVED)
        {
            _stillSince[member->GetGUID()] = {member->GetPosition(), now};
            continue;
        }
        if (getMSTimeDiff(it->second.second, now) < STILL_MS || !member->movespline->Finalized() ||
            member->GetMotionMaster()->GetMotionSlotType(MOTION_SLOT_CONTROLLED) != NULL_MOTION_TYPE)
            continue;
        it->second.second = now;  // judged again only after it has had time to walk
        PathGenerator path(member);
        path.CalculatePath(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        PathType const type = path.GetPathType();
        bool const whole = (type & PATHFIND_NORMAL) && !(type & (PATHFIND_INCOMPLETE | PATHFIND_NOPATH));
        LOG_DEBUG("playerbots", "dungeon-run bot={} fetching {} still {:.0f} yd away in_combat={} path_type={}{}",
                  bot->GetName(), member->GetName(), bot->GetDistance(member), member->IsInCombat(), uint32(type),
                  whole ? "" : " - no whole path, left");
        if (whole)
            member->GetMotionMaster()->MovePoint(0, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
                                                 FORCED_MOVEMENT_NONE, 0.0f, 0.0f, true, false,
                                                 MOTION_SLOT_CONTROLLED);
    }
}

bool DungeonRunAdvanceAction::PushOverDrop(DungeonRouteItem const& item)
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;
    bool above = false;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == bot || !member->IsAlive() || member->GetMapId() != bot->GetMapId() ||
            !GET_PLAYERBOT_AI(member))
            continue;
        if (member->GetPositionZ() < item.z - DROP_DEPTH)
        {
            // Caught on a web strand partway down, 2 yd off the line the others fell (run 1958: a member stood at
            // z 380 over the pool at 288 and the leader waited for it until the run stalled). Once the leader is
            // down, a member well above it over the hole steps sideways onto that line and falls the rest.
            bool const leaderDown = bot->GetPositionZ() < item.z - DROP_DEPTH;
            if (!leaderDown || member->GetPositionZ() < bot->GetPositionZ() + DROP_LEDGE_HEIGHT ||
                member->GetExactDist2d(item.x, item.y) > DROP_LEDGE_RADIUS)
                continue;
            above = true;
            if (member->movespline->Finalized())
                member->GetMotionMaster()->MoveJump(item.x, item.y, member->GetPositionZ() + 1.0f, DROP_JUMP_SPEED_XY,
                                                    DROP_JUMP_SPEED_Z);
            continue;
        }
        // Still above: it goes over by itself once the leader is down (PlayerbotAI::UpdateRouteDrop). Sent over
        // from here, its own follow replaced the walk or the fall.
        above = true;
    }
    if (above && TraceDue())
        LOG_DEBUG("playerbots", "dungeon-run bot={} bringing the group down the hole at ({:.1f},{:.1f})",
                  bot->GetName(), item.x, item.y);
    return above;
}

bool DungeonRunAdvanceAction::PendingObject(DungeonRouteItem const& item, GameObject*& object) const
{
    object = nullptr;
    // Beyond this the object's grid may not be loaded: walk there and judge it on arrival.
    if (bot->GetExactDist(item.x, item.y, item.z) > OBJECT_SIGHT)
        return true;
    std::list<GameObject*> objects;
    bot->GetGameObjectListWithEntryInGrid(objects, item.objectEntries, OBJECT_SIGHT + 20.0f);
    for (GameObject* candidate : objects)
    {
        if (candidate->GetExactDist(item.x, item.y, item.z) > 10.0f || !candidate->isSpawned())
            continue;
        // Not selectable: its condition is unmet (a sphere whose boss lives, when that boss was skipped) - pass on.
        // Activated: already used.
        if (!candidate->HasGameObjectFlag(GO_FLAG_NOT_SELECTABLE) && candidate->GetGoState() == GO_STATE_READY)
        {
            object = candidate;
            return true;
        }
    }
    return false;
}

// Pull the way the "pull" strategy does it on a chat command: a ranged pull, then back to the pull position so the
// pack comes to the group. The pull position is the route node PULL_BACK yd behind, away from the packs ahead: a
// melee pull where the leader stood brought the neighbouring forge packs along (run 1787, six elites, wipe).
bool DungeonRunAdvanceAction::Pull(DungeonRoute const& route, DungeonRouteItem const& item, Unit* target,
                                   float progress)
{
    // No pull after all: the others come again. stay=1 keeps them at the hold, where the pull ends: following the
    // tank to Pit of Saron's first-ambush spot, the shaman, rogue and mage were left there as it walked back, the
    // nearest to the Ymirjar coming down (pos_drk2 realm 2, shaman dead).
    auto const attackHere = [&]
    {
        if (!item.stay)
            ReleaseGroup();
        return Attack(target);
    };
    PullStrategy* strategy = PullStrategy::Get(botAI);
    // A target already fighting is never pulled (PullAction gives up on it) and the pull stays pending, its multiplier
    // holding every other tank action: Urom's phantasms killed the healer next to the tank in 3 s (oc_eregos8 realm 1).
    if (!strategy || strategy->HasPullStarted() || target->IsInCombat() || !strategy->CanDoPullAction(target))
        return attackHere();
    // Already at the tank and not fighting: there is nothing to pull it to. Cyanigosa lands on the Violet Hold centre
    // where the group waits; the pull ended at once as arrived, she never aggroes on sight, and both stood there until
    // the run was called off (home-mbp run 100284, realms 4 and 7).
    if (!target->IsInCombat() && bot->IsWithinMeleeRange(target))
        return attackHere();
    if (BossFoughtWhereItStands(item, target))
        return attackHere();

    // Only a node on the leader's floor: below a drop the nodes behind are 360 yd up, and a pull back to one sent
    // the tank down a path ending at z 0, through the level (run 1878).
    DungeonRouteNode const* back = nullptr;
    for (DungeonRouteNode const& node : route.nodes)
    {
        if (node.along > progress - PULL_BACK)
            break;
        if (std::fabs(node.z - bot->GetPositionZ()) <= 10.0f)
            back = &node;
    }
    PositionMap& positions = AI_VALUE(PositionMap&, "position");
    PositionInfo pullPosition = positions["pull"];
    // A pack with a hold point is fought there, as players do: Krik'thir's watchers are pulled back up the entrance
    // ramp, round the corner, so the casters have to come into melee and the groups he sends arrive one at a time.
    // Ahead of the group, as a tank stands: fought on the hold, the pack stood on the healer and went for him with a
    // 110% threshold and no step to taunt in (Oculus pack 793, oc_full8e realm 8).
    if (item.fight)
        pullPosition.Set(item.fightX, item.fightY, item.fightZ, bot->GetMapId());
    else if (item.hold)
        pullPosition.Set(item.holdX, item.holdY, item.holdZ, bot->GetMapId());
    else if (back)
        pullPosition.Set(back->x, back->y, back->z, bot->GetMapId());
    else
        pullPosition.Set(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId());
    positions["pull"] = pullPosition;
    // The others wait where the pack is brought, as a party does, until the pull is over (the pull multiplier keeps
    // the release off till then). Following, they came up to where the tank shot from and were in the pack's way as
    // it ran back: Utgarde Keep's priest ran on to where the tank had stood, into the three chasing it (q4 realm 2,
    // dead), and Drak'Tharon's shaman left the hold for the doorway the pack came through (p2 realm 6, dead). A fight
    // point is set ahead of the group on purpose: those items stay as they were, and so does stay=1.
    // Not to a pull position the tank itself does not go back to (PULL_BACK_MAX_DISTANCE): kept at a hold point 60 yd
    // off, the group stood there while the patrol the leader had pulled killed it alone (Ahn'kahet, run 1974), and
    // behind a ramp the node 20 yd back on the leader's floor can be 90 yd away (Utgarde Pinnacle pack 650).
    if (!item.stay && (item.fight || bot->GetDistance(pullPosition.x, pullPosition.y, pullPosition.z) >
                                         PULL_BACK_MAX_DISTANCE))
        ReleaseGroup();
    else if (!item.stay)
    {
        HoldGroupAt(pullPosition.x, pullPosition.y, pullPosition.z);
        _heldForPull = true;
    }

    strategy->RequestPull(target);
    context->GetValue<Unit*>("current target")->Set(target);
    botAI->ChangeEngine(BOT_STATE_COMBAT);
    botAI->SetNextCheckDelay(sPlayerbotAIConfig.ReactDelay);
    return true;
}

// Crowd control before the pull, the leader's side of the chain the test harness used to run (AttemptRunner
// CcPullGateReady): pin "pull target" on the pack - the trash-cc strategy of the dungeon marks it and the mage,
// shaman and rogue cast on their icons - then open when every crowd-control icon is held, when something loose in
// the pack is already fighting, or when the wait runs out. Two elite packs pulled together wiped the group on
// Utgarde Keep's upper floor (run 1798).
bool DungeonRunAdvanceAction::CcGateOpen(DungeonRouteItem const& item, Unit* nearest, bool& nearestDeferred)
{
    // The trash-cc chain sees the pack as what stands within 15 yd of the pinned unit; pin the member nearest the
    // pack's centre, not the one nearest the leader, or a spread pack (four elites over 18 yd) never counts as one.
    // This is the pack anchor, not the pull strategy's target; the ranged pull selects a loose member separately.
    Unit* target = nearest;
    float best = nearest->GetExactDist(item.x, item.y, item.z);
    if (Map* map = bot->GetMap())
        for (uint32 spawnId : item.spawnIds)
        {
            auto const bounds = map->GetCreatureBySpawnIdStore().equal_range(spawnId);
            for (auto itr = bounds.first; itr != bounds.second; ++itr)
            {
                Creature* creature = itr->second;
                if (!creature || !creature->IsAlive() || !bot->IsValidAttackTarget(creature))
                    continue;
                float const distance = creature->GetExactDist(item.x, item.y, item.z);
                if (distance < best)
                {
                    best = distance;
                    target = creature;
                }
            }
        }
    std::vector<Creature*> const pack = TrashCcCollectPack(botAI, bot, target);
    if (pack.empty())
    {
        // Who the leader could count: the pack is built from "possible targets", which needs sight from the leader.
        uint32 inSight = 0;
        uint32 anySight = 0;
        for (ObjectGuid const& guid : context->GetValue<GuidVector>("possible targets")->Get())
            if (Unit* unit = botAI->GetUnit(guid))
                if (unit != target && unit->GetDistance(target) <= 15.0f)
                    ++inSight;
        for (ObjectGuid const& guid : context->GetValue<GuidVector>("possible targets no los")->Get())
            if (Unit* unit = botAI->GetUnit(guid))
                if (unit != target && unit->GetDistance(target) <= 15.0f)
                    ++anySight;
        LOG_DEBUG("playerbots", "dungeon-run bot={} cc gate skipped: fewer than three around {} leader=({:.1f},{:.1f},"
                  "{:.1f}) near_in_sight={} near_any={}", bot->GetName(), target->GetName(), bot->GetPositionX(),
                  bot->GetPositionY(), bot->GetPositionZ(), inSight, anySight);
        return true;  // fewer than three: nothing to control
    }

    uint32 const now = getMSTime();
    // 只换 item 才重置等待计时（2026-10-11）：目标在同一个包里来回翻时也重置的话，`waited` 永远归零，
    // `no_plan`/`timeout` 两条都到不了，领队在集合点站到 8 分钟判据收尾。钉住的目标仍然每 tick 更新。
    if (_ccGateAlong != item.along)
    {
        _ccGateAlong = item.along;
        _ccGateSinceMs = now;
    }
    if (_ccGateTarget != target->GetGUID())
    {
        _ccGateTarget = target->GetGUID();
        context->GetValue<ObjectGuid>("pull target")->Set(target->GetGUID());
        return false;
    }

    uint32 icons = 0;
    uint32 held = 0;
    // A caster's control that cannot be landed from where the caster stands is not waited for: casters do not walk for
    // a control, so the wait ran its full 25 s. The icon stays, and the control goes out once the target comes into
    // reach. Hex is a 20 yd spell dealt at up to 30 (293 of its 356 attempts failed out of range), and icons are dealt
    // while the caster is still walking to the gathering point: all 11 gate timeouts of six Utgarde Keep runs had such
    // an icon or a sap with no way in (heroic-unified-2026-12-16 fix12). The rogue walks to its own.
    uint32 unreachable = 0;
    uint32 deferred = 0;
    for (uint8 icon : TRASH_CC_ICONS)
        if (Unit* unit = TrashCcIconUnit(botAI, icon))
        {
            if (icon != TRASH_CC_ICON_CROSS && std::find(pack.begin(), pack.end(), unit->ToCreature()) == pack.end())
                continue;
            if (TrashCcIncapacitated(unit, bot))
            {
                ++icons;
                ++held;
                continue;
            }
            TrashCcRole const* role = icon == TRASH_CC_ICON_CROSS ? nullptr : TrashCcRoleForIcon(icon);
            Player* caster = role ? TrashCcFindCaster(bot, *role) : nullptr;
            // Do not wait for a spell that WaitForTankPull holds until combat. Still wait for Sap.
            PlayerbotAI* casterAI = caster ? GET_PLAYERBOT_AI(caster) : nullptr;
            if (icon != TRASH_CC_ICON_CROSS && !unit->IsInCombat() &&
                ((bot->GetGroup() && bot->GetGroup()->IsLeader(bot->GetGUID())) ||
                 (casterAI && casterAI->GetMaster() == bot)))
            {
                ++deferred;
                if (unit == nearest && casterAI && !caster->IsNonMeleeSpellCast(false))
                    nearestDeferred = true;
            }
            else if (caster && !caster->IsNonMeleeSpellCast(false) && !TrashCcCasterReaches(caster, *role, unit))
                ++unreachable;
            else
                ++icons;
        }
    bool engaged = false;
    for (Creature* creature : pack)
        if (creature->IsAlive() && creature->IsInCombat() && !TrashCcIncapacitated(creature, bot))
            engaged = true;

    uint32 const waited = getMSTimeDiff(_ccGateSinceMs, now);
    char const* reason = nullptr;
    if (deferred && held == icons)
        reason = "tank_first";
    else if (icons && held == icons)
        reason = "cc_ready";
    else if (engaged)
        reason = "pack_engaged";
    else if (!icons && waited >= CC_NO_PLAN_MS)
        reason = "no_plan";
    else if (waited >= CC_WAIT_MS)
        reason = "timeout";
    if (!reason)
        return false;
    LOG_DEBUG("playerbots",
              "dungeon-run bot={} cc gate open: {} icons={} held={} waited={}ms unreachable={} deferred={}",
              bot->GetName(), reason, icons, held, waited, unreachable, deferred);
    return true;
}

bool DungeonRunAdvanceAction::ApproachTimedOut(uint32 index, float distance)
{
    // Only continuous walking counts: a fight or a rest in between starts the clock again.
    uint32 const now = getMSTime();
    bool const resumed = getMSTimeDiff(_lastApproachTickMs, now) > 5000;
    _lastApproachTickMs = now;
    if (resumed || index != _approachItem || distance < _approachBest - 2.0f)
    {
        _approachItem = index;
        _approachBest = distance;
        _approachSinceMs = now;
        return false;
    }
    return getMSTimeDiff(_approachSinceMs, now) >= APPROACH_TIMEOUT_MS;
}

// Variant G: present, never called. Only the class layout it forces is under test - if the server still goes down
// with this and nothing else, adding members to this class is what breaks it, not any behaviour in them.
bool DungeonRunAdvanceAction::MemberHeldNotFighting(Player* member) const
{
    uint32 const now = getMSTime();
    uint32 const pct = member->GetHealthPct();
    // A fall in health starts the watch again, and so does healing it back up: a member whose health moves is in a
    // fight, however slowly it goes. Only one that stays where it is has nothing hitting it that matters.
    if (member->GetGUID() != _heldWatched || pct + 5 < _heldWatchedPct || pct > _heldWatchedPct + 5)
    {
        _heldWatched = member->GetGUID();
        _heldWatchedPct = pct;
        _heldWatchedSinceMs = now;
        _heldLogged = false;
        return false;
    }
    // Nothing is exchanging damage at all: the member's health has not moved, and neither has any attacker's. A real
    // fight takes health off one side or the other - a member kept at full health behind a shield or under a healer
    // is fighting, not held, and leaving it behind pulled the next pack onto the group (two early wipes in a row:
    // Ahn'kahet, runs 2405/2405 in the H arm, 290 s and 512 s, deaths at the Deep Crawler packs).
    for (Unit* attacker : member->getAttackers())
        if (attacker && attacker->IsAlive() && attacker->GetHealthPct() < 99)
        {
            _heldLogged = false;
            return false;
        }
    if (getMSTimeDiff(_heldWatchedSinceMs, now) < MEMBER_HELD_WAIT_MS)
    {
        _heldLogged = false;
        return false;
    }
    // Said once per member watched: a run that goes on proves nothing on its own, this line proves the rule fired.
    if (!_heldLogged)
    {
        _heldLogged = true;
        LOG_DEBUG("playerbots", "dungeon-run bot={} walking on, {} held in combat at {}% for {}ms", bot->GetName(),
                  member->GetName(), pct, getMSTimeDiff(_heldWatchedSinceMs, now));
    }
    return true;
}

bool DungeonRunAdvanceAction::StuckWithoutProgress(uint32 index, float progress, DungeonRouteItem const& item)
{
    uint32 const now = getMSTime();
    // Clearing a held pack one pull at a time does not advance the route (HoL 700). Count only confirmed
    // deaths, never an unloaded spawn. A respawn cannot earn another window for the same count.
    uint32 dead = 0;
    if (item.hold && item.stay && !item.repeat && !item.boss && item.summonEntries.empty() && item.spawnIds.size() > 1)
        if (Map* map = bot->GetMap())
            for (uint32 spawnId : item.spawnIds)
            {
                auto const bounds = map->GetCreatureBySpawnIdStore().equal_range(spawnId);
                if (bounds.first != bounds.second && std::all_of(bounds.first, bounds.second, [](auto const& pair)
                                                                 { return pair.second && !pair.second->IsAlive(); }))
                    ++dead;
            }

    if (index != _stuckItem)
        _stuckDead = dead;
    else if (dead > _stuckDead)
    {
        _stuckDead = dead;
        if (_stuckSinceMs)
        {
            LOG_DEBUG("playerbots", "dungeon-run bot={} item={} dead={} after {}ms, restarting progress timer",
                      bot->GetName(), index, dead, getMSTimeDiff(_stuckSinceMs, now));
            _stuckSinceMs = now;
        }
    }
    if (!_stuckSinceMs || index != _stuckItem || progress > _stuckProgress + 1.0f)
    {
        if (index != _stuckItem)
            _stuckWindows = 0;
        _stuckItem = index;
        _stuckProgress = progress;
        _stuckSinceMs = now;
        return false;
    }
    if (getMSTimeDiff(_stuckSinceMs, now) < STUCK_PROGRESS_MS)
        return false;
    _stuckSinceMs = now;
    return true;
}

bool DungeonRunAdvanceAction::TraceDue()
{
    uint32 const now = getMSTime();
    if (getMSTimeDiff(_lastTraceMs, now) < WAIT_LOG_INTERVAL_MS)
        return false;
    _lastTraceMs = now;
    return true;
}

// A step straight towards (x, y) and re-path from there. A player under WASD moves like this and so never becomes
// unable to move; a bot is left with the path search alone, and where no path starts the leader used to stand until
// the run timed out. MovementAction::StepTowardsNavmesh() does the same from inside MoveTo and with more care (its
// reverse path across a cut-off navmesh patch, a nearer polygon at the bot's height), but it is guarded by how far
// and how far down that patch may be - left on Taldaram's platform the hold point and the way down to the Twilight
// hall are both past those guards, so MoveTo returns false there and nothing else stepped (runs 2401, 2402). This is
// the last resort behind it: one step, onto ground within a few yards of the leader's own height, and re-path.
bool DungeonRunAdvanceAction::StepTowards(float x, float y)
{
    float const distance = bot->GetExactDist2d(x, y);
    float const step = std::min(STRAIGHT_STEP, distance);
    if (step < 0.5f)
        return false;
    float const angle = bot->GetAngle(x, y);
    float const stepX = bot->GetPositionX() + step * std::cos(angle);
    float const stepY = bot->GetPositionY() + step * std::sin(angle);
    float const ground =
        bot->GetMap()->GetHeight(bot->GetPhaseMask(), stepX, stepY, bot->GetPositionZ() + 2.0f, true, 6.0f);
    if (ground <= INVALID_HEIGHT || std::fabs(ground - bot->GetPositionZ()) >= 4.0f)
        return false;
    bot->GetMotionMaster()->MovePoint(0, stepX, stepY, ground, FORCED_MOVEMENT_NONE, 0.0f, 0.0f, false, true);
    return true;
}

// Every move the route asked for was refused: walk at the nearest node ahead that lies on the leader's own floor.
// Taldaram's death lowers his platform and the leader ends up 44 yd from the Twilight hall's hold point and 28 yd
// above it, with every move straight there refused (Ahn'kahet, runs 2401, 2402: the same room stands 55 yd from the
// ledge the route's descent starts at, node 931). The route's own nodes are the way on - that descent ends at the
// pack's hold point itself - so walking them beats standing still. Null when no node qualifies or its move was
// refused as well; the refusal is logged on the normal trace.
DungeonRouteNode const* DungeonRunAdvanceAction::MoveToFloorNodeAhead(DungeonRoute const& route, float progress)
{
    DungeonRouteNode const* onFloor = nullptr;
    float bestDistance = NODE_AHEAD_RANGE;
    for (DungeonRouteNode const& node : route.nodes)
    {
        if (node.along <= progress || std::fabs(node.z - bot->GetPositionZ()) > NODE_AHEAD_FLOOR)
            continue;
        float const distance = bot->GetExactDist(node.x, node.y, node.z);
        if (distance < STOP_REACHED || distance >= bestDistance)
            continue;
        onFloor = &node;
        bestDistance = distance;
    }
    if (!onFloor)
        return nullptr;
    bool moved = MoveTo(bot->GetMapId(), onFloor->x, onFloor->y, onFloor->z, false, false, false, false,
                        MovementPriority::MOVEMENT_NORMAL);
    // The node's own move refused as well (its polygon on another island): step towards it and re-path from there.
    if (!moved && bot->movespline->Finalized())
        moved = StepTowards(onFloor->x, onFloor->y);
    if (!moved)
        return nullptr;
    if (TraceDue())
        LOG_DEBUG("playerbots", "dungeon-run bot={} every move refused, on at the floor node along={:.0f} "
                  "({:.1f} yd) progress={:.0f}", bot->GetName(), onFloor->along, bestDistance, progress);
    return onFloor;
}

// Fought back down off the stretch the progress stands on: take the route up again at the node behind it the leader
// stands by. Mobs came down Utgarde Keep's stairs, the tank met them at the foot with its progress at the landing, and
// the path to the node past the landing ended straight under it, a floor below: the leader walked to and fro there
// until the run was called off (heroic-unified-2026-12-16 hpass971 realm 6). A player walks back up the stairs.
bool DungeonRunAdvanceAction::RejoinRoute(DungeonRoute const& route, DungeonRouteNode const& next, float progress)
{
    DungeonRouteNode const* at = nullptr;
    DungeonRouteNode const* back = nullptr;
    float bestDistance = START_NODE_RANGE;
    for (DungeonRouteNode const& node : route.nodes)
    {
        if (node.along > progress)
            break;
        at = &node;
        float const distance = bot->GetExactDist(node.x, node.y, node.z);
        if (node.along < progress - PROGRESS_WINDOW || distance >= bestDistance ||
            std::fabs(node.z - bot->GetPositionZ()) > NODE_AHEAD_FLOOR)
            continue;
        back = &node;
        bestDistance = distance;
    }
    // Within NODE_REACHED of the progress node UpdateProgress would put the progress straight back.
    if (!at || !back || std::fabs(at->z - bot->GetPositionZ()) <= NODE_AHEAD_FLOOR ||
        bot->GetDistance(at->x, at->y, at->z) < NODE_REACHED)
        return false;
    PathGenerator path(bot);
    if (!path.CalculatePath(next.x, next.y, next.z, false) || path.GetPath().empty() ||
        next.z - path.GetPath().back().z <= STOP_LEVEL_DROP)
        return false;
    SET_AI_VALUE(float, "dungeon run progress", back->along);
    LOG_DEBUG("playerbots", "dungeon-run bot={} rejoins the route at along={:.0f} progress={:.0f} at=({:.1f},{:.1f},"
              "{:.1f}): the path to ({:.1f},{:.1f},{:.1f}) ends at z {:.1f}", bot->GetName(), back->along, progress,
              bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), next.x, next.y, next.z,
              path.GetPath().back().z);
    return true;
}

float DungeonRunAdvanceAction::StartAlong(DungeonRoute const& route) const
{
    DungeonRouteNode const* best = nullptr;
    float bestDistance = START_NODE_RANGE;
    for (DungeonRouteNode const& node : route.nodes)
    {
        if (std::fabs(node.z - bot->GetPositionZ()) > 8.0f)
            continue;
        float const distance = bot->GetDistance(node.x, node.y, node.z);
        if (distance < bestDistance)
        {
            best = &node;
            bestDistance = distance;
        }
    }
    // At the entrance the route starts as usual.
    return best && best->along > START_AT_ENTRANCE ? best->along : 0.0f;
}

void DungeonRunAdvanceAction::UpdateProgress(DungeonRoute const& route)
{
    float progress = AI_VALUE(float, "dungeon run progress");
    // Only look near the current progress so a node on another floor straight above or below never counts.
    DungeonRouteNode const* best = nullptr;
    float const bestDistance = NODE_REACHED;
    for (DungeonRouteNode const& node : route.nodes)
    {
        // 100 yd ahead, past a node in the air the leader never reaches (Taldaram's at 901 between 859 and 931: with
        // 60 yd the progress stuck at 859 while the leader walked on, run 1992). Riding that platform down into the
        // Twilight hall jumps some 280 yd of route at once and no window covers that, so the progress stays at 859
        // for the rest of the run (run 2401): the stall watchdog therefore has to keep counting the tank's own
        // movement as progress, or a group that walks on is aborted.
        bool const inWindow = node.along >= progress - 20.0f && node.along <= progress + PROGRESS_WINDOW;
        float const distance = bot->GetDistance(node.x, node.y, node.z);
        // Beyond the window but on the leader's own floor and under its feet: riding Taldaram's platform down carries
        // the leader 280 yd along the route in one move and no window covers that, so the progress stayed at 859 for
        // the rest of the run (runs 2401, 2402). Re-anchor to what the leader stands on.
        if (!inWindow && (distance >= bestDistance || std::fabs(node.z - bot->GetPositionZ()) > NODE_AHEAD_FLOOR))
            continue;
        // Never past the open item, though: a route's last stretch can pass by its start - Halls of Stone's way to
        // Sjonnir runs beside the entrance hall, the Nexus' end beside its start - and standing on those nodes put the
        // progress at 2121 (2514) within minutes, so the leader walked no skeleton node for the rest of the run; after
        // Krystallus it pathed 172 yd straight at the next pack and fell into the chasm (hos-1208d realm 5). A leader
        // that rides past items (Taldaram's platform) lands before the next open one, which this lets through.
        if (!inWindow && _openAlong > 0.0f && node.along > _openAlong + PROGRESS_WINDOW)
            continue;
        // The farthest along of the nodes the leader stands on, not the nearest: past Jedoga the recorded path loops
        // in place, a dozen nodes from 2017 to 2242 within 10 yd, and the nearest kept the progress at 2017 while
        // the next one ahead could not be walked to (Ahn'kahet, run 1996).
        if (distance < bestDistance && (!best || node.along > best->along))
            best = &node;
    }
    if (best && best->along > progress)
        SET_AI_VALUE(float, "dungeon run progress", best->along);
}

// An escort is not waited for out of sight: Arthas, running to the Town Hall after Salramm, was caught 150 yd short of
// it by a Risen Zombie that had respawned on his path, and the leader at the Town Hall, seeing no Arthas within 80 yd,
// waited there until the run was stopped (Culling, cos-1208b realms 1, 3, 5 and 7).
Creature* DungeonRunAdvanceAction::GossipNpc(DungeonRouteItem const& item)
{
    if (Creature* npc = bot->FindNearestCreature(item.gossipEntry, SUMMON_SIGHT))
    {
        if (item.until)
            _escortGuid = npc->GetGUID();
        return npc;
    }
    if (!item.until || !_escortGuid)
        return nullptr;
    Creature* npc = ObjectAccessor::GetCreature(*bot, _escortGuid);
    return npc && npc->IsAlive() && npc->GetEntry() == item.gossipEntry ? npc : nullptr;
}

bool DungeonRunAdvanceAction::GroupReady(std::string& reason, Player*& dead, Player*& fighting) const
{
    Group* group = bot->GetGroup();
    if (!group)
        return true;

    // In a pass stretch only the dead and the far behind are waited for: a member fighting what keeps respawning
    // there, or sitting down to drink, would hold the group in it for good.
    DungeonRoute const* route = DungeonRouteMgr::instance().Get(bot->GetMapId());
    DungeonRoutePass const* pass = route ? route->PassAt(AI_VALUE(float, "dungeon run progress")) : nullptr;

    // The dead are not waited for while an encounter is in progress: nobody can resurrect them then (Spell::CheckCast,
    // SPELL_FAILED_TARGET_CANNOT_BE_RESURRECTED). Cyanigosa sat on the Violet Hold's hold point, in progress and out of
    // combat, while the group stood by the mage's body for 325 s (vh-wave-2026-12-07 vh_standoff realm 4).
    InstanceScript* instance = bot->GetInstanceScript();
    bool const encounterInProgress = instance && instance->IsEncounterInProgress();
    bool reasonUrgent = false;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        std::string why;
        if (!member || !member->IsInWorld() || member->GetMapId() != bot->GetMapId())
            continue;
        if (!member->IsAlive() && encounterInProgress)
            continue;
        if (pass && member->IsAlive())
        {
            if (member != bot && bot->GetDistance(member) > GROUP_RANGE)
            {
                // One left behind under attack is fought for, not waited for: neither fetching nor backtracking takes a
                // member in combat, so "yd away" held the leader 43 yd off for 45 s while Slags (immune to nature) beat
                // the elemental shaman to death (Halls of Lightning, hol_final realm 5). As "in combat" the leader
                // walks over below and the tank takes them.
                if (member->IsInCombat() && AttackersValue::IsUnderAttack(member))
                {
                    reason = Acore::StringFormat("{} in combat {:.0f} yd away", member->GetName(),
                                                 bot->GetDistance(member));
                    fighting = member;
                    return false;
                }
                reason = Acore::StringFormat("{} {:.0f} yd away", member->GetName(), bot->GetDistance(member));
                return false;
            }
            if (!member->IsInCombat() || OnlyPassAttackers(*pass, member))
                continue;
        }
        // "In combat" only counts while something actually attacks the member: a combat flag that lingers with no
        // attacker kept the leader waiting for five minutes on Utgarde Keep's stairs (run 1806).
        if (!member->IsAlive() || (member->IsInCombat() && AttackersValue::IsUnderAttack(member)))
        {
            if (member->IsAlive() && MemberHeldNotFighting(member))
                continue;  // held, not fighting (see MemberHeldNotFighting): walked past, not waited for
            why = Acore::StringFormat("{} {}", member->GetName(), member->IsAlive() ? "in combat" : "dead");
            // The one out of the leader's reach first: it is walked to below, and one beside the leader needs no
            // walk. A skirmisher chased the mage 48 yd off and a floor below the leader, out of its sight, while
            // the shaman beside it was the one named, and the mage died alone (Azjol-Nerub, an_slip2 realm 5).
            auto const outOfReach = [this](Player* p)
            { return p != bot && (bot->GetDistance(p) > 10.0f || !bot->IsWithinLOSInMap(p)); };
            if (!member->IsAlive())
                dead = dead ? dead : member;
            else if (!fighting || (outOfReach(member) && !outOfReach(fighting)))
                fighting = member;
        }
        // Require the standing interrupt flag so passive MP5 buffs cannot hold the group.
        else if (member->IsSitState() && (member->GetInterruptMask() & AURA_INTERRUPT_FLAG_NOT_SEATED) &&
                 (member->HasAuraType(SPELL_AURA_MOD_POWER_REGEN) || member->HasAuraType(SPELL_AURA_MOD_REGEN)))
            why = Acore::StringFormat("{} eating or drinking", member->GetName());
        // On its way over to eat or drink beside the tank: above READY_MANA_PCT nothing else here holds the leader,
        // who walked on and had it follow all the way instead of drinking.
        else if (member != bot && GET_PLAYERBOT_AI(member) && GET_PLAYERBOT_AI(member)->CallingRest())
            why = Acore::StringFormat("{} coming over to drink", member->GetName());
        else if (member != bot && _held.count(member->GetGUID()))
        {
            // Waiting at the hold point while the leader pulls: ready there, however far the leader stands.
            if (member->GetExactDist(_holdX, _holdY, _holdZ) > GROUP_RANGE)
            {
                why = Acore::StringFormat("{} {:.0f} yd from the hold point", member->GetName(),
                                          member->GetExactDist(_holdX, _holdY, _holdZ));
                // Sent there again: a reset after a fight cleared its stay, and with the group not ready the hold
                // was never set again - the shaman stood 40 yd off it in the first hall ten minutes (Ahn'kahet,
                // run 2107), and 56 yd off after a death (Drak'Tharon Keep, my-mac run100075).
                if (PlayerbotAI* memberAI = GET_PLAYERBOT_AI(member))
                {
                    if (!memberAI->HasStrategy("stay", BOT_STATE_NON_COMBAT) ||
                        memberAI->HasStrategy("follow", BOT_STATE_NON_COMBAT))
                        memberAI->ChangeStrategy("+stay,-follow", BOT_STATE_NON_COMBAT);
                    PositionMap& positions = memberAI->GetAiObjectContext()->GetValue<PositionMap&>("position")->Get();
                    PositionInfo stay = positions["stay"];
                    if (!stay.isSet() || stay.x != _holdX || stay.y != _holdY || stay.z != _holdZ)
                    {
                        stay.Set(_holdX, _holdY, _holdZ, bot->GetMapId());
                        positions["stay"] = stay;
                    }
                }
            }
        }
        else if (member != bot && bot->GetDistance(member) > GROUP_RANGE)
            why = Acore::StringFormat("{} {:.0f} yd away", member->GetName(), bot->GetDistance(member));
        else if (member->GetHealthPct() < READY_HEALTH_PCT)
            why = Acore::StringFormat("{} health {:.0f}%", member->GetName(), member->GetHealthPct());
        else if (WaitsForMana(member, READY_MANA_PCT))
            why = Acore::StringFormat("{} mana low", member->GetName());
        // Every member is looked at before the reason is given, the dead and the fought first: a member far off listed
        // before one under attack hid the fight, and the leader stood out of combat in the middle while a Portal
        // Guardian killed the priest on a ledge (Violet Hold, vh-wave-2026-12-07 vh_ghost realm 2; 12 stretches of
        // 8 s or more with the tank out of combat and members fighting, over 32 runs).
        bool const urgent = member == dead || member == fighting;
        if (!why.empty() && (reason.empty() || (urgent && !reasonUrgent)))
        {
            reason = why;
            reasonUrgent = urgent;
        }
    }
    return reason.empty();
}

DungeonRouteItem const* DungeonRunAdvanceAction::NextItem(DungeonRoute const& route, Unit*& target,
                                                          GameObject*& object, uint32& index, uint32 first) const
{
    Map* map = bot->GetMap();
    if (!map)
        return nullptr;

    uint32 idle = UINT32_MAX;  // a wave item with none there, to wait at if nothing else is open
    for (uint32 i = first; i < route.items.size(); ++i)
    {
        DungeonRouteItem const& item = route.items[i];
        if (!ItemOpen(route, i) || item.along < _startAlong)
            continue;
        if (item.until)
        {
            InstanceScript* instance = bot->GetInstanceScript();
            if (instance && instance->GetData(item.untilData) >= item.untilValue)
                continue;
        }
        if (item.object)
        {
            // Once seen used it stays done: out of sight again it read as "not loaded yet, walk there" and the leader
            // walked back to Taldaram's first device four times from the hall below (Ahn'kahet, run 1970).
            if (_objectsDone.count(i))
                continue;
            if (!PendingObject(item, object))
            {
                if (bot->GetExactDist(item.x, item.y, item.z) <= OBJECT_SIGHT)
                    _objectsDone.insert(i);
                continue;
            }
            index = i;
            return &item;
        }
        // A wait stands once at its point: Halls of Lightning's Hall of Watchers wakes two to four Titanium statues at
        // each of three trigger lines 5 s after the leader crosses one; walking on through the next lines woke six
        // to eight at once and killed the shaman in four full runs of six (my-mac runs 100150-100157).
        if (item.waitMs)
        {
            if (_waitsDone.count(i))
                continue;
            target = nullptr;
            index = i;
            return &item;
        }
        if (item.cross || item.fly)
        {
            if (_fliesDone.count(i))
                continue;
            // Back at its start: over again. A fight drifted the group back over Gundrak's keystone, the leader led on
            // from there along the navmesh, through the channel under it, to a bank 17 yd up it could not climb, and
            // the whole group stood in the water until the run was stopped (gd g10 realm 8).
            // Not with nothing left past it (following a player back out after the route).
            if (_crossesDone.count(i))
            {
                float const start = bot->GetExactDist(item.fromX, item.fromY, item.fromZ);
                if (start > CROSS_BACK_AT_START ||
                    start >= bot->GetExactDist(item.x, item.y, item.z))
                    continue;
                Unit* laterTarget = nullptr;
                GameObject* laterObject = nullptr;
                uint32 later = 0;
                if (!NextItem(route, laterTarget, laterObject, later, i + 1))
                    continue;
            }
            target = nullptr;
            index = i;
            return &item;
        }
        if (item.gossipEntry)
        {
            // repeat=1: talked to again once back at its post offering it - after a broken seal Lieutenant Sinclari
            // is back at her spawn and the Violet Hold starts over from her; during the event she offers it from
            // outside the door, 14 yd off (vh-wave-2026-12-07 vh_ghost realm 2 waited 300 s for a wave).
            // With until= the instance says when it is done: the creature walks an escort between its offers and is
            // talked to again if it starts the leg over (Arthas, the Culling of Stratholme).
            Creature* npc = nullptr;
            if (!item.until && _gossipsDone.count(i) &&
                !(item.repeat && (npc = bot->FindNearestCreature(item.gossipEntry, SUMMON_SIGHT)) &&
                  npc->HasNpcFlag(UNIT_NPC_FLAG_GOSSIP) && npc->GetExactDist(item.x, item.y, item.z) <= GOSSIP_POST))
                continue;
            target = nullptr;
            index = i;
            return &item;
        }
        // Waves: the Violet Hold's portals open one after another until Cyanigosa; whatever of them is in the room
        // is fought, and with none there the group waits at the hold point for the next.
        if (item.repeat && !item.summonEntries.empty())
        {
            if (Unit* member = NearestLivingMember(item))
            {
                target = member;
                index = i;
                return &item;
            }
            // Waves until the instance moves on hold back what comes after them: the Culling of Stratholme's Town Hall
            // is not walked to between two waves.
            if (item.until)
            {
                target = nullptr;
                index = i;
                return &item;
            }
            // None of this one there: the next wave item may have some; with none at all, wait at the first's hold.
            if (item.hold && idle == UINT32_MAX)
                idle = i;
            continue;
        }
        if (item.drop)
        {
            if (bot->GetPositionZ() < item.z - DROP_DEPTH)
                continue;  // already down
            target = nullptr;
            index = i;
            return &item;
        }

        // A pack a script summons has no spawn ids; beyond grid-search range it cannot be seen yet: walk there. Once
        // seen cleared it stays done - out of sight again it read as not yet seen and the leader walked back up
        // from Hadronox's pit to the crusher pack it had killed (run 1873).
        if (!item.summonEntries.empty() && _summonedDone.count(i))
            continue;
        if (!item.summonEntries.empty() && bot->GetExactDist(item.x, item.y, item.z) > SUMMON_SIGHT)
        {
            target = nullptr;
            index = i;
            return &item;
        }
        Unit* nearest = NearestLivingMember(item);
        // A pack the encounter sends and summons is not cleared before it was ever there: Pit of Saron's ambushes on
        // the way to the tunnel appear only when the freed slaves' leader reaches his marks, after the group got close.
        if (!item.summonEntries.empty() && item.sent)
        {
            if (nearest)
                _summonedSeen.insert(i);
            else if (!_summonedSeen.count(i))
            {
                target = nullptr;
                index = i;
                return &item;
            }
        }
        if (!nearest)
        {
            // 这个包刚被拉过（或队伍正扣在它的集合点）却暂时没有可打的成员：**不换包**，回到它的集合点等它回来。
            // 2026-10-12 实测：安卡赫特 along=245 那片，领队在 280 秒里发了 61 次 `pull action`、39 次 `trash cc mark`，
            // 全是 `attempt=1` —— 因为怪一 evade/暂不可攻击，`nearest` 就为空，下面那个 `continue` 直接跳到下一个包，
            // 循环往复。这正是「全员脱战站着」占掉单场 30% 时长的来源（realm2 run2426: 280 秒 / 985 秒）。
            // 真人不会这样：拉脱了就守在原地等怪回来，不会跑去拉下一组。
            // 只有「怪还在」才守：包已经清掉（全死）时这里必须照旧 continue，让领队往前走。
            // ws-V 当初漏了这一条，把「已清的包」也扣成等待 —— pack 的 item 在清掉后并不会自动退休
            // （只有 _pullAttempts 到 MAX_PULL_ATTEMPTS 才关），于是领队抱着一个空包原地不动：
            // realm1 run2430 在 466.4,-1027.0,30.3（pack 199/221 的集合点）站了 455 秒后 aborted。
            if (item.hold && _pullAttempts.count(i) && AnySpawnAlive(item))
            {
                target = nullptr;
                index = i;
                return &item;
            }
            // A boss alive but out of reach for now (evading home, resetting) is not cleared: Hadronox evaded, the
            // next item was the hole in her pit, and the leader walked down into the tunnel her adds pour out of
            // (run 1955).
            // Or one a creature of its own starts: the Drakkari Colossus stands frozen until a player engages one of
            // the Living Mojos he summons round him, which do not attack (Gundrak, run 2153 waited 7 minutes).
            if (item.boss && BossAlive(item))
            {
                target = BossSummon(item);
                index = i;
                return &item;
            }
            // Which boss the route takes for done, and how it stood: Jedoga was left at 53% mid-ritual and the leader
            // walked on to the next pack (Ahn'kahet, run 2039).
            if (item.boss)
                for (uint32 spawnId : item.spawnIds)
                {
                    auto const bounds = map->GetCreatureBySpawnIdStore().equal_range(spawnId);
                    for (auto itr = bounds.first; itr != bounds.second; ++itr)
                        if (Creature* creature = itr->second; creature && creature->IsAlive())
                            LOG_DEBUG("playerbots", "dungeon-run bot={} boss item={} taken as done: {} entry={} alive={} "
                                      "hp={:.0f}% attackable={}", bot->GetName(), i, creature->GetName(),
                                      creature->GetEntry(), creature->IsAlive(), creature->GetHealthPct(),
                                      bot->IsValidAttackTarget(creature));
                }
            if (!item.summonEntries.empty())
                _summonedDone.insert(i);
            continue;
        }
        // Clear what stands around a boss before pulling it, even when the route reaches it only after the boss: a
        // boss fight spreads over its room, and a pack 60 yd past Telestra joined her split phase and wiped the
        // group (run 1819).
        if (item.boss)
            for (uint32 j = i + 1; j < route.items.size(); ++j)
            {
                DungeonRouteItem const& after = route.items[j];
                if (after.along > item.along + BOSS_AREA_AHEAD)
                    break;
                // Not a pack right beside the boss: reaching it means walking past the boss, and it joins the boss
                // fight anyway (Kolurg's berserkers 21 yd behind him: the leader walked into the boss, wipe, run 1829).
                float const fromBoss = std::hypot(after.x - item.x, after.y - item.y);
                if (after.boss || after.object || !ItemOpen(route, j) || fromBoss < BOSS_AREA_MIN_RADIUS ||
                    fromBoss > BOSS_AREA_RADIUS || std::fabs(after.z - item.z) > 10.0f)
                    continue;
                // When the party stays back, pre-clear only packs that can also join at the planned fight point.
                if (item.stay && item.fight &&
                    std::hypot(after.x - item.fightX, after.y - item.fightY) > BOSS_AREA_RADIUS)
                    continue;
                if (Unit* member = NearestLivingMember(after))
                {
                    target = member;
                    index = j;
                    return &after;
                }
            }
        target = nearest;
        index = i;
        return &item;
    }
    if (idle != UINT32_MAX)
    {
        target = nullptr;
        index = idle;
        return &route.items[idle];
    }
    return nullptr;
}

bool DungeonRunAdvanceAction::ItemOpen(DungeonRoute const& route, uint32 index) const
{
    if (route.items[index].side)
        return false;
    // Waves are never given up: each is a new pack, and a wave left standing holds back the next.
    if (route.items[index].repeat)
        return true;
    auto const attempts = _pullAttempts.find(index);
    return attempts == _pullAttempts.end() || attempts->second < MAX_PULL_ATTEMPTS;
}

bool DungeonRunAdvanceAction::InItem(DungeonRouteItem const& item, Unit* unit) const
{
    Creature* creature = unit->ToCreature();
    if (!creature)
        return false;
    if (!item.summonEntries.empty())
        return (!item.tempOnly || !creature->GetSpawnId()) &&
               creature->GetExactDist(item.x, item.y, item.z) <= item.radius;
    return std::find(item.spawnIds.begin(), item.spawnIds.end(), creature->GetSpawnId()) != item.spawnIds.end();
}

bool DungeonRunAdvanceAction::GroupFighting() const
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        if (Player* member = ref->GetSource())
            if (member->IsInWorld() && member->GetMapId() == bot->GetMapId() && member->IsAlive() &&
                member->IsInCombat() && AttackersValue::IsUnderAttack(member))
                return true;
    return false;
}

bool DungeonRunAdvanceAction::HoldGroupAt(DungeonRouteItem const& item)
{
    return HoldGroupAt(item.holdX, item.holdY, item.holdZ);
}

bool DungeonRunAdvanceAction::HoldGroupAt(float x, float y, float z)
{
    Group* group = bot->GetGroup();
    if (!group)
        return true;
    if (!_held.empty() && (_holdX != x || _holdY != y || _holdZ != z))
        ReleaseGroup();
    _holdX = x;
    _holdY = y;
    _holdZ = z;
    // In combat the release is the combat engine's: a pack that comes by itself starts the fight without a pull.
    if (!botAI->HasStrategy("dungeon run", BOT_STATE_COMBAT))
        botAI->ChangeStrategy("+dungeon run", BOT_STATE_COMBAT);
    bool allThere = true;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        PlayerbotAI* memberAI = member ? GET_PLAYERBOT_AI(member) : nullptr;
        if (!memberAI || member == bot || !member->IsAlive() || member->GetMapId() != bot->GetMapId())
            continue;
        // The "stay" a player orders, at the hold point: the member walks there and stays; in combat it fights as
        // usual, and after a fight it walks back there. Set again whenever it is gone: a reset after a fight cleared
        // the stay position, and a member stood where the fight had been while the leader waited (Nexus, run 2004).
        if (!memberAI->HasStrategy("stay", BOT_STATE_NON_COMBAT) || memberAI->HasStrategy("follow", BOT_STATE_NON_COMBAT))
            memberAI->ChangeStrategy("+stay,-follow", BOT_STATE_NON_COMBAT);
        PositionMap& positions = memberAI->GetAiObjectContext()->GetValue<PositionMap&>("position")->Get();
        PositionInfo stay = positions["stay"];
        if (!stay.isSet() || stay.x != x || stay.y != y || stay.z != z)
        {
            stay.Set(x, y, z, bot->GetMapId());
            positions["stay"] = stay;
            // The follow under way ends with the order: it refused the walk to the hold, and "return to stay position"
            // asks again only 2 s later. As the tank pulled and went back, the mage walked on 7 yd to where the tank
            // had stood, met the pack there and died (Drak'Tharon pack 750, heroic-unified hpass961 realm 2); 181 of
            // 988 such orders in 22 runs were refused at first, 18 for good.
            EncounterHelpers::StopWalkIssuedBy(
                member, memberAI->GetAiObjectContext()->GetValue<LastMovement&>("last movement")->Get(), "follow");
        }
        _held.insert(member->GetGUID());
        // A member in a fight is the combat engine's to release - a pack that walks up by itself starts the fight
        // without a pull, and waiting for the fighters would leave the leader standing. But that exemption was total:
        // a member fighting a floor away counted as "here", so the hold never reported the group incomplete. At
        // Ahn'kahet's pack 708 the tank stood on the ledge hold (656.8,-787.6,8.5) while a member fought 11.7 yd
        // straight below it (z -3.19, so only 11.8 yd away and a distance test would miss it), and HoldGroupAt said
        // the group was ready - which is what kept the hold watchdog from ever running, eight minutes of standing
        // still. On a different floor is not "here", in combat or not.
        bool const offFloor = std::fabs(member->GetPositionZ() - z) > NODE_AHEAD_FLOOR;
        if (member->GetExactDist(x, y, z) > HOLD_ARRIVED && (!member->IsInCombat() || offFloor))
            allThere = false;
    }
    return allThere;
}

bool DungeonRunAdvanceAction::ShouldReleaseGroup()
{
    if (_backtracking || _backtrackWaitSinceMs)
        return true;
    if (_held.empty())
        return false;

    // The combat flag can outlast the fight. Don't cancel the camp the non-combat engine just set.
    return _heldForPull || botAI->GetState() != BOT_STATE_NON_COMBAT || bot->GetVictim() || GroupFighting() ||
           !AI_VALUE_REF(GuidVector, "attackers").empty();
}

void DungeonRunAdvanceAction::ReleaseGroup()
{
    // How the hold for a pull ended, in a fight: how far the tank fought from where the others waited.
    if (_heldForPull && bot->IsInCombat())
    {
        float farthest = 0.0f;
        for (ObjectGuid const& guid : _held)
            if (Player* member = ObjectAccessor::FindPlayer(guid))
                farthest = std::max(farthest, bot->GetDistance(member));
        LOG_DEBUG("playerbots", "dungeon-run bot={} pull hold released: leader {:.0f} yd from it, farthest member "
                  "{:.0f} yd from the leader", bot->GetName(), bot->GetDistance(_holdX, _holdY, _holdZ), farthest);
    }
    _heldForPull = false;
    _returningToHold = false;
    _restItem = UINT32_MAX;
    _backtracking = false;
    _backtrackWaitSinceMs = 0;
    _backtrackItem = UINT32_MAX;
    _backtrackNode = UINT32_MAX;
    _backtrackClosest = 0.0f;
    for (ObjectGuid const& guid : _held)
    {
        Player* member = ObjectAccessor::FindPlayer(guid);
        PlayerbotAI* memberAI = member ? GET_PLAYERBOT_AI(member) : nullptr;
        if (!memberAI)
            continue;
        memberAI->ChangeStrategy("-stay,+follow", BOT_STATE_NON_COMBAT);
        PositionMap& positions = memberAI->GetAiObjectContext()->GetValue<PositionMap&>("position")->Get();
        PositionInfo stay = positions["stay"];
        stay.Reset();
        positions["stay"] = stay;
    }
    _held.clear();
}

bool DungeonRunAdvanceAction::BossAlive(DungeonRouteItem const& item) const
{
    Map* map = bot->GetMap();
    if (!map)
        return false;
    for (uint32 spawnId : item.spawnIds)
    {
        auto const bounds = map->GetCreatureBySpawnIdStore().equal_range(spawnId);
        for (auto itr = bounds.first; itr != bounds.second; ++itr)
        {
            Creature* creature = itr->second;
            if (!creature || !creature->IsAlive())
                continue;
            // The boss itself, not whoever stands with it: Kolurg's room has an Alliance Commander no one fights.
            // The spawn's own entry counts too, for a boss swapped by faction (Stoutbeard's spawn is Kolurg's).
            CreatureData const* data = creature->GetCreatureData();
            for (uint32 entry : item.bossEntries)
                if (creature->GetEntry() == entry || (data && data->id == entry))
                    return true;
        }
    }
    return false;
}

Unit* DungeonRunAdvanceAction::BossSummon(DungeonRouteItem const& item) const
{
    Map* map = bot->GetMap();
    if (!map)
        return nullptr;
    Creature* boss = nullptr;
    for (uint32 spawnId : item.spawnIds)
    {
        auto const bounds = map->GetCreatureBySpawnIdStore().equal_range(spawnId);
        for (auto itr = bounds.first; itr != bounds.second && !boss; ++itr)
        {
            Creature* creature = itr->second;
            if (creature && creature->IsAlive() && std::find(item.bossEntries.begin(), item.bossEntries.end(),
                                                             creature->GetEntry()) != item.bossEntries.end())
                boss = creature;
        }
    }
    if (!boss)
        return nullptr;
    Unit* best = nullptr;
    for (ObjectGuid const& guid : context->GetValue<GuidVector>("possible targets no los")->Get())
    {
        Creature* creature = ObjectAccessor::GetCreature(*bot, guid);
        if (!creature || !creature->IsAlive() || !creature->IsSummon() ||
            creature->ToTempSummon()->GetSummonerGUID() != boss->GetGUID() ||
            creature->GetExactDist(boss) > BOSS_SUMMON_RANGE || !bot->IsValidAttackTarget(creature))
            continue;
        if (!best || bot->GetExactDist(creature) < bot->GetExactDist(best))
            best = creature;
    }
    return best;
}

// The leader rests at the next pack's hold, not where the last one died, while that pack walks a patrol near by: the
// group sits down beside the leader. Halls of Lightning's pack 627 is fought down the ramp, but an elemental that stays
// up there draws the tank to the top; drinking there, 24 yd off the next patrol, the group was walked into within 15 s
// in 28 runs of 158: in 10 it opened on a member and two died, none in the other 130 (hfull801 realm 5).
bool DungeonRunAdvanceAction::RestAtHold(DungeonRouteItem const& item, uint32 index)
{
    static constexpr float PATROL_NEAR = 45.0f;
    static constexpr float HOLD_NEAR = 40.0f;
    static constexpr uint32 WALK_MS = 10 * IN_MILLISECONDS;
    if (!item.hold || !item.stay || !_held.empty() || bot->IsSitState() || GroupFighting())
        return false;
    float const distance = bot->GetExactDist(item.holdX, item.holdY, item.holdZ);
    if (distance <= HOLD_ARRIVED || distance > HOLD_NEAR)
        return false;
    // Only away from the pack.
    if (bot->GetExactDist2d(item.x, item.y) >= std::hypot(item.holdX - item.x, item.holdY - item.y))
        return false;
    Creature* patrol = nullptr;
    for (uint32 spawnId : item.spawnIds)
    {
        auto const bounds = bot->GetMap()->GetCreatureBySpawnIdStore().equal_range(spawnId);
        for (auto itr = bounds.first; itr != bounds.second && !patrol; ++itr)
            if (Creature* creature = itr->second; creature && creature->IsAlive() && !creature->IsInCombat() &&
                                                  creature->GetDefaultMovementType() == WAYPOINT_MOTION_TYPE &&
                                                  bot->GetExactDist(creature) <= PATROL_NEAR)
                patrol = creature;
    }
    if (!patrol)
        return false;
    // The bodies first: looting walks up to 15 yd and would take it back up from the hold.
    if (AI_VALUE(bool, "has available loot"))
    {
        _restItem = UINT32_MAX;
        return false;
    }
    // One walk a rest (ReleaseGroup ends it): refused or not there in time, it rests where it is.
    uint32 const now = getMSTime();
    if (_restItem != index)
    {
        _restItem = index;
        _restSinceMs = now;
        LOG_DEBUG("playerbots", "dungeon-run bot={} rest at hold item={} hold={:.0f} yd patrol={} {:.0f} yd",
                  bot->GetName(), index, distance, patrol->GetName(), bot->GetExactDist(patrol));
    }
    if (getMSTimeDiff(_restSinceMs, now) >= WALK_MS)
        return false;
    // A move still on its clock, this one or the fight's last, refuses the next: wait it out, not sit down in between.
    // Not told by IsDuplicateMove alone, which compares with the ground's height, not the route's.
    return MoveTo(bot->GetMapId(), item.holdX, item.holdY, item.holdZ, false, false, false, false,
                  MovementPriority::MOVEMENT_NORMAL) ||
           IsWaitingForLastMove(MovementPriority::MOVEMENT_NORMAL);
}

bool DungeonRunAdvanceAction::PatrolNotWalkedOff(DungeonRouteItem const& item, uint32 index, Unit* target)
{
    if (!target || !item.clearSpawn)
        return false;
    auto const bounds = bot->GetMap()->GetCreatureBySpawnIdStore().equal_range(item.clearSpawn);
    for (auto itr = bounds.first; itr != bounds.second; ++itr)
    {
        Creature* patrol = itr->second;
        if (!patrol || !patrol->IsAlive() || patrol->IsInCombat())
            continue;
        float const distance = patrol->GetExactDist2d(item.x, item.y);
        bool const measured = _clearItem == index;
        bool const away = measured && distance >= item.clearDistance && distance >= _clearLastDist - 0.1f;
        _clearItem = index;
        _clearLastDist = distance;
        if (away)
        {
            LOG_DEBUG("playerbots", "dungeon-run bot={} {} walking off item={} dist={:.1f}: pull", bot->GetName(),
                      patrol->GetName(), index, distance);
            continue;
        }
        if (TraceDue())
            LOG_DEBUG("playerbots", "dungeon-run bot={} waiting for {} to walk off item={} dist={:.1f}",
                      bot->GetName(), patrol->GetName(), index, distance);
        return true;
    }
    return false;
}

// Over the hold counts as at it, as over a pull spot: Pit of Saron's ambush hold written at z 516 lies in a hole of the
// collision model, the move was lifted to the navmesh at 521.8, and the leader stood 5.8 yd "away" on it, moving to it
// every tick and never waiting for the ambush (run 2258).
bool DungeonRunAdvanceAction::AtHold(DungeonRouteItem const& item) const
{
    return bot->GetExactDist2d(item.holdX, item.holdY) <= 5.0f &&
           std::fabs(bot->GetPositionZ() - item.holdZ) <= SPOT_HEIGHT_TOLERANCE;
}

Unit* DungeonRunAdvanceAction::NearestLivingMember(DungeonRouteItem const& item) const
{
    Map* map = bot->GetMap();
    Unit* nearest = nullptr;
    if (!item.summonEntries.empty())
    {
        std::list<Creature*> creatures;
        bot->GetCreatureListWithEntryInGrid(creatures, item.summonEntries, SUMMON_SIGHT + item.radius);
        for (Creature* creature : creatures)
        {
            if (!creature->IsAlive() || !bot->IsValidAttackTarget(creature) || !InItem(item, creature))
                continue;
            if (!nearest || bot->GetDistance(creature) < bot->GetDistance(nearest))
                nearest = creature;
        }
        return nearest;
    }
    for (uint32 spawnId : item.spawnIds)
    {
        auto const bounds = map->GetCreatureBySpawnIdStore().equal_range(spawnId);
        for (auto itr = bounds.first; itr != bounds.second; ++itr)
        {
            Creature* creature = itr->second;
            if (!creature || !creature->IsAlive() || !bot->IsValidAttackTarget(creature))
                continue;
            if (!nearest || bot->GetDistance(creature) < bot->GetDistance(nearest))
                nearest = creature;
        }
    }
    return nearest;
}

bool DungeonRunAdvanceAction::AnySpawnAlive(DungeonRouteItem const& item) const
{
    Map* map = bot->GetMap();
    if (!map)
        return false;
    if (!item.summonEntries.empty())
    {
        std::list<Creature*> creatures;
        bot->GetCreatureListWithEntryInGrid(creatures, item.summonEntries, SUMMON_SIGHT + item.radius);
        for (Creature* creature : creatures)
            if (creature && creature->IsAlive() && InItem(item, creature))
                return true;
        return false;
    }
    for (uint32 spawnId : item.spawnIds)
    {
        auto const bounds = map->GetCreatureBySpawnIdStore().equal_range(spawnId);
        for (auto itr = bounds.first; itr != bounds.second; ++itr)
            if (Creature* creature = itr->second; creature && creature->IsAlive())
                return true;
    }
    return false;
}

bool DungeonRunReleaseGroupAction::Execute(Event /*event*/)
{
    auto* advance = dynamic_cast<DungeonRunAdvanceAction*>(context->GetAction("dungeon run advance"));
    if (!advance || !advance->ShouldReleaseGroup())
        return false;
    advance->ReleaseGroup();
    return true;
}
