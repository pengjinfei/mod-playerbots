/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoLActions.h"

#include <limits>
#include "AllSpellScript.h"
#include "CellImpl.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "PathGenerator.h"
#include "HoLTriggers.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"

bool BjarngrimTargetAction::Execute(Event /*event*/)
{
    Unit* target = nullptr;

    // Target is not findable from threat table using AI_VALUE2(),
    // therefore need to search manually for the unit name
    GuidVector npcs = AI_VALUE(GuidVector, "possible targets");

    for (auto& npc : npcs)
    {
        Unit* unit = botAI->GetUnit(npc);
        if (unit && unit->GetEntry() == NPC_STORMFORGED_LIEUTENANT)
        {
            target = unit;
            break;
        }
    }

    Unit* currentTarget = AI_VALUE(Unit*, "current target");
    // There are two, we don't want to ping-pong between them if we're attacking one already
    if (target && currentTarget && currentTarget->GetEntry() == NPC_STORMFORGED_LIEUTENANT)
    {
        return false;
    }

    if (AI_VALUE(Unit*, "current target") == target)
    {
        return false;
    }

    return Attack(target);
}

bool AvoidWhirlwindAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "general bjarngrim");
    if (!boss) { return false; }

    float distance = bot->GetExactDist2d(boss->GetPosition());
    float radius = 8.0f;
    float distanceExtra = 2.0f;

    if (distance < radius + distanceExtra)
    {
        return MoveAway(boss, radius + distanceExtra - distance);
    }

    return false;
}

bool VolkhanTargetAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "volkhan");
    if (!boss || AI_VALUE(Unit*, "current target") == boss)
    {
        return false;
    }

    return Attack(boss);
}

bool StaticOverloadSpreadAction::Execute(Event /*event*/)
{
    float radius = 8.0f;
    float distanceExtra = 2.0f;

    GuidVector members = AI_VALUE(GuidVector, "group members");
    for (auto& member : members)
    {
        if (bot->GetGUID() == member)
        {
            continue;
        }

        Unit* unit = botAI->GetUnit(member);
        if (unit && unit->HasAura(SPELL_STATIC_OVERLOAD)
            && bot->GetExactDist2d(unit) < radius)
        {
            return MoveAway(unit, radius + distanceExtra - bot->GetExactDist2d(unit));
        }
    }
    return false;
}

bool BallLightningSpreadAction::Execute(Event /*event*/)
{
    float radius = 6.0f;
    float distanceExtra = 1.0f;

    GuidVector members = AI_VALUE(GuidVector, "group members");
    for (auto& member : members)
    {
        if (bot->GetGUID() == member)
        {
            continue;
        }
        Unit* unit = botAI->GetUnit(member);
        if (unit && bot->GetExactDist2d(unit) < radius + distanceExtra)
        {
            return MoveAway(unit, radius + distanceExtra - bot->GetExactDist2d(unit));
        }
    }
    return false;
}

bool IonarTankPositionAction::isUseful() { return bot->GetExactDist2d(IONAR_TANK_POSITION) > 10.0f; }
bool IonarTankPositionAction::Execute(Event /*event*/)
{
    return MoveTo(bot->GetMapId(), IONAR_TANK_POSITION.GetPositionX(), IONAR_TANK_POSITION.GetPositionY(), IONAR_TANK_POSITION.GetPositionZ(),
                  false, false, false, true, MovementPriority::MOVEMENT_COMBAT);
}

