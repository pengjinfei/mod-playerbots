/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_DUNGEONROUTEMGR_H
#define PLAYERBOTS_DUNGEONROUTEMGR_H

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Define.h"
#include "Optional.h"
#include "Unit.h"

// A dungeon route drafted by tools/route-gen (management repo) and hand-tuned: skeleton nodes in walking order and
// the packs / boss encounters met along them. Loaded once at startup on the world thread; read-only afterwards, so
// map threads may read it without locking.
struct DungeonRouteNode
{
    float along;  // yards from the entrance along the skeleton
    float x, y, z;
};

struct DungeonRouteItem
{
    float along;
    float x, y, z;
    float radius;
    bool side;  // off the path; not cleared unless it joins a fight on its own
    bool boss;
    bool object = false;               // a game object the leader walks to and uses (a lever, a containment sphere)
    bool sent = false;                 // the encounter sends this pack to the group: wait for it, do not pull it
    uint32 spotWaitMs = 0;             // spotwait=<s>: wait this long at the pull spot for the pack (default 60 s)
    uint32 waitMs = 0;                 // wait: stand at (x, y, z) this long once, out of combat, then walk on
    bool drop = false;                 // a hole to jump down: the group walks to its rim and steps over (x, y, z)
    float rimX = 0.0f, rimY = 0.0f, rimZ = 0.0f;  // drop: a point on the floor at the hole's edge, walked to first
    bool cross = false;                // a walkway the navmesh lacks (a game object floor): from= to (x, y, z) straight
    bool fly = false;                  // fly: on the dungeon's flying mounts (the Oculus drakes) to (x, y, z), off there
    uint32 gossipEntry = 0;            // gossip: the creature the leader talks to once (an event's starter)...
    uint32 gossipMenu = 0;             // ...menu=<id> and...
    uint32 gossipOption = 0;           // ...option=<n> it picks
    Optional<uint32> gossipWaitBossActive;  // wait_boss_active=<id>: defer while this encounter is in progress
    bool repeat = false;               // repeat=1 (summoned): waves - never done; none there, wait at hold= or go on
    bool until = false;                // until=<data>:<value>: done once the instance's GetData(data) >= value; a
    uint32 untilData = 0;              // gossip stays by its creature and clicks again whenever offered (an escort),
    uint32 untilValue = 0;             // waves wait (at hold=, else here) and hold back later items
    bool tempOnly = false;             // temp=1 (summoned): script summons only, not static spawns of the same entries
    uint32 waveWaitMs = 0;             // wavewait=<s> (repeat): how long a wave waits for the group (default 20 s)
    float pullDistance = 0.0f;         // pull=<yd>: engage from this far instead of the default
    bool noCc = false;                 // cc=0: no crowd control before the pull (a stealthed sapper is seen first)
    bool stay = false;                 // stay=1: the group stays at hold= while the leader pulls from from=
    uint32 awaySpawn = 0;              // away=<spawnId>:<yd>: go to the pull spot only while that unit (a patrol)...
    float awayDistance = 0.0f;         // ...is at least this far from it
    bool awayLeaving = false;          // away=<spawnId>:<yd>:leaving: ...and, to leave the hold, walking away from it
    uint32 clearSpawn = 0;             // clear=<spawnId>:<yd>: pull only while that unit (a patrol) is at least...
    float clearDistance = 0.0f;        // ...this far from the pack (x, y)
    bool from = false;                 // from=<x>,<y>,<z>: walk there first and pull from it (a doorway spot in sight)
    float fromX = 0.0f, fromY = 0.0f, fromZ = 0.0f;
    bool hold = false;                 // sent: where to wait for the pack (hold=<x>,<y>,<z>); else where the leader is
    float holdX = 0.0f, holdY = 0.0f, holdZ = 0.0f;
    bool fight = false;                // fight=<x>,<y>,<z>: the leader fights the pack there, ahead of the group at hold=
    float fightX = 0.0f, fightY = 0.0f, fightZ = 0.0f;
    std::vector<uint32> spawnIds;      // creature spawn ids (packs)
    std::vector<uint32> bossEntries;   // creature entries (boss encounters)
    std::vector<uint32> objectEntries; // game object entries (objects)
    std::vector<uint32> summonEntries; // creature entries within radius of the position (script-summoned packs)
    std::vector<uint32> awaitEntries;  // waves: with none there, wait by the nearest of these (await=<entry,...>)
};

// pass <from> 0 0 0 to=<along> entry=<entry,...>: a stretch walked through while fighting creatures that come back as
// fast as they die. Halls of Lightning's only way to Volkhan crosses the slag pit, whose fourteen Slags respawn 20 s
// after death: cleared as a pack, 621 of them came in 50 minutes and the run never left the pit (my-mac run 100148).
struct DungeonRoutePass
{
    float from = 0.0f;
    float to = 0.0f;
    std::vector<uint32> entries;
};

struct DungeonRoute
{
    uint32 mapId = 0;
    std::string name;
    std::vector<DungeonRouteNode> nodes;
    std::vector<DungeonRouteItem> items;
    std::vector<DungeonRoutePass> passes;

    // The pass stretch at this progress, or nullptr.
    DungeonRoutePass const* PassAt(float progress) const
    {
        for (DungeonRoutePass const& pass : passes)
            if (progress >= pass.from && progress < pass.to)
                return &pass;
        return nullptr;
    }
};

// True when everything attacking the unit is a creature the pass stretch walks through.
inline bool OnlyPassAttackers(DungeonRoutePass const& pass, Unit* unit)
{
    for (Unit* attacker : unit->getAttackers())
        if (std::find(pass.entries.begin(), pass.entries.end(), attacker->GetEntry()) == pass.entries.end())
            return false;
    return true;
}

class DungeonRouteMgr
{
public:
    static DungeonRouteMgr& instance()
    {
        static DungeonRouteMgr instance;
        return instance;
    }

    // Reads every "<mapId>-<name>.route" file in the directory; a map without a file has no route.
    void Load(std::string const& directory);
    DungeonRoute const* Get(uint32 mapId) const;

private:
    DungeonRouteMgr() = default;
    bool LoadFile(std::string const& path, DungeonRoute& route);
    static std::vector<uint32> ParseIdList(std::string_view text);
    static bool ParsePoint(std::string_view text, float& x, float& y, float& z);  // "<x>,<y>,<z>"
    // "key=value" field after the coordinates; empty when absent.
    static std::string_view Field(std::vector<std::string_view> const& tokens, std::string_view key);

    std::unordered_map<uint32, DungeonRoute> _routes;
};

#endif
