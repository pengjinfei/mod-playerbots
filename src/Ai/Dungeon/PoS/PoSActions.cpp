/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "PoSActions.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>
#include <tuple>
#include <utility>
#include <vector>

#include "GameObject.h"
#include "MgTShared.h"
#include "EncounterHelpers.h"
#include "Playerbots.h"
#include "PoSTriggers.h"
#include "ThreatHelpers.h"

bool IckAndKrickAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "ick");
    if (!boss)
        return false;

    std::vector<Unit*> orbs;
    bool orb = false;

    // First gather all orbs
    GuidVector npcs1 = AI_VALUE(GuidVector, "nearest hostile npcs");
    for (auto& npc : npcs1)
    {
        Unit* unit = botAI->GetUnit(npc);
        if (unit && unit->IsAlive() && unit->HasAura(SPELL_EXPLODING_ORB_VISUAL))
        {
            orb = true;
            break;
        }
    }

    bool pursuit = bot->HasAura(SPELL_PURSUIT) || (!PlayerbotAI::IsTank(bot) && boss->HasUnitState(UNIT_STATE_CASTING) && boss->FindCurrentSpellBySpellId(SPELL_PURSUIT));
    bool poisonNova = boss->HasUnitState(UNIT_STATE_CASTING) && (boss->FindCurrentSpellBySpellId(SPELL_POISON_NOVA_POS) || boss->FindCurrentSpellBySpellId(SPELL_POISON_NOVA_POS_HC));
    bool explosiveBarrage = orb || (boss->HasUnitState(UNIT_STATE_CASTING) && (boss->FindCurrentSpellBySpellId(SPELL_EXPLOSIVE_BARRAGE_ICK) || boss->FindCurrentSpellBySpellId(SPELL_EXPLOSIVE_BARRAGE_KRICK)));
    bool isTank = PlayerbotAI::IsTank(bot);

    if (pursuit && Pursuit(pursuit, boss))
        return true;

    if (poisonNova && PoisonNova(poisonNova, boss))
        return true;

    if (explosiveBarrage && ExplosiveBarrage(boss))
        return true;

    if (isTank && !pursuit && !poisonNova && !explosiveBarrage)
    {
        if (TankPosition(boss))
            return true;
    }

    return false;
}

bool IckAndKrickAction::TankPosition(Unit* boss)
{
    if (botAI->HasAggro(boss))
    {
        float distance = bot->GetExactDist2d(ICKANDKRICK_TANK_POSITION.GetPositionX(), ICKANDKRICK_TANK_POSITION.GetPositionY());
        if (distance > 7.0f)
        {
            // Calculate direction vector
            float dirX = ICKANDKRICK_TANK_POSITION.GetPositionX() - bot->GetPositionX();
            float dirY = ICKANDKRICK_TANK_POSITION.GetPositionY() - bot->GetPositionY();
            float length = sqrt(dirX * dirX + dirY * dirY);
            dirX /= length;
            dirY /= length;

            // Move in increments of 3.0f
            float moveX = bot->GetPositionX() + dirX * 3.0f;
            float moveY = bot->GetPositionY() + dirY * 3.0f;

            return MoveTo(bot->GetMapId(), moveX, moveY, bot->GetPositionZ(), false, false, false, false, MovementPriority::MOVEMENT_COMBAT);
        }
    }

    return false;
}

bool IckAndKrickAction::Pursuit(bool pursuit, Unit* boss)
{
    if (!pursuit || PlayerbotAI::IsTank(bot))
        return false;

    // Get the tank position as a reference point
    Position tankPosition = ICKANDKRICK_TANK_POSITION;

    float distanceToBoss = bot->GetExactDist2d(boss);

    // If boss is close, move in a circular pattern
    if (distanceToBoss < 20.0f)
    {
        float x = bot->GetPositionX();
        float y = bot->GetPositionY();

        float dx = x - tankPosition.GetPositionX();
        float dy = y - tankPosition.GetPositionY();

        float distance = std::sqrt(dx * dx + dy * dy);
        if (distance > 0)
        {
            dx /= distance;
            dy /= distance;
        }

        // Rotate the vector by 90 degrees to create circular movement
        // (x,y) rotated 90 degrees becomes (-y,x)
        float rotatedX = -dy;
        float rotatedY = dx;

        // Create a target position along the circular path
        // We want to maintain a specific radius from the tank
        float targetRadius = 20.0f;  // 20 feet radius circle around tank

        Position targetPos;
        targetPos.Relocate(tankPosition.GetPositionX() + rotatedX * targetRadius,
                           tankPosition.GetPositionY() + rotatedY * targetRadius, bot->GetPositionZ());

        EncounterHelpers::StandDown(botAI);
        return MoveTo(bot->GetMapId(), targetPos.GetPositionX(), targetPos.GetPositionY(), bot->GetPositionZ(),
                      false, false, false, false, MovementPriority::MOVEMENT_FORCED);

    }

    return false;
}

bool IckAndKrickAction::PoisonNova(bool poisonNova, Unit* boss)
{
    if (!poisonNova)
        return false;

    // The nova reaches 15 yd (70434). An 11 yd step from melee range left every victim 10-14 yd out: 7 deaths in 40
    // heroic runs, each 24-29k at once (pos-run-2026-12-08). Go to a ring well outside it instead, straight out first.
    constexpr float safe = 22.0f;
    if (bot->GetExactDist2d(boss) >= safe - 1.0f)
    {
        // A walk begun before the cast keeps going: the shaman left 36 yd out a second before it and was at 5 yd when
        // it went off (pos_nova r8). Stop it if it ends inside the ring.
        if (bot->movespline && !bot->movespline->Finalized())
        {
            G3D::Vector3 const to = bot->movespline->FinalDestination();
            if (boss->GetExactDist2d(to.x, to.y) < safe)
                bot->StopMoving();
        }
        return true;
    }

    float const away = boss->GetAngle(bot);
    for (float turn : {0.0f, 0.524f, -0.524f, 1.047f, -1.047f, 1.571f, -1.571f, 2.094f, -2.094f, 2.618f, -2.618f, 3.142f})
    {
        float const angle = away + turn;
        float const x = boss->GetPositionX() + safe * std::cos(angle);
        float const y = boss->GetPositionY() + safe * std::sin(angle);
        if (MoveTo(bot->GetMapId(), x, y, bot->GetPositionZ(), false, false, false, false,
                   MovementPriority::MOVEMENT_FORCED))
            return true;
    }
    return MoveAway(boss, safe - bot->GetExactDist2d(boss));
}

