/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_TOCTRIGGERS_H
#define PLAYERBOTS_TOCTRIGGERS_H

#include "DungeonStrategyUtils.h"
#include "Trigger.h"

enum TocC_IDs
{
    // Spells

    // Horse
    SPELL_DEFEND                    = 66482,
    SPELL_BOSS_DEFEND               = 62719,
    SPELL_MINIONS_DEFEND            = 64100,

    //Eadric
    SPELL_RADIANCE                  = 66935,
    SPELL_PALETRESS_REFLECTIVE_SHIELD = 66515,
    SPELL_TOC_TREMOR_TOTEM          = 8143,

    // The Black Knight, phase 3
    SPELL_MARKED_FOR_DEATH          = 67823,
    SPELL_BLADESTORM                = 63784,
    SPELL_OLD_WOUNDS                = 66620,
    SPELL_OLD_WOUNDS_H              = 67679,
    SPELL_MARKED_FOR_DEATH_H        = 67882,

    // Objects
    OBJECT_LANCE_RACK               = 196398,

    // Items
    ITEM_LANCE                      = 46106,

    // Vehicles
    NPC_ARGENT_WARHORSE             = 35644,
    NPC_ARGENT_BATTLEWORG           = 36558,

    // Horde Champions
    NPC_MOKRA                       = 35572,
    NPC_ERESSEA                     = 35569,
    NPC_RUNOK                       = 35571,
    NPC_ZULTORE                     = 35570,
    NPC_VISCERI                     = 35617,

    // Alliance Champions
    NPC_JACOB                       = 34705,
    NPC_AMBROSE                     = 34702,
    NPC_COLOSOS                     = 34701,
    NPC_JAELYNE                     = 34657,
    NPC_LANA                        = 34703,

    // Grand Champion Minions
    NPC_IRONFORGE_MINION            = 35329,
    NPC_STORMWIND_MINION            = 35328,
    NPC_GNOMEREGAN_MINION           = 35331,
    NPC_EXODAR_MINION               = 35330,
    NPC_DARNASSUS_MINION            = 35332,
    NPC_ORGRIMMAR_MINION            = 35314,
    NPC_SILVERMOON_MINION           = 35326,
    NPC_THUNDER_BLUFF_MINION        = 35325,
    NPC_SENJIN_MINION               = 35323,
    NPC_UNDERCITY_MINION            = 35327,

    // Rest of the bosses and npcs
    NPC_EADRIC                      = 35119,
    NPC_EADRIC_H                    = 35518,
    NPC_PALETRESS                   = 34928,
    NPC_PALETRESS_H                 = 35517,

    NPC_ARGENT_LIGHTWIELDER         = 35309,
    NPC_ARGENT_MONK                 = 35305,
    NPC_PRIESTESS                   = 35307,

    NPC_BLACK_KNIGHT                = 35451,

    // The Black Knight in his third phase
    DISPLAY_BLACK_KNIGHT_GHOST      = 21300,

    NPC_JAEREN                      = 35004,  // Horde
    NPC_ARELAS                      = 35005,  // Alliance
    NPC_RISEN_JAEREN                = 35545,
    NPC_RISEN_ARELAS                = 35564,
    NPC_TIRION                      = 33628,  // Possibly wrong npc here, 34996 had already populated creature_text (from ToC25) that
                                              // matches. Needs a sniff to confirm.

};

const std::vector<uint32> availableChampions = {
    NPC_MOKRA,   NPC_ERESSEA, NPC_RUNOK,   NPC_ZULTORE, NPC_VISCERI,
    NPC_AMBROSE, NPC_COLOSOS, NPC_JAELYNE, NPC_LANA,    NPC_JACOB,
};

const std::vector<uint32> availableTargets = {
    NPC_MOKRA,            NPC_ERESSEA,           NPC_RUNOK,                NPC_ZULTORE,          NPC_VISCERI,
    NPC_AMBROSE,          NPC_COLOSOS,           NPC_JAELYNE,              NPC_LANA,             NPC_JACOB,
    NPC_STORMWIND_MINION, NPC_GNOMEREGAN_MINION, NPC_EXODAR_MINION,        NPC_DARNASSUS_MINION, NPC_IRONFORGE_MINION,
    NPC_ORGRIMMAR_MINION, NPC_SILVERMOON_MINION, NPC_THUNDER_BLUFF_MINION, NPC_SENJIN_MINION,    NPC_UNDERCITY_MINION,
};

