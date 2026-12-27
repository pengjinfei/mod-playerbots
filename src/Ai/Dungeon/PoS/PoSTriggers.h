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
    NPC_FALLEN_WARRIOR                  = 36841,
    NPC_WRATHBONE_SKELETON              = 36877,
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
    SPELL_GLACIAL_STRIKE                = 70292,
    SPELL_GLACIAL_STRIKE_HC             = 71316,
    SPELL_GLACIAL_STRIKE_HC2            = 71317,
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
char const* DeepFreezeHeal(PlayerbotAI* botAI, Unit* frozen, int32 remaining);
bool HealerCanReach(Player* bot, Unit* target);
// A group member under Glacial Strike below full health, the lowest first; null when none.
Unit* GlacialStrikeVictim(PlayerbotAI* botAI);

// Glacial Strike (70292, Ymirjar Skycaller; 71316/71317) leaves 15% of max health every 3 s that stops only when a
// tick finds the target at full health (spell_pos_glacial_strike_aura); its caster's death does not end it. Healers
// topped the tank up to 80-90% and left it: 26 of 64 runs had the tank taking it for up to 31 ticks (126k, pos_appr
// r1), out of combat too, and it killed him at Garfrost (pos_dflos2 r8). The healer brings the victim to full.
class GlacialStrikeTrigger : public Trigger
{
public:
    GlacialStrikeTrigger(PlayerbotAI* ai) : Trigger(ai, "glacial strike") {}

    bool IsActive() override;
};
constexpr float HOARFROST_CLEAR = 8.0f + 3.0f;  // Hoarfrost radius (69645) and a margin
// The target of the Hoarfrost Rimefang is casting, with the cast's time left; null when he is not casting it.
Unit* HoarfrostTarget(Player* bot, int32& castLeft);
// Ice Block or Cloak of Shadows for a Hoarfrost target low enough to die to it, in the cast's last 1.5 s.
char const* HoarfrostSelfSave(PlayerbotAI* botAI, Player* bot, int32 castLeft);

// Rimefang's Hoarfrost (69246): a 5 s cast on a random player, then 7.9-9.8k frost and a 5 s stun on everyone within
// 8 yd of him (69645). Not dodgeable by the target, but a mage already down from an Icy Blast patch died to it in
// both pos_cand Rimefang deaths, and 8 of 48 casts hit two or three (pos_hold, pos_cand). During the cast the
// healer tops the target up and the others step away from him.
class HoarfrostTrigger : public Trigger
{
public:
    HoarfrostTrigger(PlayerbotAI* ai) : Trigger(ai, "hoarfrost") {}

    bool IsActive() override;
};