bool IckAndKrickAction::ExplosiveBarrage(Unit* boss)
{
    std::vector<Unit*> orbs;
    Unit* closestOrb = nullptr;
    float closestDistance = std::numeric_limits<float>::max();

    GuidVector npcs1 = AI_VALUE(GuidVector, "nearest hostile npcs");
    for (auto& npc : npcs1)
    {
        Unit* unit = botAI->GetUnit(npc);
        if (unit && unit->IsAlive() && unit->HasAura(SPELL_EXPLODING_ORB_VISUAL))
        {
            orbs.push_back(unit);
            float dist = bot->GetDistance(unit);
            if (dist < closestDistance)
            {
                closestDistance = dist;
                closestOrb = unit;
            }
        }
    }

    if (!orbs.empty() && closestOrb && bot->GetExactDist2d(closestOrb) < 7.0f)
    {
        // Get player positions to avoid moving toward them
        std::vector<Position> playerPositions;
        Group* group = bot->GetGroup();
        if (group)
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                if (Player* member = ref->GetSource())
                {
                    if (member != bot && member->IsAlive() && bot->GetMap() == member->GetMap() &&
                        bot->GetExactDist2d(member) < 20.0f)
                    {
                        playerPositions.push_back(member->GetPosition());
                    }
                }
            }
        }

        // Calculate several potential escape positions
        bool const isTank = PlayerbotAI::IsTank(bot);
        const int NUM_ANGLES = 16;  // Check 16 different directions
        const float SAFE_DISTANCE = 7.0f;
        const float MAX_BOSS_DISTANCE = 30.0f;  // Maximum allowed distance from boss
        const float ANGLE_INCREMENT = 2 * M_PI / NUM_ANGLES;

        Position bestPos;
        bool foundValidPos = false;
        std::tuple<bool, bool, float> bestRank;

        for (int i = 0; i < NUM_ANGLES; i++)
        {
            float angle = i * ANGLE_INCREMENT;
            Position potentialPos;
            potentialPos.Relocate(bot->GetPositionX() + SAFE_DISTANCE * cos(angle),
                                  bot->GetPositionY() + SAFE_DISTANCE * sin(angle),
                                  bot->GetPositionZ());

            // Check if position is valid (not in a wall)
            if (!bot->IsWithinLOS(potentialPos.GetPositionX(), potentialPos.GetPositionY(),
                                  potentialPos.GetPositionZ()))
                continue;

            // Check if position is within maximum allowed distance from boss
            if (boss && boss->GetDistance2d(potentialPos.GetPositionX(), potentialPos.GetPositionY()) > MAX_BOSS_DISTANCE)
                continue;

            // Score this position based on:
            // 1. Distance from all orbs (farther is better)
            // 2. Distance from other players (farther is better)
            // 3. Distance from boss (closer is better, but still safe)
            float score = 0.0f;

            // The shed is 30.6 yd from the tank spot. Leave a step for the return walk, which can cut
            // through it and stack the next barrage on the tank and healer (pos-ambush a1 r3).
            bool const nearTankSpot = isTank && ICKANDKRICK_TANK_POSITION.GetExactDist2d(potentialPos) <= 23.0f;
            // A 7 yd step with both ends 7 yd from the shed stays at least 6 yd from its center
            // (corners at 4.8 yd). Inside, the shaman bounced between the walls for three blasts (b1 r8).
            bool const outside = potentialPos.GetExactDist2d(809.49f, 132.04f) >= SAFE_DISTANCE;
            bool clear = true;
            float minOrbDist = std::numeric_limits<float>::max();
            for (Unit* orb : orbs)
            {
                if (clear && orb->GetExactDist2d(potentialPos) <= 6.0f)  // Explosive Barrage (70433)
                    clear = false;
                float orbDist = orb->GetDistance2d(potentialPos.GetPositionX(), potentialPos.GetPositionY());
                minOrbDist = std::min(minOrbDist, orbDist);
            }
            score += minOrbDist * 2.0f;  // Weight orb distance more heavily

            // Check distance from other players
            for (Position const& playerPos : playerPositions)
            {
                float playerDist = sqrt(pow(potentialPos.GetPositionX() - playerPos.GetPositionX(), 2) +
                                        pow(potentialPos.GetPositionY() - playerPos.GetPositionY(), 2));
                score += std::min(playerDist, 10.0f);  // Cap player distance contribution
            }

            // Factor in proximity to boss (closer is better, as long as we're safe from orbs)
            if (boss)
            {
                float bossDist = boss->GetDistance2d(potentialPos.GetPositionX(), potentialPos.GetPositionY());
                // Add points for being closer to boss (inverse relationship)
                // but only if we're safely away from orbs
                if (minOrbDist > SAFE_DISTANCE)
                {
                    score += (MAX_BOSS_DISTANCE - bossDist) * 0.5f;
                }
            }

            auto const rank = std::make_tuple(clear && outside, clear && nearTankSpot, score);
            if (!foundValidPos || rank > bestRank)
            {
                bestRank = rank;
                bestPos = potentialPos;
                foundValidPos = true;
            }
        }

        // If we found a valid position, move there
        if (foundValidPos)
        {
            EncounterHelpers::StandDown(botAI);
            return MoveTo(bot->GetMapId(), bestPos.GetPositionX(), bestPos.GetPositionY(), bot->GetPositionZ(), false,
                          false, false, true, MovementPriority::MOVEMENT_COMBAT);
        }
        else
        {
            return FleePosition(closestOrb->GetPosition(), 7.0f, 250U);
        }
    }

    return false;
}

bool AttackColdwraithAction::Execute(Event /*event*/)
{
    Unit* nearest = nullptr;
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
    {
        Unit* unit = botAI->GetUnit(guid);
        if (unit && unit->GetEntry() == NPC_WRATHBONE_COLDWRAITH && unit->IsAlive() &&
            (!nearest || bot->GetDistance(unit) < bot->GetDistance(nearest)))
            nearest = unit;
    }
    return nearest && Attack(nearest);
}

