/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "AKTriggers.h"
#include "AiObjectContext.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "Playerbots.h"
#include "MoveSpline.h"
#include "Spell.h"
#include "Timer.h"

#include <algorithm>
#include <array>
#include <mutex>
#include <unordered_map>
#include <cmath>
#include <limits>
#include "ThreatHelpers.h"

Unit* NearestFlameSphere(Player* bot, float range)
{
    Unit* nearest = nullptr;
    for (uint32 entry : {NPC_FLAME_SPHERE_1, NPC_FLAME_SPHERE_2, NPC_FLAME_SPHERE_3})
        if (Creature* sphere = bot->FindNearestCreature(entry, range))
            if (!nearest || bot->GetDistance(sphere) < bot->GetDistance(nearest))
                nearest = sphere;
    return nearest;
}

// Where the spheres start from and the way the first walks, once they are summoned.
static bool FlameSphereLayout(Player* bot, float& startX, float& startY, float& way)
{
    // Moving: the first one's way straight from its spawn point; the others' turned back by 90 degrees.
    static constexpr std::array<std::pair<uint32, float>, 3> spheres = {{
        {NPC_FLAME_SPHERE_1, 0.0f}, {NPC_FLAME_SPHERE_2, -float(M_PI) / 2.0f}, {NPC_FLAME_SPHERE_3, float(M_PI) / 2.0f}}};
    for (auto const& [entry, turn] : spheres)
    {
        Creature* sphere = bot->FindNearestCreature(entry, TALDARAM_SPHERE_SIGHT);
        if (!sphere || sphere->movespline->Finalized())
            continue;
        // Straight walks of 25 yd (boss_prince_taldaram DATA_SPHERE_DISTANCE): the spawn point is that far back.
        G3D::Vector3 const destination = sphere->movespline->FinalDestination();
        float const heading = std::atan2(destination.y - sphere->GetPositionY(), destination.x - sphere->GetPositionX());
        startX = destination.x - TALDARAM_SPHERE_WALK * std::cos(heading);
        startY = destination.y - TALDARAM_SPHERE_WALK * std::sin(heading);
        way = heading + turn;
        return true;
    }
    return false;
}

// Where his victim stood as he began Conjure Flame Sphere: the first sphere walks straight there (the script keeps that
// position, SetVictimPos), so the way is known before they move. One map's bots share a thread.
struct SphereCast
{
    uint32 instanceId = 0;
    ObjectGuid taldaram;
    float x = 0.0f, y = 0.0f;
    uint32 atMs = 0;
};
static thread_local SphereCast lastSphereCast;

static void ObserveSphereCast(Player* bot)
{
    Creature* taldaram = bot->FindNearestCreature(NPC_TALDARAM_OK, TALDARAM_SPHERE_SIGHT);
    if (!taldaram)
        return;
    Spell* const spell = taldaram->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    Unit* const victim = taldaram->GetVictim();
    if (!spell || spell->m_spellInfo->Id != SPELL_CONJURE_FLAME_SPHERE_OK || !victim)
        return;
    uint32 const now = getMSTime();
    // The first look at this cast: the victim may step away before it ends.
    if (lastSphereCast.instanceId == taldaram->GetInstanceId() && lastSphereCast.taldaram == taldaram->GetGUID() &&
        getMSTimeDiff(lastSphereCast.atMs, now) < TALDARAM_SPHERE_CAST_SAME_MS)
        return;
    lastSphereCast = {taldaram->GetInstanceId(), taldaram->GetGUID(), victim->GetPositionX(), victim->GetPositionY(), now};
}

// The way of still spheres from the cast seen: a way guessed from where the tank stands once they are out sent the
// group to one side, then back through the burn when they set off the other way (runs 2023, 2061).
static bool FlameSphereStillLayout(Player* bot, float& startX, float& startY, float& way)
{
    Creature* first = bot->FindNearestCreature(NPC_FLAME_SPHERE_1, TALDARAM_SPHERE_SIGHT);
    if (!first || !first->movespline->Finalized() || lastSphereCast.instanceId != first->GetInstanceId() ||
        getMSTimeDiff(lastSphereCast.atMs, getMSTime()) > TALDARAM_SPHERE_CAST_VALID_MS)
        return false;
    startX = first->GetPositionX();
    startY = first->GetPositionY();
    way = first->GetAngle(lastSphereCast.x, lastSphereCast.y);
    return true;
}

