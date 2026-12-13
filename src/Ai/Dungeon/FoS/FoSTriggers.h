/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_FOSTRIGGERS_H
#define PLAYERBOTS_FOSTRIGGERS_H

#include "DungeonStrategyUtils.h"
#include "Trigger.h"

enum ForgeOfSoulsBronjahmIDs
{
    // Bronjahm
    NPC_CORRUPTED_SOUL_FRAGMENT = 36535,
    NPC_SOULGUARD_REAPER = 36499,
    NPC_WELL_OF_SOULS = 36536,

    SPELL_CORRUPT_SOUL          = 68839,
    SPELL_SOULSTORM_VISUAL      = 68870,
    SPELL_SOULSTORM_VISUAL2     = 68904,
    SPELL_SOULSTORM             = 68872,
    SPELL_FEAR_WARD = 6346,
    SPELL_TREMOR_TOTEM          = 8143,

    // Devourer of Souls
    SPELL_PHANTOM_BLAST         = 68982,
    SPELL_PHANTOM_BLAST_H       = 70322,
    SPELL_WAILING_SOULS         = 68899,
    SPELL_WAILING_SOULS_TARGETING = 68912,
    SPELL_WAILING_SOULS_PERIODIC   = 68875,
    SPELL_WAILING_SOULS_PERIODIC_2 = 68876,
};

class MoveFromBronjahmTrigger : public Trigger
{
public:
    MoveFromBronjahmTrigger(PlayerbotAI* botAI) : Trigger(botAI, "move from bronjahm") {}
    bool IsActive() override;
};

class SwitchToSoulFragment : public Trigger
{
public:
    SwitchToSoulFragment(PlayerbotAI* botAI) : Trigger(botAI, "switch to soul fragment") {}
    bool IsActive() override;
};

class BronjahmPositionTrigger : public Trigger
{
public:
    BronjahmPositionTrigger(PlayerbotAI* botAI) : Trigger(botAI, "bronjahm position") {}
    bool IsActive() override;
};

// From his teleport at 35% to his death: rooted in the middle, Soulstorm outside 10 yd, Fear inside it.
bool BronjahmStormPhase(Unit* boss);

class BronjahmTremorTotemTrigger : public Trigger
{
public:
    BronjahmTremorTotemTrigger(PlayerbotAI* botAI) : Trigger(botAI, "bronjahm tremor totem") {}
    bool IsActive() override;
};

class BronjahmFearWardTrigger : public Trigger
{
public:
    BronjahmFearWardTrigger(PlayerbotAI* botAI) : Trigger(botAI, "bronjahm fear ward") {}
    bool IsActive() override;
};

// Soulguard Reaper's Frost Nova (heroic 70209): instant, damage to everyone within 15 yd of him.
float constexpr REAPER_NOVA_RADIUS = 15.0f;
bool ReaperNovaReaches(Player* bot, float x, float y, float margin);

class ReaperFrostNovaTrigger : public Trigger
{
public:
    ReaperFrostNovaTrigger(PlayerbotAI* botAI) : Trigger(botAI, "reaper frost nova") {}
    bool IsActive() override;
};

class DevourerOfSoulsTrigger : public Trigger
{
public:
    DevourerOfSoulsTrigger(PlayerbotAI* botAI) : Trigger(botAI, "devourer of souls") {}
    bool IsActive() override;
};

#endif
