/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_AKTRIGGERS_H
#define PLAYERBOTS_AKTRIGGERS_H

#include "DungeonStrategyUtils.h"
#include "GenericTriggers.h"
#include "PlayerbotAIConfig.h"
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

Unit* TaldaramEmbracing(Player* bot);

class JedogaWorshipperTrigger : public Trigger
{
public:
    JedogaWorshipperTrigger(PlayerbotAI* ai) : Trigger(ai, "jedoga worshipper") {}
    bool IsActive() override;
};

class ShadowCrashTrigger : public Trigger
{
public:
    ShadowCrashTrigger(PlayerbotAI* botAI) : Trigger(botAI, "shadow crash") {}
    bool IsActive() override;
};

#endif