// Still at their spawn: they sit there 3 s and burn everyone round them once they set off - the group by Taldaram took
// 25k each in 2 s (run 1979). Which way the first one walks is not known yet: it heads for where his victim stood
// when he cast them, and a way guessed from where the tank stands now sent the group to one side, then back through
// the burn when the spheres set off the other way (runs 2023, 2061). Straight out of their reach instead; the way is
// read off the moving spheres after that.
static bool FlameSphereStillAway(Player* bot, float& x, float& y)
{
    Creature* first = bot->FindNearestCreature(NPC_FLAME_SPHERE_1, TALDARAM_SPHERE_SIGHT);
    if (!first || !first->movespline->Finalized())
        return false;
    float const distance = bot->GetExactDist2d(first);
    if (distance >= TALDARAM_SPHERE_STILL_CLEARANCE)
        return false;
    float const angle = distance > 0.5f ? first->GetAngle(bot) : bot->GetOrientation() + float(M_PI);
    // Not off the platform: straight out 30 yd took the mage over its edge to the floor below (run 2068).
    for (float const reach : {TALDARAM_SPHERE_STILL_CLEARANCE, TALDARAM_SPHERE_SAFE_DISTANCE})
    {
        x = first->GetPositionX() + reach * std::cos(angle);
        y = first->GetPositionY() + reach * std::sin(angle);
        float const floor =
            bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, bot->GetPositionZ() + 2.0f, true, 6.0f);
        if (floor > INVALID_HEIGHT && std::fabs(floor - bot->GetPositionZ()) < 3.0f)
            return true;
    }
    return true;
}

// While he casts Conjure Flame Sphere (3 s): they will spawn on him, and the first walks to where his victim stood as
// the cast began. Players move on the cast bar; waiting for the spheres left 3 s to cross up to 22 yd, and a priest
// and a mage still inside 18 yd (Sear Beam's radius) when the burn began died in 2 s (regress-gd-2026-12-12 r2 realm4,
// regress-2026-12-11 r6 realm6).
static bool FlameSphereCastLayout(Player* bot, float& startX, float& startY, float& way)
{
    Creature* taldaram = bot->FindNearestCreature(NPC_TALDARAM_OK, TALDARAM_SPHERE_SIGHT);
    if (!taldaram)
        return false;
    Spell* const spell = taldaram->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    if (!spell || spell->m_spellInfo->Id != SPELL_CONJURE_FLAME_SPHERE_OK ||
        lastSphereCast.instanceId != taldaram->GetInstanceId() || lastSphereCast.taldaram != taldaram->GetGUID() ||
        getMSTimeDiff(lastSphereCast.atMs, getMSTime()) > TALDARAM_SPHERE_CAST_SAME_MS)
        return false;
    startX = taldaram->GetPositionX();
    startY = taldaram->GetPositionY();
    way = taldaram->GetAngle(lastSphereCast.x, lastSphereCast.y);
    return true;
}

