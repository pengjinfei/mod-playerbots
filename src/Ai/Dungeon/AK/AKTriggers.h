/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_AKTRIGGERS_H
#define PLAYERBOTS_AKTRIGGERS_H

#include "DungeonStrategyUtils.h"
#include "Trigger.h"

enum OldKingdomIDs
{
    // Elder Nadox
    BUFF_GUARDIAN_AURA                 = 56153,

    // Prince Taldaram: the three flame spheres (one per entry), moving out 25 yd from him
    NPC_TALDARAM_OK                    = 29308,
    NPC_FLAME_SPHERE_1                 = 30106,
    NPC_FLAME_SPHERE_2                 = 31686,
    NPC_FLAME_SPHERE_3                 = 31687,

    // Jedoga Shadowseeker
    NPC_TWILIGHT_VOLUNTEER             = 30385,
    NPC_TWILIGHT_WORSHIPPER_OK         = 30111,  // casters she summons round her room when the fight starts

    // Forgotten One(s)
    SPELL_SHADOW_CRASH_N               = 60833,
    SPELL_SHADOW_CRASH_H               = 60848,
    NPC_FORGOTTEN_ONE                  = 30414,

    NPC_JEDOGA                         = 29310,
    NPC_EYE_OF_TALDARAM                = 30285,
    NPC_TWILIGHT_DARKCASTER            = 30319,
    SPELL_CYCLONE_STRIKE_N             = 56855,
    SPELL_CYCLONE_STRIKE_H             = 60030,
    SPELL_FLAMESTRIKE_N                = 56858,  // Twilight Worshipper (smart_scripts 30111)
    SPELL_FLAMESTRIKE_H                = 61568,
};

#define SPELL_SHADOW_CRASH             DUNGEON_MODE(bot, SPELL_SHADOW_CRASH_N, SPELL_SHADOW_CRASH_H)

class NadoxGuardianTrigger : public Trigger
{
public:
    NadoxGuardianTrigger(PlayerbotAI* botAI) : Trigger(botAI, "elder nadox guardian") {}
    bool IsActive() override;
};

class JedogaVolunteerTrigger : public Trigger
{
public:
    JedogaVolunteerTrigger(PlayerbotAI* botAI) : Trigger(botAI, "jedoga volunteer") {}
    bool IsActive() override;
};

// Taldaram's flame spheres spawn on him; one then walks 25 yd towards a target, the other two at +-90 degrees to
// it. Their burn (59509 on heroic) killed four of five standing together in them (Ahn'kahet, runs 1970/1971/1976);
// stepping away from the nearest one did not hold, melee walked straight back to the boss. The side opposite the
// first sphere's way is clear: everyone waits there until they are gone.
constexpr float TALDARAM_SPHERE_SIGHT = 40.0f;
// Flamestrike's 8 yd and a yard of margin.
constexpr float FLAMESTRIKE_CLEAR = 9.0f;
// A side picked for the spheres is kept while a candidate stays this close to it, for as long as one cast lasts.
constexpr float TALDARAM_SPHERE_KEEP_DISTANCE = 8.0f;
constexpr uint32 TALDARAM_SPHERE_KEEP_MS = 12000;
constexpr float TALDARAM_EMBRACE_SIGHT = 100.0f; // his Embrace target is picked within 100 yd
constexpr float TALDARAM_ROOM_Z = 11.0f;     // his room's floor; he himself may stand on the ramp, down to z 4.7
constexpr float TALDARAM_BELOW_ROOM = 8.0f;  // this far under it is the lower floor
constexpr float TALDARAM_STEP_RANGE = 12.0f;     // no path left this close: his platform's edge, straight on
constexpr uint32 SPELL_EMBRACE_OF_THE_VAMPYR_OK = 55959;
constexpr uint32 SPELL_CONJURE_FLAME_SPHERE_OK = 55931;
constexpr uint32 TALDARAM_SPHERE_CAST_SAME_MS = 5000;   // looks at his cast within this long are the same cast
constexpr uint32 TALDARAM_SPHERE_CAST_VALID_MS = 10000; // a cast seen this long ago still gives the still spheres' way
constexpr uint32 SPELL_EMBRACE_OF_THE_VAMPYR_H_OK = 59513;
constexpr float TWILIGHT_LEDGE_MIN_X = 470.0f;  // the ledge over the Twilight floor (z -24) the group waits on
constexpr float TWILIGHT_LEDGE_MAX_X = 515.0f;
constexpr float TWILIGHT_LEDGE_MIN_Y = -815.0f;
constexpr float TWILIGHT_LEDGE_MAX_Y = -780.0f;
constexpr float TWILIGHT_LEDGE_MIN_Z = -27.0f;
constexpr float TWILIGHT_LEDGE_DROP = 4.0f;     // a target this far below is on the floor
constexpr float JEDOGA_KNEELING_CLEARANCE = 25.0f;  // melee keep a target this far from a worshipper not yet fighting
constexpr float TALDARAM_SPHERE_SAFE_DISTANCE = 20.0f;  // from where they spawned: their burn reached 16 yd (run 1983)
constexpr float TALDARAM_SPHERE_WALK = 25.0f;           // how far each walks
constexpr float TALDARAM_SPHERE_DIAGONAL_DISTANCE = 30.0f;  // out between two of their ways
constexpr float TALDARAM_SPHERE_SPAWN_CLEARANCE = 8.0f;     // a way to safety passing their spawn closer than this burns
constexpr float TALDARAM_SPHERE_STILL_CLEARANCE = 30.0f;    // out from still spheres: at 20 yd their burn still reached (run 2063)
constexpr float TALDARAM_SPHERE_PATH_WIDTH = 18.0f;     // this close to a sphere's way is in it
Unit* NearestFlameSphere(Player* bot, float range);
// The point to wait at while the spheres walk, or false while their way is not known yet (not moving).
bool FlameSphereSafePoint(Player* bot, float& x, float& y, float& z);

