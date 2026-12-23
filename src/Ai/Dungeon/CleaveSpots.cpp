/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CleaveSpots.h"

#include <algorithm>
#include <cmath>
#include <list>

#include "Creature.h"
#include "Log.h"
#include "Map.h"
#include "Playerbots.h"

namespace
{
constexpr float FRONT_YARD_COST = 4.0f;    // a yard walked through a front, in yards of detour
constexpr float OTHER_BACK_COST = 5.0f;    // the back of an add that is not the bot's target
constexpr float OPEN_GROUND_COST = 10.0f;  // a safe spot at nobody's back
constexpr float FRONT_YARDS_MAX = 2.0f;    // from safe ground it goes round rather than through more than this
constexpr float THROUGH_HEALTH = 70.0f;    // a Cleave takes a fifth of the rogue, and up to three swing
constexpr float ROUND_RADIUS = 13.5f;      // the way round the victim, its 30 degree chords 13 yd off him
constexpr float REPOSITION_RANGE = 25.0f;  // from the bot, but for its own target's back: 29-34 yd off it stood 12-20 s
}  // namespace

std::vector<Cleave> GetCleaves(Player* bot, std::initializer_list<uint32> entries)
{
    std::vector<Cleave> cleaves;
    for (uint32 entry : entries)
    {
        std::list<Creature*> attackers;
        bot->GetCreatureListWithEntryInGrid(attackers, entry, 40.0f);
        for (Creature* attacker : attackers)
        {
            Unit* victim = attacker->GetVictim();
            if (!attacker->IsAlive() || !attacker->IsInCombat() || !victim || victim == bot)
                continue;
            Position stance = attacker->GetPosition();
            if (!attacker->IsWithinMeleeRange(victim))
            {
                float const facing = attacker->GetAngle(victim);
                float const contact = attacker->GetCombatReach() + victim->GetCombatReach();
                stance.Relocate(victim->GetPositionX() - contact * std::cos(facing),
                                victim->GetPositionY() - contact * std::sin(facing), victim->GetPositionZ(), facing);
            }
            cleaves.push_back({ attacker, victim, stance });
        }
    }
    return cleaves;
}

bool InCleaveJump(std::vector<Cleave> const& cleaves, Position const& point)
{
    for (Cleave const& cleave : cleaves)
        if (point.GetExactDist2d(cleave.victim) < CLEAVE_JUMP_REACH && cleave.stance.HasInArc(float(M_PI), &point))
            return true;
    return false;
}

std::vector<Position> GetBackSpots(Player* bot, Cleave const& cleave)
{
    std::vector<Position> spots;
    float const contact = cleave.attacker->GetCombatReach() + bot->GetCombatReach();
    for (float side : { 0.75f, 1.0f, 1.25f })
    {
        float const angle = cleave.stance.GetOrientation() + side * float(M_PI);
        spots.emplace_back(cleave.stance.GetPositionX() + contact * std::cos(angle),
                           cleave.stance.GetPositionY() + contact * std::sin(angle), cleave.stance.GetPositionZ());
    }
    return spots;
}

std::vector<Position> GetSideSpots(Player* bot, Unit* target)
{
    std::vector<Position> spots;
    float const contact = bot->GetMeleeRange(target) - 1.0f;
    for (uint32 i = 0; i < 12; ++i)
        spots.emplace_back(target->GetPositionX() + contact * std::cos(i * float(M_PI) / 6.0f),
                           target->GetPositionY() + contact * std::sin(i * float(M_PI) / 6.0f),
                           target->GetPositionZ());
    return spots;
}

bool MeleeMustReposition(Player* bot, Unit* target, std::vector<Cleave> const& cleaves)
{
    if (InCleaveJump(cleaves, *bot))
        return true;
    return target && !bot->IsWithinMeleeRange(target) &&
           (InCleaveJump(cleaves, *target) ||
            std::any_of(cleaves.begin(), cleaves.end(),
                        [&](Cleave const& cleave) { return cleave.attacker == target; }));
}

float GetStandingArc(Position const& at, std::vector<Creature*> const& attackers)
{
    std::vector<float> angles;
    for (Creature* attacker : attackers)
        angles.push_back(at.GetAngle(attacker));
    std::sort(angles.begin(), angles.end());
    // All round but for the widest gap between two neighbours.
    float gap = 0.0f;
    for (size_t i = 0; i < angles.size(); ++i)
        gap = std::max(gap, i ? angles[i] - angles[i - 1] : angles.front() + 2.0f * float(M_PI) - angles.back());
    return 2.0f * float(M_PI) - gap;
}

