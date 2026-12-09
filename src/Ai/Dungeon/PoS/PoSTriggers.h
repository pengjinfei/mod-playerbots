/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_POSTRIGGERS_H
#define PLAYERBOTS_POSTRIGGERS_H

#include "DungeonStrategyUtils.h"
#include "Trigger.h"

constexpr float FREEZING_CIRCLE_DANGER = 11.0f;  // inside this of the stalker, step out
constexpr float FREEZING_CIRCLE_SAFE = 14.0f;    // and stop this far from it

enum PitOfSaronIDs
{
    //NPCs
    NPC_GARFROST                        = 36494,
    NPC_KRICK                           = 36477,
    NPC_ICK                             = 36476,
    NPC_TYRANNUS                        = 36658,
    NPC_RIMEFANG                        = 36661,
    NPC_FROSTBITE_STALKER               = 20061,  // Wrathbone Coldwraith's Freezing Circle
    NPC_WRATHBONE_COLDWRAITH            = 36842,

    //GameObjects
    GO_SARONITE_ROCK                    = 196485,

    //Spells
    SPELL_PURSUIT                       = 68987,
    SPELL_POISON_NOVA_POS               = 68989,
    SPELL_POISON_NOVA_POS_HC            = 70434,
    SPELL_EXPLOSIVE_BARRAGE_KRICK       = 69012,
    SPELL_EXPLOSIVE_BARRAGE_ICK         = 69263,
    SPELL_EXPLOSIVE_BARRAGE_SUMMON      = 69015,
    SPELL_EXPLODING_ORB_VISUAL          = 69017,
    SPELL_MARK_OF_RIMEFANG              = 69275,
    RIMEFANG_SPELL_HOARFROST            = 69246,
    RIMEFANG_SPELL_HOARFROST_HC         = 69245,
    RIMEFANG_SPELL_HOARFROST_HC2        = 69645,
    SPELL_PERMAFROST_AURA               = 68786,
    SPELL_PERMAFROST_AURA_HC            = 70336,
    SPELL_DEEP_FREEZE_AURA              = 70381,
    SPELL_DEEP_FREEZE_AURA_HC           = 72930,
    SPELL_WEAKENED_SOUL_POS             = 6788,
    SPELL_PAIN_SUPPRESSION_POS          = 33206,
};

class IckAndKrickTrigger : public Trigger
{
public:
    IckAndKrickTrigger(PlayerbotAI* botAI) : Trigger(botAI, "ick and krick") {}

    bool IsActive() override;
};

class GarfrostPermafrostTrigger : public Trigger
{
public:
    GarfrostPermafrostTrigger(PlayerbotAI* ai) : Trigger(ai, "garfrost permafrost") {}

    bool IsActive() override;
};

// Deep Freeze (72930) bursts after 14 s for 6000 frost (70384), and in the mace phase Garfrost's Forge Frostborn Mace
// adds 200% to his frost damage (70335, aura 79 school 16): about 18k, more with Permafrost stacks (aura 87, frost).
// Mage and shaman have 16.5-17.2k health, so clearing the stacks is not enough: 3 of 3 Garfrost deaths in
// pos_garfhide were a full-health caster with 0-4 stacks. The target needs a shield or a cooldown before the burst.
Unit* DeepFreezeVictim(PlayerbotAI* botAI, Player* bot, Aura*& deepFreeze);

class DeepFreezeTrigger : public Trigger
{
public:
    DeepFreezeTrigger(PlayerbotAI* ai) : Trigger(ai, "deep freeze") {}

    bool IsActive() override;
};

// The tunnel's Wrathbone Coldwraiths summon an invisible stalker under the group (Freezing Circle, 69574); five
// seconds later it bursts (34779) for 9-14k on everyone round it. Three of five died to one in the ambush (run 2283).
class FreezingCircleTrigger : public Trigger
{
public:
    FreezingCircleTrigger(PlayerbotAI* ai) : Trigger(ai, "freezing circle") {}

    bool IsActive() override;
};

// The ambushes after Ick and the tunnel bring Wrathbone Coldwraiths: casters that stay 25-30 yd back and Frostbolt
// the tank every 3.5 s (heroic 70277, 5-8k). In the heroic second ambush that was 40-64% of what the tank took, and
// the one run of eight that got through had its ranged on them (7 interrupts, both dead) - pos_base 2026-12-08.
class ColdwraithFirstTrigger : public Trigger
{
public:
    ColdwraithFirstTrigger(PlayerbotAI* botAI) : Trigger(botAI, "coldwraith first") {}

    bool IsActive() override;
};

class TyrannusTrigger : public Trigger
{
public:
    TyrannusTrigger(PlayerbotAI* botAI) : Trigger(botAI, "tyrannus") {}

    bool IsActive() override;
};

#endif