namespace
{
constexpr float WARRIOR_SPAWN_X = 1061.0f, WARRIOR_SPAWN_Y = 103.0f;  // where the general summons them
constexpr float WARRIOR_LANE_X = 1052.0f, WARRIOR_LANE_Y = 123.0f;    // where the Warriors meet the slaves
constexpr float WARRIOR_KEEP_AWAY = 24.0f;  // the Warriors took players 13-21 yd from their walk

// Distance from (x, y) to the Fallen Warriors' whole walk, spawn to lane.
float WarriorWalkDistance(float x, float y)
{
    float const wx = WARRIOR_LANE_X - WARRIOR_SPAWN_X, wy = WARRIOR_LANE_Y - WARRIOR_SPAWN_Y;
    float const t = std::clamp(((x - WARRIOR_SPAWN_X) * wx + (y - WARRIOR_SPAWN_Y) * wy) / (wx * wx + wy * wy), 0.0f, 1.0f);
    return std::hypot(x - (WARRIOR_SPAWN_X + t * wx), y - (WARRIOR_SPAWN_Y + t * wy));
}

// Patches the way from (fx, fy) to (x, y) leads into, or deeper into when it starts inside; -1 when (x, y) is in one.
int PatchesOnTheWay(std::vector<Position> const& patches, float fx, float fy, float x, float y)
{
    constexpr float clear = ICY_BLAST_CLEAR + 0.5f;
    int count = 0;
    for (Position const& p : patches)
    {
        if (p.GetExactDist2d(x, y) < clear)
            return -1;
        float const sx = x - fx, sy = y - fy;
        float const t = std::clamp(((p.GetPositionX() - fx) * sx + (p.GetPositionY() - fy) * sy) /
                                       std::max(sx * sx + sy * sy, 0.01f), 0.0f, 1.0f);
        if (p.GetExactDist2d(fx + t * sx, fy + t * sy) < std::min(clear, p.GetExactDist2d(fx, fy) - 0.5f))
            ++count;
    }
    return count;
}

// The first leg of the shortest way round every patch to within `reach` of `center`, searched on a 3 yd grid; false
// when there is none of up to `longest` yd. With one corner at most the healer found no way in 276 of 1039 seconds,
// though 260 had one, and went for the ice: "rimefang icy blast" took her back out each time, for 45 s until the tank
// died 56 yd off (hfull1145 realm 3).
bool FirstLegRoundPatches(Player* bot, std::vector<Position> const& patches, Unit* center, float reach, bool melee,
                          float longest, float& tx, float& ty)
{
    constexpr float cell = 3.0f;
    constexpr int half = 24;  // 72 yd each way
    constexpr int width = 2 * half + 1;
    constexpr int start = half * width + half;
    constexpr float clear = ICY_BLAST_CLEAR + 0.5f;
    float const bx = bot->GetPositionX(), by = bot->GetPositionY(), bz = bot->GetPositionZ();
    auto const iceAt = [&](float x, float y)
    {
        float nearest = std::numeric_limits<float>::max();
        for (Position const& p : patches)
            nearest = std::min(nearest, p.GetExactDist2d(x, y));
        return nearest;
    };
    auto const at = [&](int node)
    { return std::make_pair(bx + (node % width - half) * cell, by + (node / width - half) * cell); };
    float const onTheWay = std::min(clear, iceAt(bx, by) - 0.5f);
    if (iceAt(center->GetPositionX(), center->GetPositionY()) + reach < clear)
        return false;

    std::vector<float> cost(width * width, std::numeric_limits<float>::max());
    std::vector<int> from(width * width, -1);
    std::priority_queue<std::pair<float, int>, std::vector<std::pair<float, int>>, std::greater<>> open;
    cost[start] = 0.0f;
    open.emplace(0.0f, start);
    while (!open.empty())
    {
        auto const [spent, node] = open.top();
        open.pop();
        if (spent > longest)
            return false;
        if (spent > cost[node])
            continue;
        auto const [x, y] = at(node);
        float const walk = WarriorWalkDistance(x, y);
        if (node != start && center->GetExactDist2d(x, y) <= reach && iceAt(x, y) >= clear &&
            (melee || walk >= WARRIOR_KEEP_AWAY))
        {
            // Straight to the farthest point of it that keeps off the ice.
            for (int leg = node; leg != start; leg = from[leg])
            {
                std::tie(tx, ty) = at(leg);
                if (PatchesOnTheWay(patches, bx, by, tx, ty) == 0 && bot->IsWithinLOS(tx, ty, bz))
                    break;
            }
            return true;
        }
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
            {
                int const column = node % width + dx, row = node / width + dy;
                if ((!dx && !dy) || column < 0 || column >= width || row < 0 || row >= width)
                    continue;
                int const next = row * width + column;
                float const total = spent + cell * std::hypot(float(dx), float(dy));
                if (total >= cost[next])
                    continue;
                auto const [nx, ny] = at(next);
                float const nextWalk = WarriorWalkDistance(nx, ny);
                if (iceAt(nx, ny) < onTheWay || (!melee && nextWalk < WARRIOR_KEEP_AWAY && nextWalk < walk) ||
                    std::fabs(bot->GetMapHeight(nx, ny, bz + 2.0f) - bz) > 3.0f)
                    continue;
                cost[next] = total;
                from[next] = node;
                open.emplace(total, next);
            }
    }
    return false;
}

// The hazard escapes below move at MOVEMENT_FORCED: at MOVEMENT_COMBAT MoveTo refused them while an earlier combat move's
// estimated travel time ran (IsWaitingForLastMove), even after the bot had stopped to cast; 85% of the Icy Blast
// escapes failed and the priest died standing in a patch (pos_toxic r8).
// The nearest spot `clear` yd from every hazard and in sight, within `reach` of `center` where one exists (2 per yd
// beyond it), out to `maxStep` yd. False when there is none. With `icyBlast` no spot nearer the Fallen Warriors' walk
// than the bot already is, inside WARRIOR_KEEP_AWAY: escaping Icy Blast toward it, the priest went 33 -> 19 yd from the
// walk and three Warriors killed it (pos_reach2 r4). Nor one across a patch: 9.7 yd from the middle of one, with Tyrannus
// on its far side, the rogue "escaped" right through it, slowed by 76% (14k, hfull1078 realm 1).
bool NearestClearSpot(Player* bot, std::vector<Position> const& hazards, float clear, Unit* center, float reach,
                      float maxStep, float& tx, float& ty, bool icyBlast = false)
{
    float const bx = bot->GetPositionX(), by = bot->GetPositionY(), bz = bot->GetPositionZ();
    float const walkNow = WarriorWalkDistance(bx, by);
    std::vector<std::tuple<float, float, float>> spots;
    for (float step = 3.0f; step <= maxStep; step += 1.5f)
        for (int i = 0; i < 24; ++i)
        {
            float const angle = i * float(M_PI) / 12.0f;
            float const x = bx + std::cos(angle) * step, y = by + std::sin(angle) * step;
            if (std::any_of(hazards.begin(), hazards.end(),
                            [&](Position const& h) { return h.GetExactDist2d(x, y) < clear; }))
                continue;
            if (icyBlast)
                if (float const walk = WarriorWalkDistance(x, y); walk < WARRIOR_KEEP_AWAY && walk < walkNow)
                    continue;
            float cost = step;
            if (center)
                cost += 2.0f * std::max(0.0f, center->GetExactDist2d(x, y) - reach);
            if (icyBlast)
                cost += 100.0f * PatchesOnTheWay(hazards, bx, by, x, y);
            spots.emplace_back(cost, x, y);
        }
    std::sort(spots.begin(), spots.end());
    // The healer keeps the badly wounded in sight, the tank (`center`) too where a spot sees both. Out of sight she
    // stepped back to see him and out of the ice again for 4 s, and the shaman died at 10% with only the tank healed
    // (hpass1102 realm 1; unhealed 10 of 33 times in 62 runs). Not on Icy Blast: slowed by 76%, a yard costs 0.5 s.
    Unit* wounded = nullptr;
    if (PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot); !icyBlast && botAI && PlayerbotAI::IsHeal(bot))
        wounded = botAI->GetAiObjectContext()->GetValue<Unit*>("party member to heal no los")->Get();
    if (wounded == bot || (wounded && wounded->GetHealthPct() >= sPlayerbotAIConfig.MediumHealth))
        wounded = nullptr;
    // A spot behind the tunnel wall is no way out; check sight only for the best few, up to 5 yd farther to see the
    // wounded.
    std::tuple<float, float, float> const* best = nullptr;
    std::tuple<float, float, float> const* nearest = nullptr;  // against a wall, when there is nothing else
    float limit = 0.0f;
    bool seesWounded = false;
    for (auto const& spot : spots)
    {
        auto const& [cost, x, y] = spot;
        if (best && cost > limit)
            break;
        float z = bz;
        bot->UpdateAllowedPositionZ(x, y, z);
        if (!bot->IsWithinLOS(x, y, z))
            continue;
        if (!nearest)
            nearest = &spot;
        // A yard past it too, not up against the wall: 2 cm from the rock at (1030.2,-110.5) the tank stood on a stone
        // in a cleft where nobody 1 yd away saw him to heal him, down to 8% twice (hpass1122 realms 4 and 6).
        float const step = std::hypot(x - bx, y - by);
        if (!bot->IsWithinLOS(x + (x - bx) / step, y + (y - by) / step, z))
            continue;
        if (!best)
        {
            best = &spot;
            limit = cost + 5.0f;
        }
        if (!wounded)
            break;
        if (!wounded->IsWithinLOS(x, y, z))
            continue;
        bool const seesTank = !center || center->IsWithinLOS(x, y, z);
        if (seesTank || !seesWounded)
            best = &spot;
        seesWounded = true;
        if (seesTank)
            break;
    }
    if (!best)
        best = nearest;
    if (!best)
        return false;
    tx = std::get<1>(*best), ty = std::get<2>(*best);
    return true;
}

