/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_DTKTRIGGERS_H
#define PLAYERBOTS_DTKTRIGGERS_H

#include "DungeonStrategyUtils.h"
#include "Trigger.h"

enum DrakTharonIDs
{
    // Trollgore
    NPC_DRAKKARI_INVADER               = 27709,
    NPC_DRAKKARI_INVADER_2             = 27753,
    NPC_DRAKKARI_INVADER_3             = 27754,
    SPELL_CORPSE_EXPLODE               = 49555,  // aura on the corpse; at its second 1 s tick the corpse blows up (5 yd)
    SPELL_CORPSE_EXPLODE_H             = 59807,

    // Novos the Summoner
    NPC_NOVOS                          = 26631,
    SPELL_ARCANE_FIELD                 = 47346,
    NPC_CRYSTAL_HANDLER                = 26627,
    NPC_HULKING_CORPSE                 = 27597,
    NPC_RISEN_SHADOWCASTER             = 27600,
    NPC_FETID_TROLL_CORPSE             = 27598,

    // King Dred
    SPELL_GRIEVOUS_BITE                = 48920,  // bleeds every second until the target is at full health
    NPC_KING_DRED                      = 27483,
    SPELL_DTK_TREMOR_TOTEM                 = 8143,

    // The Prophet Tharon'ja
    SPELL_GIFT_OF_THARONJA             = 52509,
};

// Group member with King Dred's Grievous Bite below full health (lowest share of health first), or nullptr.
// The bite only ends on a tick at exactly full health (spell_dred_grievious_bite_aura), and it keeps ticking after the
// fight: a tank bled out waiting at the next pull spot while the healer did nothing (my-mac run100083, run100089).
Player* FindGrievousBiteTarget(Player* bot);

// A dead Drakkari Invader (any of its three entries, as the conditions on Corpse Explode take) about to blow up.
bool IsExplodingInvaderCorpse(Unit* unit);

class CorpseExplodeTrigger : public Trigger
{
public:
    CorpseExplodeTrigger(PlayerbotAI* botAI) : Trigger(botAI, "corpse explode") {}
    bool IsActive() override;
};

class ArcaneFieldTrigger : public Trigger
{
public:
    ArcaneFieldTrigger(PlayerbotAI* botAI) : Trigger(botAI, "arcane field") {}
    bool IsActive() override;
};

// class CrystalHandlerTrigger : public Trigger
// {
// public:
//     CrystalHandlerTrigger(PlayerbotAI* botAI) : Trigger(botAI, "crystal handler") {}
//     bool IsActive() override;
// };

class GrievousBiteTrigger : public Trigger
{
public:
    GrievousBiteTrigger(PlayerbotAI* ai) : Trigger(ai, "grievous bite") {}
    bool IsActive() override;
};

// King Dred alive in a fight with a Bellowing Roar still to come, or nullptr. The roar (22686, fear, 35 yd, 4 s) comes
// at 67% and 34% (boss_dred.cpp). Every King Dred room tank low in 112 runs came as it feared the priest: 2%, 4%, 6%
// (dead 14 s later), 7%; it feared the priest 217 times, the shaman 210, the tank 105 (dtk-run-2026-12-13).
Creature* FindDredWithRoarsLeft(Player* bot);

// A shaman puts Tremor Totem down for King Dred, as a player does: it pulses every 3 s on party members within 30 yd,
// which held the priest at all but one of the 40 priest roars checked.
class DredTremorTotemTrigger : public Trigger
{
public:
    DredTremorTotemTrigger(PlayerbotAI* botAI) : Trigger(botAI, "dred tremor totem") {}
    bool IsActive() override;
};

class GiftOfTharonjaTrigger : public Trigger
{
public:
    GiftOfTharonjaTrigger(PlayerbotAI* botAI) : Trigger(botAI, "gift of tharon'ja") {}
    bool IsActive() override;
};

#endif
