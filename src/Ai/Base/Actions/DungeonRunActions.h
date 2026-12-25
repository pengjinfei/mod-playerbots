/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_DUNGEONRUNACTIONS_H
#define PLAYERBOTS_DUNGEONRUNACTIONS_H

#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "AttackAction.h"
#include "ObjectGuid.h"

struct DungeonRoute;
struct DungeonRouteItem;
struct DungeonRouteNode;

// Group leader out of combat on a map with a dungeon route: once the group is ready, walk the route node by node and
// pull the next pack or boss on it. Combat is left to the normal combat strategies; this only chooses where to go and
// what to pull next.
class DungeonRunAdvanceAction : public AttackAction
{
public:
    DungeonRunAdvanceAction(PlayerbotAI* botAI) : AttackAction(botAI, "dungeon run advance") {}

    bool Execute(Event event) override;
    bool isUseful() override;

    bool ShouldReleaseGroup();
    // A fly item: the leader wants its flying mount (the dungeon strategy mounts it; the others mount after it)...
    bool WantsToFly() const { return _flyWanted; }
    // ...and is over the landing point: the others fly their mounts to it and get off.
    bool Landing() const { return _flyItem != UINT32_MAX && !_flyWanted; }
    void ReleaseGroup();  // the members waiting at a hold point follow again

private:
    static constexpr float PULL_DISTANCE = 25.0f;       // attack the pack from here
    static constexpr float PULL_APPROACH_MARGIN = 5.0f; // walking at a pack, stop this far inside pull range
    static constexpr float PULL_PARTY_SPREAD = 4.0f;    // and this far outside its aggro radius, for the party around
    static constexpr float GROUP_RANGE = 35.0f;         // everyone this close before moving on
    static constexpr float READY_HEALTH_PCT = 60.0f;
    static constexpr float READY_MANA_PCT = 40.0f;
    static constexpr float STEP = 30.0f;                // how far ahead along the route the next waypoint is
    static constexpr float NODE_REACHED = 12.0f;        // counts as standing on a node
    static constexpr uint32 MAX_PULL_ATTEMPTS = 20;     // pulls issued on one pack before it is skipped
    static constexpr uint32 WAIT_LOG_INTERVAL_MS = 10000;
    static constexpr uint32 APPROACH_TIMEOUT_MS = 45000;
    static constexpr uint32 STUCK_RUN_GAP_MS = 3000;    // this long without a run of the action: it was not stalling
    static constexpr uint32 STUCK_PROGRESS_MS = 90000;  // no item change and no route progress this long: walk on
    static constexpr float BACKTRACK_RANGE = 300.0f;    // never go farther back than this before the current item
    // 站在 boss 的集合点、boss 却一直不可打时的等待上限。耶戈达（AK item 49）的集合点
    // 被刻意放在她的入会者触发圈外（hold 离入会者中心 24.8 码，而入会者 26 码内才会全部起身），
    // 跪着的入会者 IsValidAttackTarget() 为假 → NearestLivingMember 恒空 → 事件永不开始 →
    // 领队无限等（realm2 run2429 / realm3 run2442 各 45 次 `waiting for boss item=49`，
    // 坦克钉在 (366.2,-729.8,-16.2) 直到 8 分钟 route stalled）。真人这时候是走上去开怪。
    static constexpr uint32 BOSS_ATTACKABLE_WAIT_MS = 45000;
    static constexpr uint32 MEMBER_HELD_WAIT_MS = 45000;  // "in combat" with a health that does not fall this long: held
    static constexpr uint32 STUCK_WALK_WINDOWS = 3;       // stuck: walk at it so many windows, then give the item up
    static constexpr float APPROACH_TURN = 5.0f;          // a walk at a pack whose end jumps this far is logged
    static constexpr float PULL_BACK = 20.0f;             // pull position: the node this far behind
    static constexpr float PULL_FROM_SPOT_DISTANCE = 40.0f;  // from a pull spot, the pack is pulled at range
    static constexpr uint32 CC_WAIT_MS = 25000;           // longest wait for the crowd control to land
    static constexpr uint32 CC_NO_PLAN_MS = 10000;        // no crowd-control icon after this long: pull anyway
    static constexpr float OBJECT_SIGHT = 80.0f;          // closer than this, an object item is judged by its state
    static constexpr uint32 WAVE_WAIT_MS = 20000;       // a wave waits this long for a resurrection or a drink
    static constexpr float SUMMON_SIGHT = 80.0f;          // closer than this, a summoned pack is judged by what stands
    static constexpr uint32 MAX_USE_ATTEMPTS = 5;         // uses of one object before it is skipped
    static constexpr uint32 HELD_IN_COMBAT_MS = 15000;    // a member in combat this long: go to what holds it
    static constexpr float UNSEEN_HOLDER_RANGE = 20.0f;   // one standing this close out of sight: at once
    static constexpr uint32 WAIT_GAP_MS = 5000;           // away from a wait this long (a fight) restarts it
    static constexpr uint32 SENT_WAIT_MS = 240000;        // longest wait for a pack the encounter sends; then pull it
    static constexpr float DROP_DEPTH = 50.0f;            // this far under a hole's rim counts as having dropped
    static constexpr float PROGRESS_WINDOW = 100.0f;      // nodes this far ahead along the route count as reached
    static constexpr float AIR_NODE_RANGE = 30.0f;        // a node this close sideways ...
    static constexpr float AIR_NODE_HEIGHT = 15.0f;       // ... and this far up or down is passed by
    static constexpr float NODE_AHEAD_RANGE = 60.0f;      // all moves refused: a node this far ahead on the leader's
    static constexpr float NODE_AHEAD_FLOOR = 8.0f;       // ... own floor, within this height, is walked at instead
                                                          // (Taldaram's room is 55 yd from the way down to the Twilight hall)
    static constexpr float CHANNELER_STEP_RANGE = 15.0f;  // straight at a channeler out of sight only this near
    static constexpr float STRAIGHT_STEP = 6.0f;          // no path starts: step this far straight on and re-path
    static constexpr float HOLD_ARRIVED = 8.0f;           // a member this close to the hold point is there
    static constexpr float AWAIT_ARRIVED = 4.0f;          // close enough to what a wave is awaited by
    static constexpr float GOSSIP_POST = 5.0f;            // a repeat=1 gossip's creature this close to its point is back
    static constexpr float START_NODE_RANGE = 25.0f;      // a leader this close to a route node joins the route there
    static constexpr float START_AT_ENTRANCE = 30.0f;     // ... unless that node is this close to the entrance
    static constexpr uint32 SPOT_GAP_MS = 10000;          // not run this long and far off the spot: it is waited at anew
    static constexpr float SPOT_RESTART_DISTANCE = 40.0f; // farther than a fight at the spot drags the leader
    static constexpr uint32 SPOT_WAIT_MS = 120000;        // at a pull spot, wait this long for a pack out of reach
    static constexpr float SPOT_HEIGHT_TOLERANCE = 8.0f;  // over a pull spot within this height counts as at it
    static constexpr uint32 STOP_LEVEL_TRIES = 6;        // a stop short of a pack whose path ends below it moves...
    static constexpr float STOP_LEVEL_STEP = 5.0f;       // ...this far towards the pack, at most that many times...
    static constexpr float STOP_LEVEL_DROP = 6.0f;       // ...while the path ends this far below the pack
    static constexpr float DROP_AT_RIM = 4.0f;            // this close to a drop's rim point, jump over the edge
    static constexpr float NEAR_TARGET = 40.0f;           // a pack this near and nearer than the next node: at it
    static constexpr uint32 STOPPED_ON_CLOCK_TICKS = 3;   // that many such ticks before the straight step is taken
    static constexpr float STOP_REACHED = 3.0f;           // this close to the stop short of a pack, walk on at it
    static constexpr float CROSS_AT_START = 4.0f;         // this close to a walkway's start, walk over it
    static constexpr float CROSS_ARRIVED = 6.0f;          // this close to its end, across
    static constexpr float CROSS_BACK_AT_START = 20.0f;   // this close to a crossed walkway's start, over again
    static constexpr float CROSS_BELOW = 2.0f;            // this far under a walkway is under it, not on it
    static constexpr uint32 CROSS_TIMEOUT_MS = 120000;    // a crossing not done by then is logged
    static constexpr uint32 CROSS_GATHER_MS = 20000;      // waiting at its start for everyone this long at most
    static constexpr float FLY_ARRIVED = 5.0f;            // this close to a fly item's point, landed
    static constexpr float FLY_GATHER = 20.0f;            // the others' mounts this close to it before getting off
    static constexpr uint32 FLY_MOUNT_WAIT_MS = 30000;    // longest wait for the others to mount before flying
    static constexpr uint32 FLY_GATHER_WAIT_MS = 30000;   // ...and for them to come round the landing point
    static constexpr float DROP_LEDGE_HEIGHT = 20.0f;     // a member this far above the leader below a drop is stuck
    static constexpr float DROP_LEDGE_RADIUS = 15.0f;     // ... when over the hole within this
    static constexpr float DROP_JUMP_HEIGHT = 2.0f;       // the jump lands this far above the hole's centre...
    static constexpr float DROP_JUMP_SPEED_XY = 7.0f;     // ...and gravity takes it from there
    static constexpr float DROP_JUMP_SPEED_Z = 8.0f;
    static constexpr float BOSS_AREA_MIN_RADIUS = 35.0f;  // packs between this far from a boss...
    static constexpr float BOSS_AREA_RADIUS = 70.0f;      // ...and this far are cleared before it...
    static constexpr float BOSS_SUMMON_RANGE = 40.0f;     // a creature the boss summoned this close starts it
    static constexpr float BOSS_AREA_AHEAD = 150.0f;      // ...when the route reaches them at most this far after it
    static constexpr uint8 TRASH_CC_SKULL_ICON = 7;
    static constexpr uint8 TRASH_CC_ICONS[] = { 3, 4, 5, 6 };  // triangle, moon, square, cross