float ReachFor(PlayerbotAI* botAI, Player* bot)
{
    if (!PlayerbotAI::IsRanged(bot))
        return 4.0f;
    return (botAI->IsHeal(bot) ? sPlayerbotAIConfig.HealDistance : sPlayerbotAIConfig.SpellDistance) - 2.0f;
}
}  // namespace

bool KrickToxicWasteAction::Execute(Event /*event*/)
{
    std::vector<Position> const pools = ToxicWastePools(bot);
    if (pools.empty())
        return false;
    Unit* center = botAI->IsTank(bot) ? nullptr
                   : botAI->IsHeal(bot) ? AI_VALUE(Unit*, "main tank")
                                        : FindThreatTarget(bot, "ick");
    if (center && (center == bot || !center->IsAlive()))
        center = nullptr;
    float tx, ty;
    if (!NearestClearSpot(bot, pools, TOXIC_WASTE_CLEAR + 0.5f, center, ReachFor(botAI, bot), 12.0f, tx, ty))
        return false;
    return MoveTo(bot->GetMapId(), tx, ty, bot->GetPositionZ(), false, false, false, false,
                  MovementPriority::MOVEMENT_FORCED);
}

// Melee swings and a cast already started would still be copied onto the tank; the multiplier keeps them from starting.
bool OverlordsBrandAction::Execute(Event /*event*/)
{
    bot->InterruptNonMeleeSpells(false);
    bot->AttackStop();
    return true;
}

// Kick, Counterspell, Wind Shear and the like; no stuns (urgency 0).
bool NecrolyteCastAction::Execute(Event /*event*/)
{
    auto casters = CastingNecrolytes(bot);
    // Stop the cast aimed at a vulnerable party member first. A melee interrupt may only reach the other caster.
    auto priority = [this](Creature* caster)
    {
        Spell* spell = caster->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        Unit* target = spell ? spell->m_targets.GetUnitTarget() : nullptr;
        Player* player = target ? target->ToPlayer() : nullptr;
        bool const urgent = player && bot->IsInSameGroupWith(player) &&
                            (!PlayerbotAI::IsTank(player) || player->GetHealthPct() < 40.0f);
        return std::tuple(!urgent, spell ? spell->GetCastTimeRemaining() : 0, bot->GetExactDist(caster));
    };
    std::sort(casters.begin(), casters.end(), [&](Creature* a, Creature* b) { return priority(a) < priority(b); });
    for (Creature* caster : casters)
        if (!MagistersTerrace::CastInterrupt(botAI, caster, 0).empty())
            return true;
    return false;
}