bool FlameSphereSafePoint(Player* bot, float& x, float& y, float& z)
{
    // Below the room the burn does not reach; the ramp up to the others takes 8 s and ends in it.
    if (bot->GetPositionZ() < TALDARAM_ROOM_Z - TALDARAM_BELOW_ROOM)
        return false;
    float startX, startY, way;
    if (!FlameSphereLayout(bot, startX, startY, way) && !FlameSphereStillLayout(bot, startX, startY, way) &&
        !FlameSphereCastLayout(bot, startX, startY, way))
    {
        if (!FlameSphereStillAway(bot, x, y))
            return false;
        float const floor = bot->GetMap()->GetHeight(bot->GetPhaseMask(), x, y, bot->GetPositionZ() + 2.0f, true, 6.0f);
        z = floor > INVALID_HEIGHT && std::fabs(floor - bot->GetPositionZ()) < 3.0f ? floor : bot->GetPositionZ();
        return true;
    }
    // Clear of all three ways: 20 yd straight behind the first one's way, or 30 yd out between it and a side one's
    // (21 yd off both; they walk only 25). The nearest of these whose straight way there does not pass their spawn
    // point: the tank, standing where the first one walks, crossed it to reach the back and was burnt (run 1987).
    struct Spot
    {
        float angle;
        float distance;
    };
    static constexpr std::array<Spot, 3> spots = {{{float(M_PI), TALDARAM_SPHERE_SAFE_DISTANCE},
                                                   {float(M_PI) / 4.0f, TALDARAM_SPHERE_DIAGONAL_DISTANCE},
                                                   {-float(M_PI) / 4.0f, TALDARAM_SPHERE_DIAGONAL_DISTANCE}}};
    // The side Taldaram's target goes to, not each one's nearest: he follows the tank, and the one who took another side
    // was 40 yd from the others when his Embrace of the Vampyr came; nobody reached him, the shaman and the mage were
    // drained to death (ak-run-2026-12-13 b9 realms 8 and 3: four went one way, the fifth the other).
    Unit* toward = bot;
    if (Creature* taldaram = bot->FindNearestCreature(NPC_TALDARAM_OK, TALDARAM_SPHERE_SIGHT))
        if (Player* victim = taldaram->GetVictim() ? taldaram->GetVictim()->ToPlayer() : nullptr)
            if (victim != bot && victim->IsAlive() && bot->IsInSameRaidWith(victim))
                toward = victim;
    // Kept once picked: with the tank on the move the nearest side to it changed tick by tick, the others turned back
    // and forth 9 yd from the spawn point and three were burnt together (ak-run-2026-12-13 b12 realm 4). One pick for
    // the group, seen from the target and from the room's floor: picked by each, a priest down the ramp found no
    // floor on the tank's side and one whose straight way there passed the spawn point went to the other, 46 yd off, in
    // 8 of 95 casts. The next Embrace drained that priest to death (hfull871 realm 7).
    struct Picked
    {
        float x, y;
        uint32 ms;
    };
    static std::mutex pickedLock;
    static std::unordered_map<uint32, Picked> picked;  // by instance
    uint32 const now = getMSTime();
    Picked previous{0.0f, 0.0f, 0};
    {
        std::lock_guard<std::mutex> lock(pickedLock);
        auto const it = picked.find(bot->GetInstanceId());
        if (it != picked.end() && getMSTimeDiff(it->second.ms, now) < TALDARAM_SPHERE_KEEP_MS)
            previous = it->second;
    }
    // The point of the straight way from one to a spot that comes nearest to the spawn point.
    auto const nearestPass = [&](Unit* from, float sx, float sy)
    {
        float const dx = sx - from->GetPositionX(), dy = sy - from->GetPositionY();
        float const length2 = dx * dx + dy * dy;
        float const t = length2 > 0.0f ? ((startX - from->GetPositionX()) * dx + (startY - from->GetPositionY()) * dy) /
                                             length2
                                       : 0.0f;
        return std::make_pair(from->GetPositionX() + std::clamp(t, 0.0f, 1.0f) * dx,
                              from->GetPositionY() + std::clamp(t, 0.0f, 1.0f) * dy);
    };
    float best = std::numeric_limits<float>::max();
    float bestZ = TALDARAM_ROOM_Z;
    for (Spot const& spot : spots)
    {
        float const sx = startX + spot.distance * std::cos(way + spot.angle);
        float const sy = startY + spot.distance * std::sin(way + spot.angle);
        // Only onto floor at the room's height (the platform is a game object, which the height search sees): a spot
        // past its edge took all five down to z 1 off the navmesh, and after Taldaram nobody could walk out of there
        // (run 2020, stalled). A spot over no floor costs more than any other, so one is still picked.
        float const floor =
            bot->GetMap()->GetHeight(bot->GetPhaseMask(), sx, sy, TALDARAM_ROOM_Z + 2.0f, true, 6.0f);
        bool const onFloor = floor > INVALID_HEIGHT && std::fabs(floor - TALDARAM_ROOM_Z) < 3.0f;
        auto const [px, py] = nearestPass(toward, sx, sy);
        float const pass = std::hypot(px - startX, py - startY);
        float cost = toward->GetExactDist2d(sx, sy) + (pass < TALDARAM_SPHERE_SPAWN_CLEARANCE ? 1000.0f : 0.0f) +
                     (onFloor ? 0.0f : 2000.0f);
        if (previous.ms && std::hypot(sx - previous.x, sy - previous.y) < TALDARAM_SPHERE_KEEP_DISTANCE)
            cost -= 5000.0f;
        if (cost < best)
        {
            best = cost;
            x = sx;
            y = sy;
            bestZ = onFloor ? floor : TALDARAM_ROOM_Z;
        }
    }
    z = bestZ;
    {
        std::lock_guard<std::mutex> lock(pickedLock);
        picked[bot->GetInstanceId()] = Picked{x, y, now};
    }
    // One's own straight way past the spawn point goes round it.
    auto const [px, py] = nearestPass(bot, x, y);
    if (std::hypot(px - startX, py - startY) < TALDARAM_SPHERE_SPAWN_CLEARANCE &&
        bot->GetExactDist2d(startX, startY) > TALDARAM_SPHERE_SPAWN_CLEARANCE)
    {
        float const along = std::atan2(y - bot->GetPositionY(), x - bot->GetPositionX());
        float const side = std::sin(along - std::atan2(startY - bot->GetPositionY(), startX - bot->GetPositionX())) >= 0.0f
                               ? float(M_PI) / 2.0f
                               : -float(M_PI) / 2.0f;
        x = startX + 1.5f * TALDARAM_SPHERE_SPAWN_CLEARANCE * std::cos(along + side);
        y = startY + 1.5f * TALDARAM_SPHERE_SPAWN_CLEARANCE * std::sin(along + side);
    }
    return true;
}