class ToCLanceTrigger : public Trigger
{
public:
    ToCLanceTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc lance", 500) {}
    bool IsActive() override;
};

class ToCUELanceTrigger : public Trigger
{
public:
    ToCUELanceTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc ue lance", 500) {}
    bool IsActive() override;
};

class ToCMountedTrigger : public Trigger
{
public:
    ToCMountedTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc mounted") {}
    bool IsActive() override;
};

class ToCMountNearTrigger : public Trigger
{
public:
    ToCMountNearTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc mount near", 500) {}
    bool IsActive() override;
};

class ToCEadricTrigger : public Trigger
{
public:
    ToCEadricTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc eadric") {}
    bool IsActive() override;
};

// Paletress's Reflective Shield is up and her Memory is alive.
bool IsPaletressMemoryPhase(PlayerbotAI* botAI, Player* bot);
bool IsBlackKnightGhost(Player* bot);

class ToCPaletressShieldTrigger : public Trigger
{
public:
    ToCPaletressShieldTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc paletress shield") {}
    bool IsActive() override;
};

// The group member under the Black Knight's Marked For Death (+200% damage taken, 10 s, a new random target every 9 s).
Player* FindMarkedMember(Player* bot);

// A marked member with at least 2 s of the mark left and no Pain Suppression, Ice Block, Cloak of Shadows or Hand of
// Sacrifice on it, 0.5 s into the mark (time for its own Ice Block, Cloak or Pain Suppression).
Player* FindUnprotectedMarkedMember(Player* bot);

// The healer within 32 yd of Paletress (Holy Fire picks a random player within 30 yd, edge to edge).
class ToCPaletressRangeTrigger : public Trigger
{
public:
    ToCPaletressRangeTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc paletress range") {}
    bool IsActive() override;
};

// The grand champions on foot (ground fight) among the bot's attackers: their centroid and the nearest one's distance.
// Centre distance kept from the warrior champion: Intercept's 25 yd plus both object sizes.
constexpr float WARRIOR_KEEP_AWAY = 28.0f;

// warrior: Mokra or Jacob on foot, whose Intercept (every 7 s) takes the first player 8-25 yd away (plus both sizes).
bool FindGroundChampions(PlayerbotAI* botAI, Player* bot, Position& centroid, float& nearest, Unit*& warrior);

class ToCChampionSpreadTrigger : public Trigger
{
public:
    ToCChampionSpreadTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc champion spread") {}
    bool IsActive() override;
};

// A grand champion (the warrior) in Bladestorm (8 yd, 6 s) within 11 yd of the bot.
Unit* FindNearbyBladestorm(PlayerbotAI* botAI, Player* bot);

class ToCBladestormTrigger : public Trigger
{
public:
    ToCBladestormTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc bladestorm") {}
    bool IsActive() override;
};

// Memory phase while bleeding from Old Wounds or below 50% health: Smite, Shadows of the Past and Holy Fire are spells
// that can land together on top of the bleed.
class ToCMemoryLowTrigger : public Trigger
{
public:
    ToCMemoryLowTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc memory low") {}
    bool IsActive() override;
};

// The Memory's Waking Nightmare fears all five for 4 s, the healer too, 20-30 s after it appears. A Holy Fire (15.5k
// over 8 s, Paletress cannot be interrupted) on someone then runs undispelled: two dead from 14k health or more in 18
// runs (heroic-unified-2026-12-16 f1 realm 6, wr2 realm 5). Tremor Totem pulses the fear off every 3 s.
class ToCMemoryTremorTotemTrigger : public Trigger
{
public:
    ToCMemoryTremorTotemTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc memory tremor totem") {}
    bool IsActive() override;
};

class ToCBlackKnightGhostTrigger : public Trigger
{
public:
    ToCBlackKnightGhostTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc black knight ghost") {}
    bool IsActive() override;
};

class ToCMarkedHurtTrigger : public Trigger
{
public:
    ToCMarkedHurtTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc marked hurt") {}
    bool IsActive() override;
};

class ToCMarkedTrigger : public Trigger
{
public:
    ToCMarkedTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc marked") {}
    bool IsActive() override;
};

class ToCPartyMemberMarkedTrigger : public Trigger
{
public:
    ToCPartyMemberMarkedTrigger(PlayerbotAI* botAI) : Trigger(botAI, "toc party member marked") {}
    bool IsActive() override { return FindMarkedMember(bot) != nullptr; }
};

#endif
