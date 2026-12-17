/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_NEXTRIGGERS_H
#define PLAYERBOTS_NEXTRIGGERS_H

#include "DungeonStrategyUtils.h"
#include "Trigger.h"

#include <vector>

class Creature;

enum NexusIDs
{
    // Faction Commander
    NPC_ALLIANCE_COMMANDER          = 27949,
    NPC_HORDE_COMMANDER             = 27947,
    NPC_COMMANDER_STOUTBEARD        = 26796,
    NPC_COMMANDER_KOLURG            = 26798,
    SPELL_WHIRLWIND                 = 38618,

    // Grand Magus Telestra
    NPC_TELESTRA                    = 26731,
    NPC_FIRE_MAGUS                  = 26928,
    NPC_FROST_MAGUS                 = 26930,
    NPC_ARCANE_MAGUS                = 26929,

    // Anomalus
    BUFF_RIFT_SHIELD                = 47748,
    NPC_CHAOTIC_RIFT                = 26918,
    NPC_CHAOTIC_RIFT_HEROIC         = 30522,

    // Ormorok the Tree Shaper
    GO_CRYSTAL_SPIKE                = 188537,

    // 前置守卫组里的治疗小怪（普通/英雄两个 entry）。这两组 4 只等级 80 精英是
    // 泰蕾斯特拉与奥莫洛克完整链路的实测瓶颈，见 docs/testing/bosses/heroic-nexus/TRASH-TACTICS.md。
    NPC_CRYSTALLINE_TENDER          = 28231,  // 引导群疗：宁静(57054)，打不断（引导标志位不满足）
    NPC_CRYSTALLINE_TENDER_HEROIC   = 30525,
    NPC_MAGE_HUNTER_INITIATE        = 26728,  // 瞬发单奶：恢复(25058)，定义上无法打断
    NPC_MAGE_HUNTER_INITIATE_HEROIC = 30478,
    // Commander Kolurg / Stoutbeard's squad (Horde or Alliance by the group's faction): the clerics shield and
    // flash-heal the others.
    NPC_HORDE_CLERIC                = 26803,
    NPC_HORDE_CLERIC_HEROIC         = 30497,
    NPC_ALLIANCE_CLERIC             = 26805,
    NPC_ALLIANCE_CLERIC_HEROIC      = 30498,
};

// Anomalus 的混乱空间裂隙不在仇恨表里，AI_VALUE2("find target") 找不到它，
// 因此按 entry 扫描 "possible targets no los" 取最近的一只存活裂隙。
// trigger 与 action 共用同一判据，避免「触发了但选不出目标」这类静默失败。
Unit* FindNearestChaoticRift(PlayerbotAI* botAI, Player* bot, AiObjectContext* context);

// 清怪控制链（指派/上控/不放 AoE/按序击杀）已归位到共享层：RtiTargetValue.h（判据）、RtiAction.h（动作）、
// GenericTriggers.h（触发器）、MarkRtiStrategy.h（TrashCcPullStrategy 基类）。本副本只登记治疗小怪 entry 与禁雷霆风暴。

class NexusCommanderTremorTrigger : public Trigger
{
public:
    NexusCommanderTremorTrigger(PlayerbotAI* botAI) : Trigger(botAI, "nexus commander tremor") {}
    static bool ShouldUse(Player* bot);
    bool IsActive() override;
};

class FactionCommanderWhirlwindTrigger : public Trigger
{
public:
    FactionCommanderWhirlwindTrigger(PlayerbotAI* botAI) : Trigger(botAI, "faction commander whirlwind") {}
    bool IsActive() override;
};

class TelestraFirebombTrigger : public Trigger
{
public:
    TelestraFirebombTrigger(PlayerbotAI* botAI) : Trigger(botAI, "telestra firebomb spread") {}
    bool IsActive() override;
};

class TelestraSplitPhaseTrigger : public Trigger
{
public:
    TelestraSplitPhaseTrigger(PlayerbotAI* botAI) : Trigger(botAI, "telestra split phase") {}
    bool IsActive() override;
};

class ChaoticRiftTrigger : public Trigger
{
public:
    ChaoticRiftTrigger(PlayerbotAI* botAI) : Trigger(botAI, "chaotic rift") {}
    bool IsActive() override;
};

class OrmorokSpikesTrigger : public Trigger
{
public:
    OrmorokSpikesTrigger(PlayerbotAI* botAI) : Trigger(botAI, "ormorok spikes") {}
    bool IsActive() override;
};

class OrmorokStackTrigger : public Trigger
{
public:
    OrmorokStackTrigger(PlayerbotAI* botAI) : Trigger(botAI, "ormorok stack") {}
    bool IsActive() override;
};

class IntenseColdTrigger : public Trigger
{
public:
    IntenseColdTrigger(PlayerbotAI* botAI) : Trigger(botAI, "intense cold") {}
    bool IsActive() override;
};

class KeristraszaPositioningTrigger : public Trigger
{
public:
    KeristraszaPositioningTrigger(PlayerbotAI* botAI) : Trigger(botAI, "keristrasza positioning") {}
    bool IsActive() override;
};

#endif