bool CollapsingIcicleAction::Execute(Event /*event*/)
{
    std::vector<Position> const icicles = FallingIcicles(bot);
    if (icicles.empty())
        return false;
    Unit* center = nullptr;
    if (botAI->IsTank(bot))
    {
        // Dodging downhill left the rogue alone with a skeleton that could not descend (pos-ambush a1 r1).
        if (Creature* skeleton = bot->FindNearestCreature(NPC_WRATHBONE_SKELETON, 20.0f))
            if (skeleton->IsInCombat() && skeleton->GetPositionZ() > bot->GetPositionZ() + 3.0f)
                center = skeleton;
    }
    else
        center = botAI->IsHeal(bot) ? AI_VALUE(Unit*, "main tank") : AI_VALUE(Unit*, "current target");
    if (center && (center == bot || !center->IsAlive()))
        center = nullptr;
    float tx, ty;
    if (!NearestClearSpot(bot, icicles, ICICLE_CLEAR + 0.5f, center, ReachFor(botAI, bot), 12.0f, tx, ty))
        return false;
    return MoveTo(bot->GetMapId(), tx, ty, bot->GetPositionZ(), false, false, false, false,
                  MovementPriority::MOVEMENT_FORCED);
}

// The general avoid-aoe steps out of the one patch the bot stands in, by its radius plus a yard, without looking at
// the others: where the patches joined up the bots, slowed by 76%, walked from one into the next and died there
// (pos_wgap r2 priest, 13.5k in 6 s between patches 16 yd apart; pos_glac r6/r7, pos_glac2 r7, pos_wgap r1). Take
// the nearest spot clear of every patch, keeping within range of the fight where one exists.
bool RimefangIcyBlastAction::Execute(Event /*event*/)
{
    std::vector<Position> const patches = IcyBlastPatches(bot);
    if (patches.empty())
        return false;
    // At 1.9 yd/s, detouring to stay in spell range can cost a ranged DPS the next blast (pos-ambush a1 r4).
    Unit* center = botAI->IsHeal(bot) ? EncounterHelpers::GetGroupMainTank(bot)
                   : botAI->IsTank(bot) || PlayerbotAI::IsRanged(bot) ? nullptr
                                                                      : FindThreatTarget(bot, "scourgelord tyrannus");
    if (center && (center == bot || !center->IsAlive()))
        center = nullptr;
    float tx, ty;
    if (!NearestClearSpot(bot, patches, ICY_BLAST_CLEAR + 0.5f, center, ReachFor(botAI, bot), 18.0f, tx, ty, true))
        return false;
    return MoveTo(bot->GetMapId(), tx, ty, bot->GetPositionZ(), false, false, false, false,
                  MovementPriority::MOVEMENT_FORCED);
}

bool TyrannusAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "scourgelord tyrannus");
    if (!boss)
        return false;

    // The tank too: Forceful Smash knocks him ~20 yd and he stayed where he landed, so Tyrannus fought in the Warriors'
    // lane and up to three of them took the tank (both wipes of pos_necro, pos_appr3 r7; the tank took Warrior damage
    // only in runs where he came within 18 yd of their walk). Walking back to the landing side brings Tyrannus along.
    if ((PlayerbotAI::IsRanged(bot) || botAI->IsTank(bot)) && KeepOutOfSlaveFight())
        return true;
    if (botAI->IsTank(bot) ? DragOffPatches(boss) : ApproachAroundPatches(boss))
        return true;

    bool rangedSpread = false;

    if (PlayerbotAI::IsRanged(bot) && boss->HealthBelowPct(99))
        rangedSpread = true;

    if (rangedSpread && RangedSpread(rangedSpread))
        return true;

    // Damage dealers on Tyrannus, not on the Fallen Warriors the general keeps summoning (see TyrannusMultiplier).
    if (PlayerbotAI::IsDps(bot) && AI_VALUE(Unit*, "current target") != boss)
        return Attack(boss);

    return false;
}

// The general keeps summoning Fallen Warriors at (1061,103) that walk to about (1052,123) to fight the freed slaves,
// and they take a player standing within ~16 yd instead. The intro puts everyone in combat while Tyrannus is still
// up in the air, so a healer at the edge of heal range stays where it stood: in both Tyrannus wipes of pos_wait the
// priest stood 13-21 yd from that spot when the Warriors came, they took it, and the tank went over to pick them up
// with Tyrannus in tow. Ranged move out to the landing side while the tank is out of it.
bool TyrannusAction::KeepOutOfSlaveFight()
{
    constexpr float laneX = WARRIOR_LANE_X, laneY = WARRIOR_LANE_Y;
    constexpr float landX = 1017.0f, landY = 169.0f;    // where Tyrannus lands on the tank
    constexpr float rangedKeepAway = WARRIOR_KEEP_AWAY;  // start: the Warriors took players 13-21 yd from there
    // The tank stands further off: Forceful Smash throws him ~20 yd away from Tyrannus, and every landing within 24 yd of
    // the walk (15-24 yd, from 36-40 yd out) brought 6-26k of Warrior damage, two of them before a wipe (pos_toxic2 r2,
    // pos_forced r5); no landing beyond 29 yd did.
    bool const tankSelf = botAI->IsTank(bot);
    float const keepAway = tankSelf ? 44.0f : rangedKeepAway;
    float const parkAt = keepAway + 10.0f;  // stop: dodging an Icy Blast patch (7 yd) from here stays outside keepAway

    if (bot->GetMapId() != 658)
        return false;
    // Distance to their whole walk, spawn to lane: in pos_hoar r3 the intro caught the priest 7 yd from the spawn
    // point, 28 yd from the lane, and the first Warrior took it there.
    if (WarriorWalkDistance(bot->GetPositionX(), bot->GetPositionY()) >= keepAway)
        return false;

    // A tank fighting in there already has the Warriors; a healer kept out of range would only walk back in.
    Unit* tank = AI_VALUE(Unit*, "main tank");
    if (tank && tank != bot && tank->IsAlive() && tank->GetDistance2d(laneX, laneY) < rangedKeepAway)
        return false;

    float const dx = landX - laneX, dy = landY - laneY;
    float const len = std::hypot(dx, dy);
    return MoveTo(bot->GetMapId(), laneX + dx / len * parkAt, laneY + dy / len * parkAt, bot->GetPositionZ(), false, false,
                  false, false, MovementPriority::MOVEMENT_COMBAT);
}