// On a moving sphere's way (from where it is to where it walks), or within reach of it.
static bool OnFlameSpherePath(Player* bot)
{
    for (uint32 entry : {NPC_FLAME_SPHERE_1, NPC_FLAME_SPHERE_2, NPC_FLAME_SPHERE_3})
    {
        Creature* sphere = bot->FindNearestCreature(entry, TALDARAM_SPHERE_SIGHT);
        if (!sphere || sphere->movespline->Finalized())
            continue;
        G3D::Vector3 const to = sphere->movespline->FinalDestination();
        float const ax = sphere->GetPositionX(), ay = sphere->GetPositionY();
        float const dx = to.x - ax, dy = to.y - ay;
        float const length2 = dx * dx + dy * dy;
        float t = length2 > 0.0f ? ((bot->GetPositionX() - ax) * dx + (bot->GetPositionY() - ay) * dy) / length2 : 0.0f;
        t = std::clamp(t, 0.0f, 1.0f);
        if (bot->GetExactDist2d(ax + t * dx, ay + t * dy) < TALDARAM_SPHERE_PATH_WIDTH)
            return true;
    }
    return false;
}

bool TaldaramFlameSphereTrigger::IsActive()
{
    ObserveSphereCast(bot);
    float x, y, z;
    if (!FlameSphereSafePoint(bot, x, y, z) || bot->GetExactDist2d(x, y) <= 3.0f)
        return false;
    // Spawned and still: everyone near them gets away.
    bool moving = false;
    for (uint32 entry : {NPC_FLAME_SPHERE_1, NPC_FLAME_SPHERE_2, NPC_FLAME_SPHERE_3})
        if (Creature* sphere = bot->FindNearestCreature(entry, TALDARAM_SPHERE_SIGHT))
            moving = moving || !sphere->movespline->Finalized();
    if (!moving)
        return true;
    // The tank takes Taldaram there and melee go with him; casters only step out of a sphere's way and go on.
    // While he drains someone there is no boss to hold out of the way: they go to him, and only a sphere coming at them
    // stops them. Called back to the safe side at every step out of it, the tank would reach him seconds late.
    if (!TaldaramEmbracing(bot) && (botAI->IsTank(bot) || botAI->IsMelee(bot)))
        return true;
    return OnFlameSpherePath(bot);
}

