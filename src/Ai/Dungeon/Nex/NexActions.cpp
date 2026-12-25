/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "NexActions.h"
#include "Group.h"
#include "Log.h"
#include "NexTriggers.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"

#include <algorithm>
#include <cmath>
#include <set>

bool ApproachCommanderForTremorAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, bot->GetTeamId() == TEAM_ALLIANCE ? "commander kolurg" : "commander stoutbeard");
    // Leave room inside the 30 yd pulse for fleeing melee without stepping into the 8 yd Whirlwind.
    if (!boss || bot->GetDistance(boss) <= 15.0f)
        return false;

    // A duplicate move is rejected while en route. Do not fall through to casting at the starting point.
    if (bot->isMoving() && AI_VALUE(LastMovement&, "last movement").issuer == getName())
        return true;

    return MoveTo(boss, 11.0f);
}

bool MoveFromWhirlwindAction::Execute(Event /*event*/)
{
    Unit* boss = nullptr;
    uint8 faction = bot->GetTeamId();
    float targetDist = 10.0f; // Whirlwind has a range of 8, adding a safety buffer

    switch (bot->GetMap()->GetDifficulty())
    {
        case DUNGEON_DIFFICULTY_NORMAL:
            if (faction == TEAM_ALLIANCE)
                boss = FindThreatTarget(bot, "horde commander");

            else // TEAM_HORDE
                boss = FindThreatTarget(bot, "alliance commander");

            break;
        case DUNGEON_DIFFICULTY_HEROIC:
            if (faction == TEAM_ALLIANCE)
                boss = FindThreatTarget(bot, "commander kolurg");

            else // TEAM_HORDE
                boss = FindThreatTarget(bot, "commander stoutbeard");

            break;
        default:
            break;
    }

    if (!boss)
        return false;

    float bossDistance = bot->GetExactDist2d(boss->GetPosition());

    // Check if the bot is already at a safe distance
    if (bossDistance > targetDist)
        return false;

    return MoveAway(boss, targetDist - bossDistance);
}

bool FirebombSpreadAction::Execute(Event /*event*/)
{
    if (!FindThreatTarget(bot, "grand magus telestra")) { return false; }

    float radius = 5.0f;
    float targetDist = radius + 1.0f;

    GuidVector members = AI_VALUE(GuidVector, "group members");
    for (auto& member : members)
    {
        Unit* unit = botAI->GetUnit(member);
        if (!unit || bot->GetGUID() == member) { continue; }

        if (bot->GetExactDist2d(unit) < targetDist)
            return MoveAway(unit, targetDist);

    }
    return false;
}

// Damage dealers only. The tank gathers the clones that are loose ("tank assist"): sent back to the first of the list
// each time, it did nothing but switch between the two for 434 ticks in four runs (heroic-unified-2026-12-16 round 93).
bool TelestraSplitTargetAction::isUseful() { return !PlayerbotAI::IsHeal(bot) && !PlayerbotAI::IsTank(bot); }
bool TelestraSplitTargetAction::Execute(Event /*event*/)
{
    GuidVector attackers = AI_VALUE(GuidVector, "attackers");
    Unit* splitTargets[3] = {nullptr, nullptr, nullptr};

    for (auto& attacker : attackers)
    {
        Unit* unit = botAI->GetUnit(attacker);
        if (!unit) { continue; }

        switch (unit->GetEntry())
        {
            // Focus arcane clone first
            case NPC_ARCANE_MAGUS:
                splitTargets[0] = unit;
                break;
            // Then the frost clone
            case NPC_FROST_MAGUS:
                splitTargets[1] = unit;
                break;
            // Fire clone last
            case NPC_FIRE_MAGUS:
                splitTargets[2] = unit;
                break;
        }
    }

    for (Unit* target : splitTargets)
    {
        // Attack the first valid split target in the priority list
        if (target)
        {
            if (AI_VALUE(Unit*, "current target") != target)
                return Attack(target);

            // Don't continue loop here, the target exists so we don't
            // want to move down the prio list. We just don't need to send attack
            // command again, just return false and exit the loop that way
            return false;
        }
    }

    return false;
}

// Tanks keep Anomalus while damage dealers kill the rifts, including outside the shield phase.
bool ChaoticRiftTargetAction::isUseful() { return !PlayerbotAI::IsHeal(bot) && !PlayerbotAI::IsTank(bot); }
bool ChaoticRiftTargetAction::Execute(Event /*event*/)
{
    // 取最近的存活裂隙，与 ChaoticRiftTrigger 共用同一判据（原来是遍历到第一个同名单位
    // 就停，可能选到已死的或更远的那一个）。
    Unit* chaoticRift = FindNearestChaoticRift(botAI, bot, context);
    if (!chaoticRift || AI_VALUE(Unit*, "current target") == chaoticRift)
        return false;

    return Attack(chaoticRift);
}

bool DodgeSpikesAction::isUseful()
{
    Unit* boss = FindThreatTarget(bot, "ormorok the tree-shaper");
    return boss != nullptr;  // standing in a spike beside his centre still has to step out
}
bool DodgeSpikesAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "ormorok the tree-shaper");
    if (!boss) { return false; }

    // The spikes ring out from where Ormorok stood when he cast them (5 yd steps, 3 yd blast 2 s after each rises),
    // so his centre at the cast is the safe spot, not wherever he steps to afterwards. Following him to stay stacked
    // walked the fire mage into a first-ring spike (nx_far realm 1, two spikes, 14k). While spikes stand nobody walks
    // except out of one; the group stacks on him again between casts.
    std::list<GameObject*> spikes;
    bot->GetGameObjectListWithEntryInGrid(spikes, GO_CRYSTAL_SPIKE, 20.0f);
    if (spikes.empty())
        return bot->GetExactDist2d(boss) > 0.5f && Move(bot->GetAngle(boss), bot->GetExactDist2d(boss) - 0.3f);

    float constexpr SPIKE_CLEARANCE = 4.0f;  // 3 yd blast plus the body it reaches
    GameObject* inside = nullptr;
    for (GameObject* spike : spikes)
        if (bot->GetExactDist2d(spike) < SPIKE_CLEARANCE &&
            (!inside || bot->GetExactDist2d(spike) < bot->GetExactDist2d(inside)))
            inside = spike;
    if (!inside)
        return false;

    float const away = inside->GetAngle(bot);
    float const step = SPIKE_CLEARANCE + 0.5f - bot->GetExactDist2d(inside);
    return MoveTo(bot->GetMapId(), bot->GetPositionX() + step * std::cos(away),
                  bot->GetPositionY() + step * std::sin(away), bot->GetPositionZ(), false, false, false, false,
                  MovementPriority::MOVEMENT_FORCED);
}

bool IntenseColdJumpAction::Execute(Event /*event*/)
{
    // This needs improving but maybe it should be done in the playerbot core.
    // Jump doesn't seem to support zero offset (eg. jump on the spot) so need to add a tiny delta.
    // This does a tiny bunnyhop that takes a couple of ms, it doesn't do a natural jump.
    // Adding extra Z offset causes floating, and appears to scale the jump speed based on Z difference.
    // Probably best to revisit once bot movement is improved
    return JumpTo(bot->GetMap()->GetId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ() + 0.01f);
}