// The tank dodged the patches himself and stopped just clear of them, with Tyrannus, who follows to ~6 yd, on the ice: 31 of
// 148 s a run, and the rogue walked into the slow to reach him (29 runs, 155k of Icy Blast on the rogue; fix31/ice.py).
// Go on to a spot from which he comes to stand clear too, with room for the melee behind him.
bool TyrannusAction::DragOffPatches(Unit* boss)
{
    constexpr float trail = 6.0f;       // where he stops, measured from the tank
    constexpr float bossClear = 11.5f;  // patch reach on a player (8.5) and the melee 3 yd behind him
    if (boss->GetVictim() != bot || boss->IsNonMeleeSpellCast(false))
        return false;
    std::vector<Position> const patches = IcyBlastPatches(bot);
    float const bx = bot->GetPositionX(), by = bot->GetPositionY(), bz = bot->GetPositionZ();
    // Where he ends up with the tank at (x, y), not where he is: he may still be on his way.
    auto bossOnIce = [&](float x, float y, float clear)
    {
        float const dx = boss->GetPositionX() - x, dy = boss->GetPositionY() - y;
        float const dist = std::hypot(dx, dy), part = dist > trail ? trail / dist : 1.0f;
        return std::any_of(patches.begin(), patches.end(), [&](Position const& p)
                           { return p.GetExactDist2d(x + dx * part, y + dy * part) < clear; });
    };
    if (!bossOnIce(bx, by, bossClear))
        return false;

    float const walkNow = WarriorWalkDistance(bx, by);
    for (float step = 3.0f; step <= 24.0f; step += 1.5f)
        for (int i = 0; i < 24; ++i)
        {
            float const angle = i * float(M_PI) / 12.0f;
            float const x = bx + std::cos(angle) * step, y = by + std::sin(angle) * step;
            if (bossOnIce(x, y, bossClear + 0.5f) || PatchesOnTheWay(patches, bx, by, x, y) != 0)
                continue;
            // KeepOutOfSlaveFight walks the tank back out of 44 yd.
            if (float const walk = WarriorWalkDistance(x, y); walk < 45.0f && walk < walkNow)
                continue;
            if (std::fabs(bot->GetMapHeight(x, y, bz + 2.0f) - bz) > 3.0f || !bot->IsWithinLOS(x, y, bz + bot->GetCollisionHeight()))
                continue;
            return MoveTo(bot->GetMapId(), x, y, bz, false, false, false, false, MovementPriority::MOVEMENT_COMBAT);
        }
    return false;
}

// Forceful Smash knocks the tank back and Tyrannus follows, so the ranged end up 30-56 yd away and walk straight back
// through the Icy Blast patches (69628, 7 yd, 60 s, -76% speed, ~2.5k a second): the shaman (16k health) died that way
// three times in pos_conf r8 and pos_merge r4/r7. Go round them to a spot in range. When every way in crosses a patch
// take the one crossing fewest: with "clear or nothing" the bots kept walking straight through a patch field and died
// there 30-56 yd out (pos_dflos r7, pos_dflos2 r1, pos_glac r6/r7, 17-25k of Icy Blast in their last 10 s).
bool TyrannusAction::ApproachAroundPatches(Unit* boss)
{
    bool const healer = botAI->IsHeal(bot);
    // The value "main tank" names nobody beyond 57 yd: with him 58-70 yd off this gave up, and what was left walked the
    // healer straight into the ice, 29 s with the tank down to 21% (lpass1151 realm 3).
    Unit* center = healer ? EncounterHelpers::GetGroupMainTank(bot) : boss;
    if (!center || center == bot || !center->IsAlive())
        return false;
    bool const melee = !healer && !PlayerbotAI::IsRanged(bot);
    float const reach = melee ? ReachFor(botAI, bot)
                              : (healer ? sPlayerbotAIConfig.HealDistance : sPlayerbotAIConfig.SpellDistance) - 4.0f;
    float const dist = bot->GetExactDist2d(center);
    // Melee reach is 5.8 yd between centres.
    if (dist <= reach + (melee ? 1.8f : 3.0f))
        return false;

    std::vector<Position> const patches = IcyBlastPatches(bot);
    if (patches.empty())
        return false;

    float const bx = bot->GetPositionX(), by = bot->GetPositionY();
    auto crossings = [&](float x, float y) { return PatchesOnTheWay(patches, bx, by, x, y); };
    // Melee has to stand where Tyrannus does.
    auto byWarriors = [&](float x, float y) { return !melee && WarriorWalkDistance(x, y) < WARRIOR_KEEP_AWAY; };

    float const toBot = center->GetAngle(bot);
    float bestCost = std::numeric_limits<float>::max(), tx = 0.0f, ty = 0.0f;
    for (float radius : melee ? std::vector<float>{reach, reach + 1.5f}
                              : std::vector<float>{reach, reach - 6.0f, reach - 12.0f})
        for (int step = 0; step <= 12; ++step)
            for (int sign : {1, -1})
            {
                if (step == 0 && sign == -1)
                    continue;
                float const angle = toBot + sign * step * float(M_PI) / 12.0f;
                float const x = center->GetPositionX() + std::cos(angle) * radius;
                float const y = center->GetPositionY() + std::sin(angle) * radius;
                int const crossed = crossings(x, y);
                if (crossed < 0)
                    continue;
                // Not by the Warriors' walk: knocked 54 yd off the tank, the priest took a way round the patches that
                // ended 21 yd from it, and three Warriors killed it; the group wiped (pos_pull r4).
                if (byWarriors(x, y))
                    continue;
                if (crossed == 0 && step == 0 && radius == reach)
                    return false;  // the straight way in is clear: nothing to change
                float const cost = crossed * 100.0f + std::hypot(x - bx, y - by);
                if (cost < bestCost)
                    bestCost = cost, tx = x, ty = y;
            }
    // No straight way in is clear: round them. Grazing one at 9 yd still slowed the priest by 76% for six ticks, and
    // the next blast killed it there (hfull873 realm 2).
    if (bestCost >= 100.0f)
    {
        float longest = std::numeric_limits<float>::max();
        if (melee)
        {
            // Most waits for him to come off the ice are over in 5 s, no need to run far round it. Cut off longer, go
            // all the way: it is 25-75 yd more, but the rogue stood there, or went into the ice and out again, for
            // 20-89 s in 8 of 50 runs.
            uint32 const now = getMSTime();
            if (!iceWaitLastMs || getMSTimeDiff(iceWaitLastMs, now) > 5000)
                iceWaitStartMs = now;
            iceWaitLastMs = now;
            if (getMSTimeDiff(iceWaitStartMs, now) < 8000)
                longest = dist + 20.0f;
        }
        // At 4 yd hardly a spot is off the ice when he stands 6-7 yd from the middle of a patch.
        float const spotReach = melee ? reach + 1.5f : reach;
        if (FirstLegRoundPatches(bot, patches, center, spotReach, melee, longest, tx, ty))
            bestCost = 0.0f;
        else if (melee)
        {
            // He is on the ice or cut off behind it: wait beside it, do not run through after him.
            EncounterHelpers::StopWalkIssuedBy(bot, AI_VALUE(LastMovement&, "last movement"), "reach melee");
            return true;
        }
    }
    if (bestCost == std::numeric_limits<float>::max())
        return false;
    return MoveTo(bot->GetMapId(), tx, ty, bot->GetPositionZ(), false, false, false, false,
                  MovementPriority::MOVEMENT_COMBAT);
}