class DeepFreezeTrigger : public Trigger
{
public:
    DeepFreezeTrigger(PlayerbotAI* ai) : Trigger(ai, "garfrost deep freeze") {}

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

// Rimefang's Icy Blast patches (69628 heroic, 69238 normal): 60 s, -76% speed, ~2.2-2.5k a second. Ticks landed
// up to 9 yd from where the blast was aimed (h5g 16 runs: most at 5-9 yd), so clear means 10 yd from the centre.
constexpr float ICY_BLAST_CLEAR = 10.0f;
std::vector<Position> IcyBlastPatches(Player* bot);

// Tunnel icicles: a Collapsing Icicle (36847) appears over a spot, starts to fall 2.5 s later (69426, with the
// empty cast 69428) and 1.7 s after that Ice Shards (70827 heroic, 69425 normal) hit once, 5.7k within 7 yd with a
// knockback; it turns invisible 7 s after appearing. Nobody stepped
// aside: ~27 hits and 125k a heroic run (pos_rock, pos_wgap, pos_icyesc), in 4 of the 7 tunnel deaths in 96 runs.
constexpr uint32 NPC_COLLAPSING_ICICLE = 36847;
constexpr uint32 SPELL_ICICLE_FALL = 69426;
constexpr uint32 SPELL_ICICLE_DUMMY = 69428;
constexpr float ICICLE_CLEAR = 9.5f;
std::vector<Position> FallingIcicles(Player* bot);

// Deathwhisper Necrolyte (36788): Shadow Bolt (70270 heroic) is a 3 s cast for 6.7k on average and 15-17k on a crit;
// nobody interrupted it unless it was their own target, and it killed a mage or shaman in 4 of 48 heroic runs
// (pos_appr2 r1, pos_rock r7, pos_icyesc r8, pos_icicle r8).
constexpr uint32 NPC_DEATHWHISPER_NECROLYTE = 36788;

// Overlord's Brand (69172, DoT part 69173; spell_generic.cpp): for 8 s every hit the branded player lands is dealt
// again to Tyrannus's victim (69189) and every heal heals Tyrannus 5.5 times. Damage dealers kept attacking: 650 copies
// and 150-210k on the tank a batch of 8 heroic runs, 83-102k of it from the shaman alone (pos_head1, pos_toxic2).
constexpr uint32 SPELL_OVERLORDS_BRAND = 69172;
constexpr uint32 SPELL_OVERLORDS_BRAND_DOT = 69173;
bool BrandedDamageDealer(Player* bot);

class OverlordsBrandTrigger : public Trigger
{
public:
    OverlordsBrandTrigger(PlayerbotAI* botAI) : Trigger(botAI, "overlords brand") {}

    bool IsActive() override;
};

// A paladin tank with three or more mobs on it, under 60%: Divine Protection then, not only as the critical-health
// fallback. In the second ambush four Fallen Warriors and a Coldwraith took 33k off the tank in 5 s and it came at 1.3k,
// after which the group wiped (pos_head3 r7).
class TankDefensiveTrigger : public Trigger
{
public:
    TankDefensiveTrigger(PlayerbotAI* botAI) : Trigger(botAI, "pos tank defensive") {}

    bool IsActive() override;
};
std::vector<Creature*> CastingNecrolytes(Player* bot);

// Krick's Toxic Waste (69024, 70436 heroic): 4 yd pools, 5-6k a tick, every 3-5 s on a player. The general
// avoid-aoe stepped radius + 1 yd from the bot, or failed: 90-107 ticks and 300-420k a batch of 8 heroic runs, the
// tank alone 300k over 16 (pos_necro, pos_tlane), and it was in two of the four Ick deaths of the last 32 runs.
// Ticks land up to 6 yd from the cast point (90 of 132 ticks in pos_head1 were 4-7 yd out), so 5.5 yd left the
// bots inside (pos_toxic).
constexpr float TOXIC_WASTE_CLEAR = 7.5f;
std::vector<Position> ToxicWastePools(Player* bot);

class KrickToxicWasteTrigger : public Trigger
{
public:
    KrickToxicWasteTrigger(PlayerbotAI* botAI) : Trigger(botAI, "krick toxic waste") {}

    bool IsActive() override;
};

class NecrolyteCastTrigger : public Trigger
{
public:
    NecrolyteCastTrigger(PlayerbotAI* botAI) : Trigger(botAI, "necrolyte cast") {}

    bool IsActive() override;
};

class CollapsingIcicleTrigger : public Trigger
{
public:
    CollapsingIcicleTrigger(PlayerbotAI* botAI) : Trigger(botAI, "collapsing icicle") {}

    bool IsActive() override;
};

class RimefangIcyBlastTrigger : public Trigger
{
public:
    RimefangIcyBlastTrigger(PlayerbotAI* botAI) : Trigger(botAI, "rimefang icy blast") {}

    bool IsActive() override;
};

class TyrannusTrigger : public Trigger
{
public:
    TyrannusTrigger(PlayerbotAI* botAI) : Trigger(botAI, "tyrannus") {}

    bool IsActive() override;
};

#endif
