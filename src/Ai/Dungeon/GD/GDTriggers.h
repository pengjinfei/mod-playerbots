/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_GDTRIGGERS_H
#define PLAYERBOTS_GDTRIGGERS_H

#include "DungeonStrategyUtils.h"
#include "ObjectGuid.h"
#include "Trigger.h"

enum GundrakIDs
{
    // Slad'ran
    SPELL_POISON_NOVA_N             = 55081,
    SPELL_POISON_NOVA_H             = 59842,
    SPELL_SNAKE_WRAP                = 55126,
    NPC_SNAKE_WRAP                  = 29742,
    NPC_SLADRAN_VIPER               = 29680,
    NPC_SLADRAN_CONSTRICTOR         = 29713,
    SPELL_GD_CLEANSING_TOTEM        = 8170,

    // Gal'darah
    SPELL_WHIRLING_SLASH_N          = 55250,
    SPELL_WHIRLING_SLASH_H          = 59824,

    // Moorabi 前置 Drakkari Lancer。40546 的 22858 反伤在 run681–683 连续击杀
    // 刺杀盗贼；仅 GD/盗贼/该目标的这个短 aura 窗口需要抑制进攻。
    NPC_DRAKKARI_LANCER             = 29819,
    SPELL_LANCER_RETALIATION        = 40546,
};

#define SPELL_POISON_NOVA           DUNGEON_MODE(bot, SPELL_POISON_NOVA_N, SPELL_POISON_NOVA_H)
#define SPELL_WHIRLING_SLASH        DUNGEON_MODE(bot, SPELL_WHIRLING_SLASH_N, SPELL_WHIRLING_SLASH_H)

namespace GundrakSladran
{
constexpr float STACK_LEASH_YD = 10.0f;
constexpr float STACK_CLOSE_TO_YD = 5.0f;
constexpr float TANK_PICKUP_YD = 12.0f;
constexpr uint32 SNAKE_WRAP_SCAN_INTERVAL = 200;

bool IsAdd(Unit* unit);
ObjectGuid CalculateAssignedSnakeWrap(PlayerbotAI* botAI);
Unit* GetAssignedSnakeWrap(PlayerbotAI* botAI);
Player* GetStackTank(PlayerbotAI* botAI);
Unit* GetTankHoldTarget(PlayerbotAI* botAI);
}

class SladranPoisonNovaTrigger : public Trigger
{
public:
    SladranPoisonNovaTrigger(PlayerbotAI* botAI) : Trigger(botAI, "slad'ran poison nova") {}
    bool IsActive() override;
};

class SladranSnakeWrapTrigger : public Trigger
{
public:
    SladranSnakeWrapTrigger(PlayerbotAI* botAI) : Trigger(botAI, "slad'ran snake wrap") {}
    bool IsActive() override;
};

// Poison Nova leaves a poison of 2.4k a second on everyone it hits. With the priest, the shaman and a Snake-Wrapped
// mage hit together, the one Cure Toxins went to the tank and the mage died in 5 s from 67% (heroic-unified-2026-12-16
// wr3 realm 2). A Cleansing Totem takes a poison off every member in 30 yd every 3 s.
class SladranCleansingTotemTrigger : public Trigger
{
public:
    SladranCleansingTotemTrigger(PlayerbotAI* botAI) : Trigger(botAI, "slad'ran cleansing totem") {}
    bool IsActive() override;
};

class SladranFocusBossTrigger : public Trigger
{
public:
    SladranFocusBossTrigger(PlayerbotAI* ai) : Trigger(ai, "slad'ran focus boss") {}
    bool IsActive() override;
};

class SladranStackOnTankTrigger : public Trigger
{
public:
    SladranStackOnTankTrigger(PlayerbotAI* botAI) : Trigger(botAI, "slad'ran stack on tank") {}
    bool IsActive() override;
};

class SladranTankHoldTrigger : public Trigger
{
public:
    SladranTankHoldTrigger(PlayerbotAI* botAI) : Trigger(botAI, "slad'ran tank hold") {}
    bool IsActive() override;
};

class GaldarahWhirlingSlashTrigger : public Trigger
{
public:
    GaldarahWhirlingSlashTrigger(PlayerbotAI* botAI) : Trigger(botAI, "gal'darah whirling slash") {}
    bool IsActive() override;
};

class MoorabiLancerRetaliationTrigger : public Trigger
{
public:
    MoorabiLancerRetaliationTrigger(PlayerbotAI* ai) : Trigger(ai, "moorabi lancer retaliation") {}
    bool IsActive() override;
};

#endif