// Taldaram while he drains someone with the Embrace of the Vampyr (55959, heroic 59513): it breaks after 40k damage on
// heroic. He vanishes into it, the bots lost him as a target and hit him for 3k in 5 s instead of 20-50k, and two of
// the group were drained to death (run 2066). As players do: everyone on him at once.
Unit* TaldaramEmbracing(Player* bot)
{
    // As far as he can go for it: he shadowsteps to a random target within 100 yd (boss_prince_taldaram SelectTarget).
    // At 40 yd the tank and the rogue, 45 yd off after dodging a sphere, never saw it; the shaman was drained the full
    // 20 s and died (ak-run-2026-12-13 a1 realm3).
    Creature* taldaram = bot->FindNearestCreature(NPC_TALDARAM_OK, TALDARAM_EMBRACE_SIGHT);
    if (!taldaram || !taldaram->IsAlive())
        return nullptr;
    Spell* const channel = taldaram->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
    Spell* const cast = taldaram->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    for (Spell* spell : {channel, cast})
        if (spell && (spell->m_spellInfo->Id == SPELL_EMBRACE_OF_THE_VAMPYR_OK ||
                      spell->m_spellInfo->Id == SPELL_EMBRACE_OF_THE_VAMPYR_H_OK))
            return bot->IsValidAttackTarget(taldaram) ? taldaram : nullptr;
    return nullptr;
}

Unit* CastingSpellFlinger(Player* bot)
{
    if (!bot->IsInCombat())
        return nullptr;
    std::list<Creature*> flingers;
    bot->GetCreatureListWithEntryInGrid(flingers, NPC_SPELL_FLINGER, 30.0f);
    for (Creature* flinger : flingers)
        if (flinger->IsAlive() && flinger->IsInCombat() &&
            (flinger->FindCurrentSpellBySpellId(SPELL_SHADOW_BLAST_N) ||
             flinger->FindCurrentSpellBySpellId(SPELL_SHADOW_BLAST_H)))
            return flinger;
    return nullptr;
}

bool FlingerShadowBlastTrigger::IsActive() { return CastingSpellFlinger(bot); }

bool EyeOfTaldaramDyingTrigger::IsActive()
{
    if (bot->getClass() != CLASS_ROGUE && bot->getClass() != CLASS_PRIEST)
        return false;
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
    {
        Unit* unit = botAI->GetUnit(guid);
        // Shadowfury reaches 10 yd round the eye; 25% leaves a tick or two before it dies to the group's damage.
        if (unit && unit->GetEntry() == NPC_EYE_OF_TALDARAM && unit->IsAlive() && unit->GetHealthPct() < 25.0f &&
            bot->GetExactDist(unit) < 12.0f)
            return true;
    }
    return false;
}

bool TaldaramEmbraceTrigger::IsActive()
{
    if (botAI->IsHeal(bot))
        return false;
    // Until the combat engine has him in sight: his Vanish ends the fight for those who do not see him, and with him as
    // their target already they followed the leader round for 6 s and stood by him for 3 more (hfull871 realm 7).
    Unit* taldaram = TaldaramEmbracing(bot);
    return taldaram && (AI_VALUE(Unit*, "current target") != taldaram || botAI->GetState() != BOT_STATE_COMBAT ||
                        !bot->IsWithinLOSInMap(taldaram));
}