bool TyrannusAction::RangedSpread(bool rangedSpread)
{
    float radius = 10.0f;
    float moveIncrement = 3.0f;

    GuidVector members = AI_VALUE(GuidVector, "group members");
    if (PlayerbotAI::IsRanged(bot) && rangedSpread)
    {
        // Ranged: spread from other members
        for (auto& member : members)
        {
            Unit* unit = botAI->GetUnit(member);
            if (!unit || !unit->IsAlive() || unit == bot)
                continue;

            float dist = bot->GetExactDist2d(unit);
            if (dist < radius)
            {
                float moveDistance = std::min(moveIncrement, radius - dist + 1.0f);
                return FleePosition(unit->GetPosition(), moveDistance, 250U);
            }
        }
    }

    return false;
}

bool GarfrostHideBehindRockAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "forgemaster garfrost");
    if (!boss)
        return false;

    std::list<GameObject*> rocks;
    boss->GetGameObjectListWithEntryInGrid(rocks, GO_SARONITE_ROCK, 80.0f);

    // Stand this far behind the rock, on the far side from Garfrost; the script needs the rock within
    // 4 yards of the line between him and the target.
    constexpr float hideDistance = 3.0f;
    // Keep the hiding spot within spell and heal range of the fight. Garfrost follows the tank, so the tank takes
    // any rock: after his last jump to the forge (~640,-210) every rock lay 39-49 yd off, nobody had a spot, the
    // stacks ran to 18-29 and a Deep Freeze on 18 stacks hit the priest for 80k (pos_appr3 r6).
    float const maxBossDistance = botAI->IsTank(bot) ? 80.0f : 35.0f;
    // With no rock in range, the nearest one: out of the fight for some seconds beats 22 stacks. The healer stood 14 yd
    // from a rock, Garfrost at the forge 70 yd off, and died of it (hfull1095 realm 2). Not for the few stacks that
    // send a caster behind a rock in range.
    constexpr float outOfRange = 1000.0f;
    Aura* permafrost = bot->GetAura(SPELL_PERMAFROST_AURA_HC);
    if (!permafrost)
        permafrost = bot->GetAura(SPELL_PERMAFROST_AURA);
    bool const leaveRange = (permafrost && permafrost->GetStackAmount() >= 10) ||
                            bot->HasAura(SPELL_DEEP_FREEZE_AURA_HC) || bot->HasAura(SPELL_DEEP_FREEZE_AURA);

    float bestCost = std::numeric_limits<float>::max();
    float bestTravel = bestCost;
    Position bestSpot;
    for (GameObject* rock : rocks)
    {
        if (!rock || !rock->isSpawned() || rock->IsInvisibleDueToDespawn())
            continue;

        if (rock->IsInBetween(boss, bot, 3.5f) && (botAI->IsTank(bot) || !boss->IsWithinMeleeRange(bot)))
            return false;

        float angle = boss->GetAngle(rock);
        float x = rock->GetPositionX() + hideDistance * std::cos(angle);
        float y = rock->GetPositionY() + hideDistance * std::sin(angle);
        float z = rock->GetPositionZ();
        Position spot(x, y, z);
        bool const inRange = boss->GetExactDist2d(spot) <= maxBossDistance;
        if (!inRange && !leaveRange)
            continue;

        float const travel = bot->GetExactDist2d(spot);
        float const cost = travel + (inRange ? 0.0f : outOfRange);
        if (cost < bestCost)
        {
            bestCost = cost;
            bestTravel = travel;
            bestSpot = spot;
        }
    }

    // The spot can sit inside the rock's collision; close enough counts as arrived.
    if (bestTravel == std::numeric_limits<float>::max() || bestTravel < 2.5f)
        return false;

    return MoveTo(bot->GetMapId(), bestSpot.GetPositionX(), bestSpot.GetPositionY(), bestSpot.GetPositionZ(), false,
                  false, false, true, MovementPriority::MOVEMENT_COMBAT);
}