    void UpdateProgress(DungeonRoute const& route);
    bool Pull(DungeonRoute const& route, DungeonRouteItem const& item, Unit* target, float progress);
    bool CcGateOpen(DungeonRouteItem const& item, Unit* nearest, bool& nearestDeferred);
    bool UseObject(DungeonRouteItem const& item, uint32 index, GameObject* object);
    // Send the group's bots still above the hole to it, and over the rim once they stand at it; true if any is above.
    bool PushOverDrop(DungeonRouteItem const& item);
    void FetchStillStragglers();
    bool CrossOver(DungeonRouteItem const& item, uint32 index);  // true once the whole group is across
    bool FlyOver(DungeonRouteItem const& item, uint32 index);    // true once the whole group has landed there
    void StepOverDrop(DungeonRouteItem const& item);  // the leader itself, over the rim
    // Every path refused: step straight towards (x, y) and re-path from there - what WASD gives a player and the
    // path search alone does not. Only onto ground at the leader's own height, so this never steps off a ledge.
    bool StepTowards(float x, float y);
    // An object item still to be used: in sight and usable (selectable, not yet activated), or too far away to tell.
    bool PendingObject(DungeonRouteItem const& item, GameObject*& object) const;
    bool ItemOpen(DungeonRoute const& route, uint32 index) const;  // on the path and not given up on
    bool BossAlive(DungeonRouteItem const& item) const;  // the boss creature alive, attackable or not
    Unit* BossSummon(DungeonRouteItem const& item) const;  // a creature of the boss's own to engage it by
    float StartAlong(DungeonRoute const& route) const;
    // Every move to where the route wants the leader refused: walk at the nearest node ahead that lies on its own
    // floor instead. Returns the node walked at, or null when there is none or its move was refused too.
    DungeonRouteNode const* MoveToFloorNodeAhead(DungeonRoute const& route, float progress);
    // The leader stands a floor off the node its progress names, with no way up to the next: progress goes back to the
    // node behind it that it stands by.
    bool RejoinRoute(DungeonRoute const& route, DungeonRouteNode const& next, float progress);
    bool InItem(DungeonRouteItem const& item, Unit* unit) const;  // one of the item's pack
    bool HoldGroupAt(float x, float y, float z);
    bool HoldGroupAt(DungeonRouteItem const& item);  // the others wait at the item's hold point; true when there
    Unit* NearestLivingMember(DungeonRouteItem const& item) const;  // attackable, nearest to the bot
    // 这包的怪还有活着的吗（不看能不能打）：区分「拉脱了、怪还在，等它回来」与「已经清掉、该往前走」。
    bool AnySpawnAlive(DungeonRouteItem const& item) const;
    bool ApproachTimedOut(uint32 index, float distance);
    bool StuckWithoutProgress(uint32 index, float progress, DungeonRouteItem const& item);
    // A member "in combat" whose health does not fall is held by something that takes no damage, not fighting: the
    // Mindless Servant off Utgarde Pinnacle's walkway kept the priest in combat at full health and the leader waited
    // beside her until the run was stopped (my-mac run 100239); by Amanitar the group stood the same way (Ahn'kahet,
    // run 2403: 19 damage events in the following ten minutes). Such a member is not waited for; a player walks on
    // and it follows when it is free. True while it is being held.
    bool MemberHeldNotFighting(Player* member) const;
    bool TraceDue();  // throttles the debug trace to one line per WAIT_LOG_INTERVAL_MS
    bool GroupReady(std::string& reason, Player*& dead, Player*& fighting) const;
    bool GroupFighting() const;
    bool AtHold(DungeonRouteItem const& item) const;  // over the hold point, within the spot height tolerance
    bool RestAtHold(DungeonRouteItem const& item, uint32 index);
    // clear=: its patrol is still near the pack or not walking away from it
    bool PatrolNotWalkedOff(DungeonRouteItem const& item, uint32 index, Unit* target);
    // The creature a gossip item talks to: in sight, or for an escort (until=) the one last seen, however far.
    Creature* GossipNpc(DungeonRouteItem const& item);
    // First item on the path (not a side pack, not skipped) with a living, attackable member, or an object still to
    // be used; sets the member nearest to the bot, or the object when it is in sight. From item `first` on.
    DungeonRouteItem const* NextItem(DungeonRoute const& route, Unit*& target, GameObject*& object, uint32& index,
                                     uint32 first = 0) const;