Unit* NearestJedogaWorshipper(Player* bot)
{
    std::list<Creature*> worshippers;
    bot->GetCreatureListWithEntryInGrid(worshippers, NPC_TWILIGHT_WORSHIPPER_OK, 40.0f);
    Unit* nearest = nullptr;
    for (Creature* worshipper : worshippers)
    {
        // In sight only: the attack refuses one that is not, and the mage, given one behind the altar, failed nine
        // times out of eleven and stayed on Jedoga (run 2042).
        if (!worshipper->IsAlive() || !worshipper->IsInCombat() || !bot->IsValidAttackTarget(worshipper) ||
            !bot->IsWithinLOSInMap(worshipper))
            continue;
        // The most hurt one, so everyone ends on the same: each on its nearest, the DPS spread over nine worshippers,
        // switched as the nearest changed and killed none before the group fell (run 2036).
        if (!nearest || worshipper->GetHealthPct() < nearest->GetHealthPct() ||
            (worshipper->GetHealthPct() == nearest->GetHealthPct() &&
             bot->GetDistance(worshipper) < bot->GetDistance(nearest)))
            nearest = worshipper;
    }
    return nearest;
}

bool JedogaWorshipperTrigger::IsActive()
{
    if (botAI->IsTank(bot) || botAI->IsHeal(bot))
        return false;
    if (!FindThreatTarget(bot, "jedoga shadowseeker"))
        return false;
    // On one already: stay on it until it dies.
    Unit* current = AI_VALUE(Unit*, "current target");
    if (current && current->IsAlive() && current->GetEntry() == NPC_TWILIGHT_WORSHIPPER_OK)
        return false;
    return NearestJedogaWorshipper(bot) != nullptr;
}

bool NadoxGuardianTrigger::IsActive()
{
    if (PlayerbotAI::IsHeal(bot)) { return false; }

    return FindThreatTarget(bot, "elder nadox") && FindThreatTarget(bot, "ahn'kahar guardian");
}

bool JedogaVolunteerTrigger::IsActive()
{
    if (!FindThreatTarget(bot, "jedoga shadowseeker")) { return false; }

    GuidVector targets = AI_VALUE(GuidVector, "possible targets no los");

    for (auto i = targets.begin(); i != targets.end(); ++i)
    {
        Unit* unit = botAI->GetUnit(*i);
        if (unit && unit->GetEntry() == NPC_TWILIGHT_VOLUNTEER)
        {
            return true;
        }
    }
    return false;
}

// A launched Shadow Crash, kept until it lands. The missile flies 5 yd a second from the Forgotten One (39 hits in
// 82 casts: the delay was that distance over 5.0 to 0.02 s), 3-10 s, and the caster's next cast replaces it as its
// current spell about 3 s on: seen no more, those who had stepped out walked back under it (25 of 41 hits,
// heroic-unified-2026-12-16 fix20; a1 realm 1, the mage out to 18 yd and back to 8).
struct ShadowCrash
{
    uint32 instance;
    ObjectGuid caster;
    Position centre;
    uint32 landMs;
};
static std::mutex crashLock;
static std::vector<ShadowCrash> crashes;