namespace
{
// Ionar's Sparks follow a random player, changing every 3 s, and burn the nearest one within 5 yd every second (Arcing
// Burn). They chase at their template run speed, 4.9 yd/s on heroic (measured p99 5.0 over 1617 one-second steps);
// SetSpeed 2.5 is only their flight back to Ionar. A player runs 7 yd/s, so moving off keeps them out of reach, where
// standing on a set spot let them catch up: 58-98 burns a run and about one death a batch (hol-run-2026-12-12).
// 14 yd leaves a 2.5 s cast time to end before a Spark closes the gap.
constexpr float SPARK_KEEP_AWAY = 14.0f;
constexpr float SPARK_STEP = 10.0f;
// Hostiles not yet in the fight stand in side rooms on both flanks of Ionar's hall; a step must stay this far off them.
constexpr float SPARK_IDLE_MARGIN = 30.0f;
// Dodge around Ionar, not away from him: Sparks fly back and he restores where he vanished. An unbounded kite left the
// healer 28-85 s of a 75-97 s fight over 40 yd from the tank (5-22 s of 55-64 s before; hol_kite). The healer keeps to
// that ring; everyone else only has to stay in the healer's reach. All five held to 25 yd of Ionar had no room left:
// burns went from 9-13 a batch to 121-232 and the Sparks killed one a batch again (hol_hole to hol_spot).
constexpr float SPARK_LEASH = 25.0f;
constexpr float SPARK_HEAL_REACH = 35.0f;  // healing range 40, less a step

// Where this bot is held during the Sparks: the healer by Ionar, the others by the healer. Healer-less or the healer
// dead: by Ionar.
Unit* SparkLeashCentre(Player* bot, Unit* boss, float& radius)
{
    radius = SPARK_LEASH;
    if (PlayerbotAI::IsHeal(bot))
        return boss;
    if (Group* group = bot->GetGroup())
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (member && member != bot && member->IsAlive() && member->IsInMap(bot) && PlayerbotAI::IsHeal(member))
            {
                radius = SPARK_HEAL_REACH;
                return member;
            }
        }
    return boss;
}

std::vector<Position> SparkThreats(Player* bot, Unit* boss)
{
    std::list<Creature*> sparks;
    bot->GetCreatureListWithEntryInGrid(sparks, NPC_SPARK_OF_IONAR, 60.0f);
    std::vector<Position> threats;
    for (Creature* spark : sparks)
        if (spark->IsAlive())
            threats.push_back(spark->GetPosition());
    // Still casting Disperse: the Sparks appear where Ionar stands. Not after they despawn (20 s), when Ionar stays
    // hidden 5 s more before he restores; fleeing him then would pull the tank off his spot.
    if (threats.empty() && boss && boss->FindCurrentSpellBySpellId(SPELL_DISPERSE))
        threats.push_back(boss->GetPosition());
    return threats;
}

float NearestThreat(std::vector<Position> const& threats, float x, float y)
{
    float nearest = std::numeric_limits<float>::max();
    for (Position const& threat : threats)
        nearest = std::min(nearest, threat.GetExactDist2d(x, y));
    return nearest;
}
}  // namespace

bool DispersePositionAction::isUseful()
{
    Unit* boss = FindThreatTarget(bot, "ionar");
    std::vector<Position> const threats = SparkThreats(bot, boss);
    if (threats.empty())
        return false;
    float radius = SPARK_LEASH;
    Unit* centre = SparkLeashCentre(bot, boss, radius);
    return NearestThreat(threats, bot->GetPositionX(), bot->GetPositionY()) < SPARK_KEEP_AWAY ||
           (centre && bot->GetExactDist2d(centre) > radius);
}

