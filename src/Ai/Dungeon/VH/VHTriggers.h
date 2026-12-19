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
bool IsTankedVioletHoldKeeper(Unit* target);
Creature* VioletHoldPortalKeeper(Player* bot);

class PortalKeeperTrigger : public Trigger
{
public:
    PortalKeeperTrigger(PlayerbotAI* ai) : Trigger(ai, "portal keeper") {}
    bool IsActive() override;
};

// An aggressive add can pick any player in range on first contact, including a rogue behind the keeper.
static constexpr float VH_ADD_CLEAR = 23.0f;  // 20 yd detection + 2 yd spawn offset and a margin
static constexpr float VH_ADD_STAND = 25.0f;
bool VioletHoldAddsDue(Creature* portal, int64 lead = 5);  // lead: seconds before the invaders step out
static constexpr float VH_OPENER_RANGE = 30.0f;  // Avenger's Shield, Hand of Reckoning
static constexpr float VH_SQUAD_SIGHT = 60.0f;   // an idle tank goes to meet a squad from here
// The invader within range for the tank to take: one on a member who is not a tank first, else the nearest that nothing
// has engaged. With the keeper just dead the tank walked 45 yd to a squad at the door seal while the keeper's last
// squad, 21 yd behind it, killed the priest in 2 s (heroic-unified hi0 realm 8).
Unit* VioletHoldLooseInvader(Player* bot, GuidVector const& targets, float range);

static constexpr float VH_PORTAL_CLEAR = 12.0f;  // closer than this to a portal: step off
static constexpr float VH_PORTAL_STAND = 16.0f;  // to a point this far from it
static constexpr float VH_PORTAL_AWAIT = 30.0f;  // out of combat, a portal this close is waited for off it
static constexpr float VH_GROUP_RANGE = 35.0f;
bool VioletHoldAddsOnPlayer(Player* bot);
// An elite portal goes invisible once the squad is out. There is no further wave there to avoid.
Creature* VioletHoldOpenPortal(Player* bot, float range);
// The group's living tank, or none.
Player* VioletHoldTank(Player* bot);
// A member out of combat waits off this portal for now, not on it with the tank (PortalAwaitTrigger).
bool VioletHoldAwaitsOffPortal(Player* bot, Creature* portal, Player* tank);

// A squad goes for whoever it comes on first, all of it (in squads whose first went for the tank, 26 of the 1326
// after it went for anyone else; heroic-unified c0-hd1), and on its way to the seal that was a member at the edge of
// its aggro range in 74 squads of 295 the tank was not standing on: the tank's pull is a Judgement, 10 yd, and in none
// of the 295 did it cast anything at them first. The tank opens on a squad the tick it is in reach.
// Reach alone was not enough: a squad covers 7.4 yd a second and goes for whoever is nearest its path, so the opener
// only landed when the tank was that member (tank nearest at first contact: 3 squads of 94 went for someone else; not
// nearest: 25 of 28; wg0-wh0). The squad is in the hall a median 7 s before it reaches anyone, so an idle tank walks
// out to meet it.
class SquadOpenerTrigger : public Trigger
{
public:
    SquadOpenerTrigger(PlayerbotAI* ai) : Trigger(ai, "squad opener") {}
    bool IsActive() override;
};

// Leave the tank at the portal to intercept the next wave. Bring loose adds to the tank.
class PortalSpawnTrigger : public Trigger
{
public:
    PortalSpawnTrigger(PlayerbotAI* ai) : Trigger(ai, "portal spawn") {}
    bool IsActive() override;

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