bool AkAreaCastToDodge(Player* bot, PlayerbotAI* botAI, Position& centre, float& clear)
{
    // The tank does not step out, but what it sees counts: at the pull the others are not fighting yet.
    bool const tank = botAI->IsTank(bot);
    uint32 const now = getMSTime();
    for (ObjectGuid const& guid : botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get())
    {
        Unit* unit = botAI->GetUnit(guid);
        Spell* const spell = unit ? unit->GetCurrentSpell(CURRENT_GENERIC_SPELL) : nullptr;
        if (!spell)
            continue;
        uint32 const id = spell->m_spellInfo->Id;
        if (unit->GetEntry() == NPC_FORGOTTEN_ONE && (id == SPELL_SHADOW_CRASH_N || id == SPELL_SHADOW_CRASH_H))
        {
            // Aimed at a player's place when launched; before that, stepping away is followed by the aim.
            if (!spell->m_targets.HasDst())
                continue;
            Position const dst = spell->m_targets.GetDstPos()->GetPosition();
            std::lock_guard<std::mutex> lock(crashLock);
            bool known = false;
            for (ShadowCrash const& crash : crashes)
                known = known || (crash.instance == bot->GetInstanceId() && crash.caster == unit->GetGUID() &&
                                  crash.centre.GetExactDist2d(dst.GetPositionX(), dst.GetPositionY()) < 0.5f);
            if (!known)
                crashes.push_back({bot->GetInstanceId(), unit->GetGUID(), dst,
                                   now + uint32(unit->GetExactDist(&dst) / SHADOW_CRASH_SPEED * 1000.0f) +
                                       SHADOW_CRASH_MARGIN_MS});
            continue;
        }
        if (tank)
            continue;
        if (unit->GetEntry() == NPC_JEDOGA && (id == SPELL_CYCLONE_STRIKE_N || id == SPELL_CYCLONE_STRIKE_H))
        {
            centre = unit->GetPosition();
            clear = CYCLONE_STRIKE_CLEAR;
        }
        // A Twilight Worshipper's Flamestrike lands where its random target stood at the cast (about 2 s): two on the
        // priest 0.3 s apart and the fire under her did 13k, dead (ak-run-2026-12-13 b12 realm 1, pack 1721).
        else if (unit->GetEntry() == NPC_TWILIGHT_WORSHIPPER_OK &&
                 (id == SPELL_FLAMESTRIKE_N || id == SPELL_FLAMESTRIKE_H))
        {
            if (spell->m_targets.HasDst())
                centre = spell->m_targets.GetDstPos()->GetPosition();
            else if (Unit* aimed = spell->m_targets.GetUnitTarget())
                centre = aimed->GetPosition();
            else
                continue;
            clear = FLAMESTRIKE_CLEAR;
        }
        else
            continue;
        if (bot->GetExactDist2d(centre.GetPositionX(), centre.GetPositionY()) < clear)
            return true;
    }
    if (tank)
        return false;
    std::lock_guard<std::mutex> lock(crashLock);
    std::erase_if(crashes, [now](ShadowCrash const& crash) { return int32(crash.landMs - now) <= 0; });
    for (ShadowCrash const& crash : crashes)
        if (crash.instance == bot->GetInstanceId() &&
            bot->GetExactDist2d(crash.centre.GetPositionX(), crash.centre.GetPositionY()) < SHADOW_CRASH_CLEAR)
        {
            centre = crash.centre;
            clear = SHADOW_CRASH_CLEAR;
            return true;
        }
    return false;
}

bool AkDodgeAreaCastTrigger::IsActive()
{
    Position centre;
    float clear;
    return AkAreaCastToDodge(bot, botAI, centre, clear);
}

// A Darkcaster pulled from the Twilight hall's ledge casts from where it stands as long as it sees the tank. The tank
// stepped out from the hold point to meet the melee of the pack, back into its sight, and once they were dead it stood
// 37 yd from the Darkcaster: too far from the healer at the hold to chase it, and the ranged on the ledge do not go
// down to it, so it cast at the tank for 300 s (ak-run-2026-12-13 b16 realms 1 and 5; 9 of 39 runs it stayed put, in
// 7 a mage happened to be in range). As players do with a caster that will not come: back out of its sight.
bool TwilightDarkcasterStandoffTrigger::IsActive()
{
    if (!botAI->IsTank(bot) || !bot->IsInCombat() ||
        bot->GetExactDist2d(TWILIGHT_HOLD_X, TWILIGHT_HOLD_Y) > TWILIGHT_HOLD_NEAR ||
        bot->GetExactDist2d(TWILIGHT_HOLD_X, TWILIGHT_HOLD_Y) < 2.0f)
        return false;
    bool darkcaster = false;
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsAlive())
            continue;
        if (unit->GetEntry() != NPC_TWILIGHT_DARKCASTER || unit->isMoving() ||
            bot->GetExactDist2d(unit) < DARKCASTER_STANDOFF)
            return false;
        darkcaster = true;
    }
    return darkcaster;
}

bool ShadowCrashTrigger::IsActive()
{
    return FindThreatTarget(bot, "forgotten one") && !PlayerbotAI::IsMelee(bot);
}