bool MeleeToBackAction::MeleeToBack(std::vector<Cleave> const& cleaves,
                                    std::function<bool(Position const&)> const& inBounds)
{
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!MeleeMustReposition(bot, target, cleaves))
        return false;

    LastMovement& last = AI_VALUE(LastMovement&, "last movement");
    bool const underway = last.issuer == getName() && IsWaitingForLastMove(MovementPriority::MOVEMENT_FORCED);
    if (underway && !InCleaveJump(cleaves, Position(last.lastMoveToX, last.lastMoveToY, last.lastMoveToZ)))
        return false;

    // Yards of the straight way inside a front.
    auto const frontYards = [&](Position const& from, Position const& to)
    {
        float yards = 0.0f;
        float const length = from.GetExactDist2d(&to);
        for (float yard = 1.0f; yard < length; yard += 1.0f)
        {
            float const part = yard / length;
            Position const step(from.GetPositionX() + (to.GetPositionX() - from.GetPositionX()) * part,
                                from.GetPositionY() + (to.GetPositionY() - from.GetPositionY()) * part,
                                from.GetPositionZ());
            if (InCleaveJump(cleaves, step))
                yards += 1.0f;
        }
        return yards;
    };
    // Reached by a straight walk; its height is set to the ground there.
    auto const walkable = [&](Position const& from, Position& to)
    {
        float x = to.GetPositionX();
        float y = to.GetPositionY();
        float z = to.GetPositionZ();
        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, from.GetPositionX(), from.GetPositionY(),
                                                            from.GetPositionZ(), x, y, z) ||
            to.GetExactDist2d(x, y) > 1.0f)
            return false;
        to.Relocate(x, y, z);
        return true;
    };
    auto const go = [&](Position const& to, char const* how)
    {
        if (!sPlayerbotAIConfig.LogInGroupOnly)
            LOG_DEBUG("playerbots", "melee-back bot={} dist={:.1f} how={} redirect={}", bot->GetName(),
                      bot->GetExactDist2d(&to), how, underway);
        // Its spot went bad on the way: a forced move would wait out the old one.
        if (underway)
            last.clear();
        return MoveTo(bot->GetMapId(), to.GetPositionX(), to.GetPositionY(), to.GetPositionZ(), false, false, false,
                      true, MovementPriority::MOVEMENT_FORCED);
    };

    struct Spot
    {
        float cost;
        Position position;
    };
    std::vector<Spot> spots;
    auto const allowed = [&](Position const& spot) { return inBounds(spot) && !InCleaveJump(cleaves, spot); };
    auto const add = [&](float x, float y, float z, float cost)
    {
        Position const spot(x, y, z);
        if ((cost == 0.0f || bot->GetExactDist2d(x, y) <= REPOSITION_RANGE) && allowed(spot))
            spots.push_back({ cost + bot->GetExactDist2d(x, y) + FRONT_YARD_COST * frontYards(*bot, spot), spot });
    };

    bool const inFront = InCleaveJump(cleaves, *bot);
    Unit* victim = nullptr;
    for (Cleave const& cleave : cleaves)
    {
        if (cleave.attacker == target)
            victim = cleave.victim;
        // Out of the fronts it only moves to reach its own target.
        else if (!inFront)
            continue;
        for (Position const& spot : GetBackSpots(bot, cleave))
            add(spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ(),
                cleave.attacker == target ? 0.0f : OTHER_BACK_COST);
    }
    // It has no front of its own but stands in another's: any side of it out of them, from the edge of melee range. Up
    // against a ghoul at an abomination's feet is inside the abomination (hor lpass74).
    bool const beside = !victim && target && !bot->IsWithinMeleeRange(target) && InCleaveJump(cleaves, *target);
    if (beside)
    {
        for (Cleave const& cleave : cleaves)
            if (!victim || target->GetExactDist2d(cleave.victim) < target->GetExactDist2d(victim))
                victim = cleave.victim;
        for (Position const& spot : GetSideSpots(bot, target))
            add(spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ(), 0.0f);
    }
    if (inFront)
        for (float radius : { 4.0f, 8.0f, 12.0f })
            for (uint32 i = 0; i < 12; ++i)
                add(bot->GetPositionX() + radius * std::cos(i * float(M_PI) / 6.0f),
                    bot->GetPositionY() + radius * std::sin(i * float(M_PI) / 6.0f), bot->GetPositionZ(),
                    OPEN_GROUND_COST);
    std::sort(spots.begin(), spots.end(), [](Spot const& a, Spot const& b) { return a.cost < b.cost; });

    for (Spot& spot : spots)
    {
        // Waiting at the back of one still running in.
        if (!inFront && bot->GetExactDist2d(&spot.position) < 1.0f)
            return false;
        if ((inFront || frontYards(*bot, spot.position) <= FRONT_YARDS_MAX) && walkable(*bot, spot.position))
            return go(spot.position, inFront ? "out" : "back");
    }

    // Its target's back is across a front: round the victim, the shorter way, one leg at a time.
    float shortest = 0.0f;
    Position first;
    for (float turn : { float(M_PI) / 6.0f, -float(M_PI) / 6.0f })
    {
        if (inFront || spots.empty())
            break;
        float const start = victim->GetAngle(bot);
        Position at = bot->GetPosition();
        Position leg;
        float length = 0.0f;
        bool arrives = false;
        for (uint32 i = 1; i <= 6 && !arrives; ++i)
        {
            Position next(victim->GetPositionX() + ROUND_RADIUS * std::cos(start + i * turn),
                          victim->GetPositionY() + ROUND_RADIUS * std::sin(start + i * turn), at.GetPositionZ());
            if (!allowed(next) || frontYards(at, next) > FRONT_YARDS_MAX || !walkable(at, next))
                break;
            length += at.GetExactDist2d(&next);
            if (i == 1)
                leg = next;
            at = next;
            arrives = std::any_of(spots.begin(), spots.end(), [&](Spot const& spot)
            {
                Position back = spot.position;
                return frontYards(at, back) <= FRONT_YARDS_MAX && walkable(at, back);
            });
        }
        if (arrives && (shortest == 0.0f || length < shortest))
        {
            shortest = length;
            first = leg;
        }
    }
    if (shortest > 0.0f)
        return go(first, "round");
    // No way round, mostly for walls: straight through, 2 s in a front, not 20-30 s outside it (hor lpass67, wpass67).
    // Not for a target that only stands in another's front.
    if (!inFront && !beside && bot->GetHealthPct() > THROUGH_HEALTH)
        for (Spot& spot : spots)
            if (walkable(*bot, spot.position))
                return go(spot.position, "through");
    // Too hurt for that, or its target's every back is in another's front until the tank has gathered them.
    if (!sPlayerbotAIConfig.LogInGroupOnly)
        LOG_DEBUG("playerbots", "melee-back bot={} waits front={} spots={}", bot->GetName(), inFront, spots.size());
    return false;
}
