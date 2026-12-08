/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_VHTRIGGERS_H
#define PLAYERBOTS_VHTRIGGERS_H

#include "DungeonStrategyUtils.h"
#include "Trigger.h"

enum VioletHoldIDs
{
    // Ichoron
    SPELL_DRAINED                      = 59820,
    NPC_ICHOR_GLOBULE                  = 29321,

    // Zuramat the Obliterator
    SPELL_VOID_SHIFTED                 = 54343,
    SPELL_SHROUD_OF_DARKNESS_N         = 54524,
    SPELL_SHROUD_OF_DARKNESS_H         = 59745,
    NPC_VOID_SENTRY                    = 29364,

    // Portals
    NPC_PORTAL_GUARDIAN                = 30660,
    NPC_PORTAL_KEEPER_1                = 30695,
    NPC_PORTAL_KEEPER_2                = 30893,
    NPC_TELEPORTATION_PORTAL           = 31011,
};

#define SPELL_SHROUD_OF_DARKNESS    DUNGEON_MODE(bot, SPELL_SHROUD_OF_DARKNESS_N, SPELL_SHROUD_OF_DARKNESS_H)

class ErekemTargetTrigger : public Trigger
{
public:
    ErekemTargetTrigger(PlayerbotAI* botAI) : Trigger(botAI, "erekem target") {}
    bool IsActive() override;
};

class IchoronTargetTrigger : public Trigger
{
public:
    IchoronTargetTrigger(PlayerbotAI* botAI) : Trigger(botAI, "ichoron target") {}
    bool IsActive() override;
};

class VoidShiftTrigger : public Trigger
{
public:
    VoidShiftTrigger(PlayerbotAI* botAI) : Trigger(botAI, "void shift") {}
    bool IsActive() override;
};

class ShroudOfDarknessTrigger : public Trigger
{
public:
    ShroudOfDarknessTrigger(PlayerbotAI* botAI) : Trigger(botAI, "shroud of darkness") {}
    bool IsActive() override;
};

// A portal held open by its Guardian or Keeper sends three or four Azure invaders every 20 s until that one dies. The
// group fought the invaders as they came and never reached the keeper; they piled up over waves 7-11 and the group
// died (Violet Hold full run 2303). Damage dealers kill the keeper, the tank holds the invaders.
Creature* VioletHoldPortalKeeper(Player* bot);

class PortalKeeperTrigger : public Trigger
{
public:
    PortalKeeperTrigger(PlayerbotAI* ai) : Trigger(ai, "portal keeper") {}
    bool IsActive() override;
};

// A portal's keeper or elites step out within 2 yd of it 10 s after it opens, and a keeper's three or four invaders
// every 20 s after that; they hit whoever is nearest. A priest or mage at full health standing 3-5 yd off died to
// four swings inside a second - a third of the deaths over three batches, the first death of two of the three wipes
// (vh-wave-2026-12-07 vh_portal2). Played as players play it: the tank alone at the portal, the others off it until
// the tank has what steps out, and the tank takes a keeper off the spot its invaders appear on.
static constexpr float VH_PORTAL_CLEAR = 12.0f;  // closer than this to a portal: step off
static constexpr float VH_PORTAL_STAND = 16.0f;  // to a point this far from it
static constexpr float VH_PORTAL_AWAIT = 30.0f;  // out of combat, a portal this close is waited for off it
static constexpr float VH_PORTAL_DRAG = 8.0f;    // a keeper the tank holds this close to its portal is taken off it
// The nearest live portal within range; visibleOnly skips an elite portal, hidden once its elites are out.
Creature* VioletHoldOpenPortal(Player* bot, float range, bool visibleOnly = true);
// The group's living tank, or none.
Player* VioletHoldTank(Player* bot);

// In combat: healers and ranged off a portal that can still send something; melee off any portal until the tank has
// what they fight; the tank off a portal with the keeper it holds still on it.
class PortalSpawnTrigger : public Trigger
{
public:
    PortalSpawnTrigger(PlayerbotAI* ai) : Trigger(ai, "portal spawn") {}
    bool IsActive() override;

private:
    // A keeper the tank stepped off its portal with and that stayed on it, casting: the tank goes back to it.
    ObjectGuid unfollowedKeeper;
};

// Out of combat: everyone but the tank waits off the portal the tank waits at, not on it with the tank. Only that
// one: held off any portal near them, they stayed on a ledge while the tank went to the seal 60 yd away and died
// there apart (vh-wave-2026-12-07 vh_tankfirst realms 3 and 4).
class PortalAwaitTrigger : public Trigger
{
public:
    PortalAwaitTrigger(PlayerbotAI* ai) : Trigger(ai, "portal await") {}
    bool IsActive() override;
};

class CyanigosaPositioningTrigger : public Trigger
{
public:
    CyanigosaPositioningTrigger(PlayerbotAI* botAI) : Trigger(botAI, "cyanigosa positioning") {}
    bool IsActive() override;
};

#endif