bool DispersePositionAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "ionar");
    std::vector<Position> const threats = SparkThreats(bot, boss);
    if (threats.empty())
        return false;
    float radius = SPARK_LEASH;
    Unit* centre = SparkLeashCentre(bot, boss, radius);
    float const leashNow = centre ? bot->GetExactDist2d(centre) : 0.0f;
    bool const outside = leashNow > radius;
    // Same lock handling as the nova escape: a step that stopped short must not hold the next one back.
    if (!bot->isMoving())
        AI_VALUE(LastMovement&, "last movement").lastdelayTime = 0;
    else if (IsWaitingForLastMove(MovementPriority::MOVEMENT_FORCED))
        return false;

    struct Candidate
    {
        float x, y, z, score, leash;
    };
    std::vector<Candidate> candidates;
    float const here = NearestThreat(threats, bot->GetPositionX(), bot->GetPositionY());
    std::vector<Position> idle;  // hostiles out of the fight a step must not run into
    {
        float const range = SPARK_STEP + SPARK_IDLE_MARGIN;
        std::list<Unit*> units;
        Acore::AnyUnfriendlyUnitInObjectRangeCheck check(bot, bot, range);
        Acore::UnitListSearcher<Acore::AnyUnfriendlyUnitInObjectRangeCheck> searcher(bot, units, check);
        Cell::VisitObjects(bot, searcher, range);
        for (Unit* unit : units)
            if (unit->IsAlive() && !unit->IsInCombat() && unit->GetEntry() != NPC_SPARK_OF_IONAR)
                idle.push_back(unit->GetPosition());
    }
    for (uint32 i = 0; i < 16; ++i)
    {
        float const angle = i * float(M_PI) / 8.0f;
        float x = bot->GetPositionX() + SPARK_STEP * std::cos(angle);
        float y = bot->GetPositionY() + SPARK_STEP * std::sin(angle);
        float z = bot->GetPositionZ();
        bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                      bot->GetPositionZ(), x, y, z);
        if (bot->GetExactDist2d(x, y) < SPARK_STEP / 2.0f)  // a wall
            continue;
        if (!idle.empty() && NearestThreat(idle, x, y) < SPARK_IDLE_MARGIN)
            continue;
        candidates.push_back({x, y, z, NearestThreat(threats, x, y), centre ? centre->GetExactDist2d(x, y) : 0.0f});
    }
    // Inside the leash: the step farthest from the Sparks that stays in it. Outside: the step nearest Ionar that does
    // not close on a Spark. Boxed in by walls, idle packs or the leash: any step off the Sparks, leash dropped.
    std::vector<Candidate> leashed, free;
    for (Candidate const& c : candidates)
    {
        if (c.score > here)
            free.push_back(c);
        if (outside ? (c.leash < leashNow && c.score >= std::min(here, SPARK_KEEP_AWAY))
                    : (c.score > here && c.leash <= radius))
            leashed.push_back(c);
    }
    // Steps 14 yd or more off every Spark are equally safe; of those the one nearest the centre. Taking the farthest
    // step every time ran the kiter to the hall's edge (the north wall, or the margin of the idle packs south), 43-55 yd
    // from the healer, where it could only dodge sideways and the Sparks closed in: two deaths with no heal landing
    // (hol-run-2026-12-14 b15 realm 4, b17 realm 1). Players circle the healer instead.
    auto const safer = [](Candidate const& a, Candidate const& b)
    {
        float const sa = std::min(a.score, SPARK_KEEP_AWAY), sb = std::min(b.score, SPARK_KEEP_AWAY);
        return sa != sb ? sa > sb : a.leash < b.leash;
    };
    if (outside)
        std::sort(leashed.begin(), leashed.end(),
                  [](Candidate const& a, Candidate const& b) { return a.leash < b.leash; });
    else
        std::sort(leashed.begin(), leashed.end(), safer);
    std::sort(free.begin(), free.end(), safer);
    leashed.insert(leashed.end(), free.begin(), free.end());
    for (Candidate const& c : leashed)
    {
        PathGenerator path(bot);
        path.CalculatePath(c.x, c.y, c.z, false);
        if (!(path.GetPathType() & PATHFIND_NORMAL) ||
            (path.GetPathType() & (PATHFIND_INCOMPLETE | PATHFIND_NOPATH)) ||
            std::hypot(path.GetActualEndPosition().x - c.x, path.GetActualEndPosition().y - c.y) > 2.0f)
            continue;
        if (MoveTo(bot->GetMapId(), c.x, c.y, c.z, false, false, false, true, MovementPriority::MOVEMENT_FORCED))
            return true;
    }
    return false;
}

bool LokenStackAction::isUseful()
{
    // Minimum hunter range is 5, but values too close to this seem to cause issues..
    // Hunter bots will try and melee in between ranged attacks, or just melee entirely at 5 as they are in range.
    // 6.5 or 7.0 solves this for this boss.
    if (bot->getClass() == CLASS_HUNTER)
    {
        return AI_VALUE2(float, "distance", "current target") > 6.5f;
    }
    // else
    return AI_VALUE2(float, "distance", "current target") > 2.0f;
}
bool LokenStackAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "loken");
    if (!boss) { return false; }

    float maxMovement = 10.0f;
    if (!boss->HasUnitState(UNIT_STATE_CASTING))
    {
        if (bot->getClass() == CLASS_HUNTER)
        {
            return Move(bot->GetAngle(boss), fmin(bot->GetExactDist2d(boss) - 6.5f, maxMovement));
        }
        // else
        return Move(bot->GetAngle(boss), fmin(bot->GetExactDist2d(boss), maxMovement));
    }

    return false;
}

