/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HOLTRIGGERS_H
#define PLAYERBOTS_HOLTRIGGERS_H

#include "DungeonStrategyUtils.h"
#include "Trigger.h"

enum HallsOfLightningIDs
{
    // General Bjarngrim
    NPC_STORMFORGED_LIEUTENANT      = 29240,
    SPELL_WHIRLWIND_BJARNGRIM       = 52027,

    NPC_HOL_HARDENED_STEEL_BERSERKER = 28579,
    NPC_HOL_STEAMRAGER = 28583,
    NPC_HOL_FIRESTORM = 28584,
    NPC_HOL_MOLTEN_SLAG = 28585,
    SPELL_HOL_FEINT = 48659,

    // Ionar
    SPELL_STATIC_OVERLOAD_N         = 52658,
    SPELL_STATIC_OVERLOAD_H         = 59795,
    SPELL_BALL_LIGHTNING_N          = 52780,
    SPELL_BALL_LIGHTNING_H          = 59800,
    SPELL_DISPERSE                  = 52770,
    NPC_SPARK_OF_IONAR              = 28926,

    // Loken
    SPELL_LIGHTNING_NOVA_N          = 52960,
    SPELL_LIGHTNING_NOVA_H          = 59835,

    // Hall of the Watchers
    NPC_HOL_TITANIUM_SIEGEBREAKER   = 28961,
    NPC_HOL_TITANIUM_THUNDERER      = 28965,
    SPELL_HOL_TREMOR_TOTEM          = 8143,
};

#define SPELL_STATIC_OVERLOAD       DUNGEON_MODE(bot, SPELL_STATIC_OVERLOAD_N, SPELL_STATIC_OVERLOAD_H)
#define SPELL_BALL_LIGHTNING        DUNGEON_MODE(bot, SPELL_BALL_LIGHTNING_N, SPELL_BALL_LIGHTNING_H)
#define SPELL_LIGHTNING_NOVA        DUNGEON_MODE(bot, SPELL_LIGHTNING_NOVA_N, SPELL_LIGHTNING_NOVA_H)

class StormforgedLieutenantTrigger : public Trigger
{
public:
    StormforgedLieutenantTrigger(PlayerbotAI* botAI) : Trigger(botAI, "stormforged lieutenant") {}
    bool IsActive() override;
};

class BjarngrimWhirlwindTrigger : public Trigger
{
public:
    BjarngrimWhirlwindTrigger(PlayerbotAI* botAI) : Trigger(botAI, "bjarngrim whirlwind") {}
    bool IsActive() override;
};

bool BehindInSlagPit(Player* bot, Unit* tank);

class SlagPitCatchUpTrigger : public Trigger
{
public:
    SlagPitCatchUpTrigger(PlayerbotAI* botAI) : Trigger(botAI, "slag pit catch up", 1) {}
    bool IsActive() override;
};

class SlagBurstTrigger : public Trigger
{
public:
    SlagBurstTrigger(PlayerbotAI* botAI) : Trigger(botAI, "slag burst", 1) {}
    bool IsActive() override;
};

bool SteamThreat(Unit const* source, Unit const* tank);
bool SteamExposed(Unit const* source, Position const* point, bool ranged, Unit const* tank = nullptr);

class SteamFlankTrigger : public Trigger
{
public:
    SteamFlankTrigger(PlayerbotAI* botAI) : Trigger(botAI, "steam flank", 1) {}
    bool IsActive() override;
};

class VolkhanTrigger : public Trigger
{
public:
    VolkhanTrigger(PlayerbotAI* botAI) : Trigger(botAI, "volkhan") {}
    bool IsActive() override;
};

class IonarStaticOverloadTrigger : public Trigger
{
public:
    IonarStaticOverloadTrigger(PlayerbotAI* botAI) : Trigger(botAI, "ionar static overload") {}
    bool IsActive() override;
};

class IonarBallLightningTrigger : public Trigger
{
public:
    IonarBallLightningTrigger(PlayerbotAI* botAI) : Trigger(botAI, "ionar ball lightning spread") {}
    bool IsActive() override;
};

class IonarTankAggroTrigger : public Trigger
{
public:
    IonarTankAggroTrigger(PlayerbotAI* botAI) : Trigger(botAI, "ionar tank aggro") {}
    bool IsActive() override;
};

class IonarDisperseTrigger : public Trigger
{
public:
    IonarDisperseTrigger(PlayerbotAI* botAI) : Trigger(botAI, "ionar disperse") {}
    bool IsActive() override;
};

class LokenRangedTrigger : public Trigger
{
public:
    LokenRangedTrigger(PlayerbotAI* botAI) : Trigger(botAI, "loken ranged") {}
    bool IsActive() override;
};

// An awake Titanium Siegebreaker (the frozen ones are out of combat) near the bot: its Frightening Shout fears
// everyone around it for 6 s.
Creature* FindAwakeSiegebreaker(Player* bot);

class SiegebreakerTremorTotemTrigger : public Trigger
{
public:
    SiegebreakerTremorTotemTrigger(PlayerbotAI* botAI) : Trigger(botAI, "siegebreaker tremor totem") {}
    bool IsActive() override;
};

class LokenLightningNovaTrigger : public Trigger
{
public:
    LokenLightningNovaTrigger(PlayerbotAI* botAI) : Trigger(botAI, "lightning nova") {}
    bool IsActive() override;
};

#endif