bool HoarfrostAction::Execute(Event /*event*/)
{
    int32 castLeft = 0;
    Unit* target = HoarfrostTarget(bot, castLeft);
    if (!target || !target->IsAlive())
        return false;

    if (target == bot)
        if (char const* save = HoarfrostSelfSave(botAI, bot, castLeft))
            return botAI->CastSpell(save, bot);

    if (botAI->IsHeal(bot))
    {
        if (!target->HasAura(SPELL_WEAKENED_SOUL_POS) && botAI->CanCastSpell("power word: shield", target))
            return botAI->CastSpell("power word: shield", target);
        if (target->GetHealthPct() < 100.0f && botAI->CanCastSpell("flash heal", target))
            return botAI->CastSpell("flash heal", target);
        return false;
    }

    if (target == bot || bot->GetExactDist2d(target) >= HOARFROST_CLEAR)
        return false;
    // Straight away from the target, clear of Icy Blast patches (69628 heroic, 69238): a stun would hold the bot in one.
    std::vector<Position> patches = EncounterHelpers::GetDynamicObjectPositions(bot, 40.0f, 69628);
    std::vector<Position> const normal = EncounterHelpers::GetDynamicObjectPositions(bot, 40.0f, 69238);
    patches.insert(patches.end(), normal.begin(), normal.end());
    float const away = bot->GetExactDist2d(target) > 0.5f ? target->GetAngle(bot) : bot->GetOrientation();
    for (float turn : {0.0f, 0.524f, -0.524f, 1.047f, -1.047f, 1.571f, -1.571f})
    {
        float const x = target->GetPositionX() + std::cos(away + turn) * (HOARFROST_CLEAR + 1.0f);
        float const y = target->GetPositionY() + std::sin(away + turn) * (HOARFROST_CLEAR + 1.0f);
        bool clear = true;
        for (Position const& patch : patches)
            if (patch.GetExactDist2d(x, y) < 8.5f)
                clear = false;
        if (clear && MoveTo(bot->GetMapId(), x, y, bot->GetPositionZ(), false, false, false, false,
                            MovementPriority::MOVEMENT_COMBAT))
            return true;
    }
    return false;
}

bool GlacialStrikeAction::Execute(Event /*event*/)
{
    Unit* victim = GlacialStrikeVictim(botAI);
    if (!victim)
        return false;
    for (char const* heal : {"flash heal", "flash of light", "lesser healing wave", "regrowth"})
        if (botAI->CanCastSpell(heal, victim))
            return botAI->CastSpell(heal, victim);
    return false;
}

bool DeepFreezeAction::Execute(Event /*event*/)
{
    Aura* deepFreeze = nullptr;
    Unit* frozen = DeepFreezeVictim(botAI, bot, deepFreeze);
    if (!frozen)
        return false;

    if (frozen == bot && bot->getClass() == CLASS_MAGE)
        return deepFreeze->GetDuration() <= 2500 && botAI->CastSpell("ice block", bot);
    if (frozen == bot && bot->getClass() == CLASS_ROGUE)
        return deepFreeze->GetDuration() <= 2500 && botAI->CastSpell("cloak of shadows", bot);

    if (!botAI->IsHeal(bot) || deepFreeze->GetDuration() > 10000)
        return false;
    // Diagnostic: a shaman took the burst unshielded with the priest half a yard away (hl1 realm 7); which test failed.
    if (deepFreeze->GetDuration() <= 6000)
    {
        char const* const heal = DeepFreezeHeal(botAI, frozen, deepFreeze->GetDuration());
        LOG_DEBUG("playerbots", "df-shield bot={} frozen={} left={} heal={} dist={:.1f} los={} weakened={} casting={}",
                  bot->GetName(), frozen->GetName(), deepFreeze->GetDuration(), heal ? heal : "none",
                  bot->GetExactDist(frozen), bot->IsWithinLOSInMap(frozen), frozen->HasAura(SPELL_WEAKENED_SOUL_POS),
                  bot->IsNonMeleeSpellCast(false));
    }
    if (frozen != bot && !HealerCanReach(bot, frozen))
        return MoveTo(frozen->GetMapId(), frozen->GetPositionX(), frozen->GetPositionY(), frozen->GetPositionZ(), false,
                      false, false, false, MovementPriority::MOVEMENT_COMBAT);
    if (char const* heal = DeepFreezeHeal(botAI, frozen, deepFreeze->GetDuration()))
        return botAI->CastSpell(heal, frozen);
    return false;
}

bool FreezingCircleAction::Execute(Event /*event*/)
{
    Creature* stalker = bot->FindNearestCreature(NPC_FROSTBITE_STALKER, FREEZING_CIRCLE_DANGER);
    if (!stalker)
        return false;

    // Straight out from the stalker; standing on it, out the way the bot faces. Other directions round it when the
    // first is refused (a wall, a ledge).
    float const away = bot->GetExactDist2d(stalker) > 0.5f ? stalker->GetAngle(bot) : bot->GetOrientation();
    float const reach = botAI->GetRange("heal") - 2.0f;
    auto escape = [&](float turn, Unit* cover)
    {
        float const angle = away + turn;
        float const x = stalker->GetPositionX() + FREEZING_CIRCLE_SAFE * std::cos(angle);
        float const y = stalker->GetPositionY() + FREEZING_CIRCLE_SAFE * std::sin(angle);
        if (cover)
        {
            if (cover->GetExactDist2d(x, y) > reach || !bot->IsWithinLOS(x, y, bot->GetPositionZ()))
                return false;
            std::list<Creature*> circles;
            bot->GetCreatureListWithEntryInGrid(circles, NPC_FROSTBITE_STALKER, 2 * FREEZING_CIRCLE_SAFE);
            for (Creature* other : circles)
                if (other != stalker && other->IsAlive() && other->GetExactDist2d(x, y) < FREEZING_CIRCLE_SAFE)
                    return false;
        }
        // Forced: the mage stood 3.5 yd from one for its whole 5 s and died to the burst (pos_drk2 realm 8).
        return MoveTo(bot->GetMapId(), x, y, bot->GetPositionZ(), false, false, false, false,
                      MovementPriority::MOVEMENT_FORCED);
    };

    // Going straight out left the rogue on the Coldwraith 44 yd from the priest (j1 r5).
    if (botAI->IsHeal(bot))
    {
        float const x = stalker->GetPositionX() + FREEZING_CIRCLE_SAFE * std::cos(away);
        float const y = stalker->GetPositionY() + FREEZING_CIRCLE_SAFE * std::sin(away);
        Unit* farthest = nullptr;
        for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
            if (Unit* unit = botAI->GetUnit(guid))
                if (unit->GetEntry() == NPC_WRATHBONE_COLDWRAITH && unit->IsSummon() && unit->IsAlive() &&
                    unit->GetExactDist2d(x, y) > reach &&
                    (!farthest || unit->GetExactDist2d(x, y) > farthest->GetExactDist2d(x, y)))
                    farthest = unit;
        if (farthest && (escape(float(M_PI / 3), farthest) || escape(float(-M_PI / 3), farthest)))
            return true;
    }
    for (float turn : {0.0f, 0.785f, -0.785f, 1.571f, -1.571f, 2.356f, -2.356f, 3.142f})
        if (escape(turn, nullptr))
            return true;
    return false;
}