    std::unordered_map<uint32, uint32> _pullAttempts;  // route item index -> pulls issued
    mutable std::unordered_set<uint32> _summonedDone;  // summoned packs seen cleared
    mutable std::unordered_set<uint32> _summonedSeen;  // sent summoned packs seen alive at least once
    std::unordered_set<uint32> _reachedHolds;          // first arrival per route item
    std::unordered_set<uint32> _crossesDone;           // walkways the group is over
    std::unordered_set<uint32> _fliesDone;             // fly items the group has landed at
    uint32 _flyItem = UINT32_MAX;                      // fly item under way, since when, and arrived since when
    uint32 _flySinceMs = 0;
    uint32 _flyArrivedMs = 0;
    bool _flyWanted = false;
    mutable std::unordered_set<uint32> _objectsDone;   // objects seen used
    std::unordered_set<uint32> _waitsDone;             // waits stood out
    std::unordered_set<uint32> _gossipsDone;           // event starters talked to
    uint32 _waveWaitSinceMs = 0;                       // a wave there while the group is not ready, since
    uint32 _backtrackItem = UINT32_MAX;                // item whose cross-floor distance wait is being watched
    uint32 _backtrackWaitSinceMs = 0;
    bool _backtracking = false;
    std::unordered_map<ObjectGuid, std::pair<Position, uint32>> _stillSince;  // far member -> where, since when
    uint32 _backtrackNode = UINT32_MAX;  // current node or adjacent step being walked to
    float _backtrackMinAlong = 0.0f;
    float _backtrackClosest = 0.0f;    // closest aggregate farthest distance in the wait window
    std::set<ObjectGuid> _waveDirect;        // wave members walked straight at (stop short refused)
    bool _awaitWalk = false;                 // a walk at an awaited creature (await=) may still be on its clock
    uint32 _waitItem = UINT32_MAX;                     // wait being stood, and since when
    uint32 _waitSinceMs = 0;
    uint32 _waitLastMs = 0;                           // last tick stood there; a gap restarts the wait
    uint32 _bossWaitItem = UINT32_MAX;                 // boss item waited on, and since when
    uint32 _bossWaitSinceMs = 0;
    uint32 _lastWaitLogMs = 0;
    uint32 _approachItem = UINT32_MAX;  // item being walked to, best distance reached, since when
    float _approachBest = 0.0f;
    uint32 _approachSinceMs = 0;
    uint32 _stoppedOnClock = 0;  // ticks in a row the leader stood with its last move still on the clock
    uint32 _lastApproachTickMs = 0;
    uint32 _stuckItem = UINT32_MAX;  // variant G: the three members under test
    float _stuckProgress = 0.0f;
    uint32 _stuckSinceMs = 0;
    uint32 _lastRunMs = 0;                 // the previous Execute: a gap is a fight, not a stall
    uint32 _stuckDead = 0;
    uint32 _stuckWindows = 0;        // stuck windows spent walking at the item before giving it up
    uint32 _holdRefusedItem = UINT32_MAX;  // hold item whose every way in has been refused since _holdRefusedSinceMs
    uint32 _holdRefusedSinceMs = 0;
    uint32 _restItem = UINT32_MAX;  // item whose hold the leader walks back to for the rest (RestAtHold)
    uint32 _restSinceMs = 0;
    // The member being watched for "held, not fighting", its health when the watch started, and since when.
    mutable ObjectGuid _heldWatched;
    mutable uint32 _heldWatchedPct = 0;
    mutable uint32 _heldWatchedSinceMs = 0;
    mutable bool _heldLogged = false;  // the "held, not fighting" line is written once per member watched
    uint32 _lastTraceMs = 0;
    uint32 _dropItem = UINT32_MAX;  // hole the leader jumped down while members may still be above
    uint32 _crossItem = UINT32_MAX;  // walkway the group is walking over
    uint32 _crossTry = UINT32_MAX;   // walkway being crossed, from the leader's walk to its start on
    uint32 _crossSinceMs = 0;        // ...since
    uint32 _crossLastMs = 0;         // last tick crossing; a gap restarts the clock
    uint32 _crossGatheredItem = UINT32_MAX;  // the crossing the wait at its start is over for
    uint32 _crossGatherSinceMs = 0;          // ...which began then
    std::unordered_set<ObjectGuid> _held;  // members waiting at the hold point
    bool _returningToHold = false;         // members already sent, leader still on the way back
    bool _heldForPull = false;             // held by Pull(): until the pull is over, not a gathering
    float _holdX = 0.0f, _holdY = 0.0f, _holdZ = 0.0f;
    bool _started = false;          // the first tick of the run has been seen
    float _startAlong = 0.0f;       // joined the route here; items before it are not walked back to
    float _openAlong = 0.0f;        // along of the item last returned as next; 0 before the first and once cleared
    uint32 _sentItem = UINT32_MAX;  // sent pack being waited for, and since when
    uint32 _sentSinceMs = 0;
    uint32 _spotItem = UINT32_MAX;    // the item waited for at its pull spot
    uint32 _spotSinceMs = 0;
    uint32 _spotLastMs = 0;           // last tick this action ran (it does not while the leader has attackers)
    ObjectGuid _ccGateTarget;
    // 2026-10-11：计时器只在**换 item** 时重置。原先跟着 `_ccGateTarget` 重置，而钉住的目标在同一个包内
    // 会来回翻（谁离包心最近就钉谁），于是 `waited` 永远归零、`timeout` 永不触发、领队在 hold 上站到底
    // （安卡赫特实测：realm4 整场 `cc gate open` 0 次，而 STALL TRACE 显示 atHold=true pulls=0 moving=false）。
    float _ccGateAlong = -1.0f;
    ObjectGuid _escortGuid;           // the escort last seen in sight (GossipNpc)
    ObjectGuid _fightingSince;        // the member the group has waited for in combat, and since when
    uint32 _fightingSinceMs = 0;
    uint32 _clearItem = UINT32_MAX;   // the item whose clear= patrol was last measured...
    float _clearLastDist = 0.0f;      // ...and how far it was then
    uint32 _ccGateSinceMs = 0;
};

// The leader in combat while the others wait at a hold point: they come. A pack that came by itself killed the
// leader alone while the group stood 40 yd off at the hold point (Ahn'kahet, run 1975); the advance action, where
// the release on a pull is, does not run in combat.
class DungeonRunReleaseGroupAction : public Action
{
public:
    DungeonRunReleaseGroupAction(PlayerbotAI* botAI) : Action(botAI, "dungeon run release group") {}

    bool Execute(Event event) override;
};

#endif