bool AvoidLightningNovaAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "loken");
    if (!boss) { return false; }

    // Lightning Nova hits everyone within 20 yd of Loken (59835: 4 s cast, ~10.6k). MoveAway turns its heading up to 90
    // degrees off straight back when that is blocked but keeps the step length, so the end falls short: both nova
    // deaths stood at 19.0 yd (hol_base realm 2, hol_wait realm 6). A point at a fixed range from Loken instead, the
    // nearest to straight back first; FORCED so an earlier combat move cannot hold it back (one of them left 3 s late).
    float const safe = 23.0f;
    if (bot->GetExactDist2d(boss) >= safe - 1.0f)
        return false;
    // A FORCED escape that stopped short still held the movement lock for its full estimated time, so every later try
    // was refused and the mage stood at 15 yd until the nova (hol_novatrace realm 3).
    if (!bot->isMoving())
        AI_VALUE(LastMovement&, "last movement").lastdelayTime = 0;
    else if (IsWaitingForLastMove(MovementPriority::MOVEMENT_FORCED))
        return false;
    float const away = boss->GetAngle(bot);
    for (float delta = 0.0f; delta <= M_PI / 2 + 0.01f; delta += M_PI / 8)  // no point across the nova circle
        for (float sign : {1.0f, -1.0f})
        {
            if (delta == 0.0f && sign < 0.0f)
                continue;
            float const angle = away + sign * delta;
            float x = boss->GetPositionX() + safe * std::cos(angle);
            float y = boss->GetPositionY() + safe * std::sin(angle);
            float z = bot->GetPositionZ();
            bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                          bot->GetPositionZ(), x, y, z);
            if (boss->GetExactDist2d(x, y) < 21.0f)  // a wall cut it short
                continue;
            // Only a point the whole path reaches: one past the dais edge ended the walk at 15 yd.
            PathGenerator path(bot);
            path.CalculatePath(x, y, z, false);
            if (!(path.GetPathType() & PATHFIND_NORMAL) ||
                (path.GetPathType() & (PATHFIND_INCOMPLETE | PATHFIND_NOPATH)) ||
                std::hypot(path.GetActualEndPosition().x - x, path.GetActualEndPosition().y - y) > 2.0f)
                continue;
            if (MoveTo(bot->GetMapId(), x, y, z, false, false, false, true, MovementPriority::MOVEMENT_FORCED))
                return true;
        }
    return MoveAway(boss, safe - bot->GetExactDist2d(boss));  // no reachable point: the old step, better than none
}

// Lightning Nova is a 4 s cast, but a bot halfway through Fireball or Lightning Bolt runs no action until that cast ends:
// mages and elemental shamans started to run with 2.1-3.0 s left (others 3.4-4.0 s), one only reached 18 yd
// (hol_novatrace). Drop the cast when the nova starts, as MagScripts does for Blast Nova.
class HoLLokenNovaListenerScript : public AllSpellScript
{
public:
    HoLLokenNovaListenerScript() : AllSpellScript("HoLLokenNovaListenerScript", {ALLSPELLHOOK_ON_PREPARE}) {}

    void OnSpellPrepare(Spell* /*spell*/, Unit* caster, SpellInfo const* spellInfo) override
    {
        if (!caster || caster->GetEntry() != NPC_LOKEN_ENTRY ||
            (spellInfo->Id != SPELL_LIGHTNING_NOVA_N && spellInfo->Id != SPELL_LIGHTNING_NOVA_H))
            return;

        Map::PlayerList const& players = caster->GetMap()->GetPlayers();
        for (Map::PlayerList::const_iterator it = players.begin(); it != players.end(); ++it)
        {
            Player* player = it->GetSource();
            if (!player || !player->IsAlive() || !player->IsNonMeleeSpellCast(false) ||
                player->GetExactDist2d(caster) >= 22.0f)  // AvoidLightningNovaAction's range
                continue;
            PlayerbotAI* botAI = GET_PLAYERBOT_AI(player);
            if (botAI && botAI->HasStrategy("wotlk-hol", BOT_STATE_COMBAT))
                botAI->RequestSpellInterrupt();
        }
    }

private:
    static constexpr uint32 NPC_LOKEN_ENTRY = 28923;
};

void AddSC_HoLBotScripts() { new HoLLokenNovaListenerScript(); }

bool SiegebreakerTremorTotemAction::Execute(Event /*event*/)
{
    return botAI->CanCastSpell("tremor totem", bot) && botAI->CastSpell("tremor totem", bot);
}