class TaldaramFlameSphereTrigger : public Trigger
{
public:
    TaldaramFlameSphereTrigger(PlayerbotAI* ai) : Trigger(ai, "taldaram flame sphere") {}
    bool IsActive() override;
};

// The worshippers Jedoga summons round her room join the fight casting Fireball and Flamestrike: 210k of the
// damage taken in her fight, three times hers (runs 1993/1994). The nearest one fighting the group, for DPS.
Unit* NearestJedogaWorshipper(Player* bot);

class TaldaramEmbraceTrigger : public Trigger
{
public:
    TaldaramEmbraceTrigger(PlayerbotAI* ai) : Trigger(ai, "taldaram embrace") {}
    bool IsActive() override;
};

// A rogue beside an Eye of Taldaram about to die: it casts Shadowfury as it dies (smart_scripts 30285 event 6, 61463),
// two dying together did 15k to the rogue in one go, four times (ak-run-2026-12-13 b4 r8, b5 r6, b10 r2, b11 r8).
// The priest too: walked onto the tank to see it, it stood 2 and 6 yd from two Eyes and died to both (heroic-unified
// u1 realm 6); 31 Shadowfury hits on the priest in 29 runs.
class EyeOfTaldaramDyingTrigger : public Trigger
{
public:
    EyeOfTaldaramDyingTrigger(PlayerbotAI* ai) : Trigger(ai, "eye of taldaram dying") {}
    bool IsActive() override;
};

Unit* TaldaramEmbracing(Player* bot);

class JedogaWorshipperTrigger : public Trigger
{
public:
    JedogaWorshipperTrigger(PlayerbotAI* ai) : Trigger(ai, "jedoga worshipper") {}
    bool IsActive() override;
};

// An area cast on its way that will land where a non-tank stands: a Forgotten One's Shadow Crash (missile 60849,
// 10 yd round the spot it was launched at, ~4 s before it lands) or Jedoga's Cyclone Strike (6 yd round her, 1.5 s
// cast on heroic). Gives the centre and how far from it is clear; the hit reaches a target whose edge is in range.
constexpr float SHADOW_CRASH_CLEAR = 13.0f;
constexpr float SHADOW_CRASH_SPEED = 5.0f;         // yd a second, from the caster
constexpr uint32 SHADOW_CRASH_MARGIN_MS = 300;
constexpr float CYCLONE_STRIKE_CLEAR = 10.0f;
bool AkAreaCastToDodge(Player* bot, PlayerbotAI* botAI, Position& centre, float& clear);

class AkDodgeAreaCastTrigger : public Trigger
{
public:
    AkDodgeAreaCastTrigger(PlayerbotAI* botAI) : Trigger(botAI, "ak area cast") {}
    bool IsActive() override;
};

// The Twilight hall's hold point on the ledge above the casters (route 619 packs 1180-1280).
constexpr float TWILIGHT_HOLD_X = 497.3f, TWILIGHT_HOLD_Y = -806.1f, TWILIGHT_HOLD_Z = -24.2f;
constexpr float TWILIGHT_HOLD_NEAR = 25.0f;     // the tank fights its pulls within this of the hold point
constexpr float DARKCASTER_STANDOFF = 30.0f;    // a Darkcaster this far that stands still is casting from its place

class TwilightDarkcasterStandoffTrigger : public Trigger
{
public:
    TwilightDarkcasterStandoffTrigger(PlayerbotAI* botAI) : Trigger(botAI, "twilight darkcaster standoff") {}
    bool IsActive() override;
};

// Ahn'kahar Spell Flinger: Shadow Blast the moment it enters combat and every 23-27 s after (smart_scripts 30278),
// a 6 s cast on its victim.
constexpr uint32 NPC_SPELL_FLINGER = 30278;
constexpr uint32 SPELL_SHADOW_BLAST_N = 56698;
constexpr uint32 SPELL_SHADOW_BLAST_H = 59102;

Unit* CastingSpellFlinger(Player* bot);

class FlingerShadowBlastTrigger : public Trigger
{
public:
    FlingerShadowBlastTrigger(PlayerbotAI* botAI) : Trigger(botAI, "ak flinger blast") {}
    bool IsActive() override;
};

class ShadowCrashTrigger : public Trigger
{
public:
    ShadowCrashTrigger(PlayerbotAI* botAI) : Trigger(botAI, "shadow crash") {}
    bool IsActive() override;
};

#endif
