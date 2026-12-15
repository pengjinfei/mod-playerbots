/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "DTKActions.h"
#include "DTKTriggers.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"

bool CorpseExplodeSpreadAction::Execute(Event /*event*/)
{
    if (!FindThreatTarget(bot, "trollgore")) { return false; }

    float distance = 5.0f;
    float distanceExtra = 2.0f;
    GuidVector corpses = AI_VALUE(GuidVector, "nearest corpses");
    for (auto i = corpses.begin(); i != corpses.end(); ++i)
    {
        Unit* unit = botAI->GetUnit(*i);
        if (!IsExplodingInvaderCorpse(unit))
            continue;
        float const currentDistance = bot->GetExactDist2d(unit);
        if (currentDistance >= distance + distanceExtra)
            continue;
        // Straight out from the corpse, turning up to 90 degrees off a wall, at MOVEMENT_FORCED: the blast is 2 s after
        // the aura lands and a combat move would wait for the last chase step to run out (pos_toxic, Icy Blast).
        float const away = unit->GetAngle(bot);
        for (float delta : {0.0f, float(M_PI) / 4, -float(M_PI) / 4, float(M_PI) / 2, -float(M_PI) / 2})
        {
            float x = unit->GetPositionX() + std::cos(away + delta) * (distance + distanceExtra);
            float y = unit->GetPositionY() + std::sin(away + delta) * (distance + distanceExtra);
            float z = bot->GetPositionZ();
            bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                          bot->GetPositionZ(), x, y, z);
            if (unit->GetExactDist2d(x, y) <= distance)
                continue;  // stopped by a wall inside the blast
            return MoveTo(bot->GetMapId(), x, y, z, false, false, false, false, MovementPriority::MOVEMENT_FORCED);
        }
        return false;
    }
    return false;
}

namespace
{
    // The fastest single-target heal per healing class.
    std::string GrievousBiteHealSpell(Player* bot)
    {
        switch (bot->getClass())
        {
            case CLASS_PRIEST:  return "flash heal";
            case CLASS_SHAMAN:  return "lesser healing wave";
            case CLASS_PALADIN: return "flash of light";
            case CLASS_DRUID:   return "regrowth";
            default:            return "flash heal";
        }
    }
}

constexpr float GRIEVOUS_BITE_HEAL_RANGE = 36.0f;

GrievousBiteHealAction::GrievousBiteHealAction(PlayerbotAI* ai)
    : CastSpellAction(ai, GrievousBiteHealSpell(ai->GetBot()))
{
}

bool GrievousBiteHealAction::isUseful()
{
    Unit* target = GetTarget();
    return target && bot->GetExactDist(target) <= GRIEVOUS_BITE_HEAL_RANGE && bot->IsWithinLOSInMap(target) &&
           CastSpellAction::isUseful();
}

bool GrievousBiteReachAction::isUseful()
{
    Player* target = FindGrievousBiteTarget(bot);
    return target && (bot->GetExactDist(target) > GRIEVOUS_BITE_HEAL_RANGE || !bot->IsWithinLOSInMap(target));
}

bool GrievousBiteReachAction::Execute(Event /*event*/)
{
    Player* target = FindGrievousBiteTarget(bot);
    if (!target)
        return false;
    return MoveTo(target, 10.0f, MovementPriority::MOVEMENT_COMBAT);
}

bool AvoidArcaneFieldAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "novos the summoner");
    if (!boss) { return false; }

    float distance = 12.0f;  // 11 unit radius, 1 unit added as buffer
    if (bot->GetExactDist2d(boss) < distance)
    {
        return MoveAway(boss, distance - bot->GetExactDist2d(boss));
    }
    return false;
}

bool NovosDefaultPositionAction::isUseful()
{
    // Distance to tether to centre of room
    float threshold = 15.0f;
    return bot->GetDistance(NOVOS_PARTY_POSITION) > threshold;
}
bool NovosDefaultPositionAction::Execute(Event /*event*/)
{
    float clusterDistance = 4.0f;
    // Only reposition if we're not killing anything
    if (!bot->GetTarget())
    {
        return MoveNear(bot->GetMap()->GetId(),
            NOVOS_PARTY_POSITION.GetPositionX(),
            NOVOS_PARTY_POSITION.GetPositionY(),
            NOVOS_PARTY_POSITION.GetPositionZ(),
            clusterDistance, MovementPriority::MOVEMENT_NORMAL);
    }
    return false;
}

bool NovosTargetPriorityAction::Execute(Event /*event*/)
{
    // Designate a dps char to handle the stairs adds.
    // This is probably better as a melee, so just pick the first
    // melee dps in the party. If none exist, pick the first ranged.
    Player* stairsDps = nullptr;
    GuidVector members = AI_VALUE(GuidVector, "group members");
    for (auto& member : members)
    {
        Player* groupMember = botAI->GetPlayer(member);
        if (!groupMember) { continue; }

        if (PlayerbotAI::IsDps(groupMember))
        {
            if (PlayerbotAI::IsMelee(groupMember))
            {
                // Found our first melee dps, grab handle and break
                stairsDps = groupMember;
                break;
            }
            else
            {
                // Ranged dps, only set if none already assigned.
                // Don't break, we want to keep searching for a melee instead.
                if (!stairsDps)
                    stairsDps = groupMember;
            }
        }
    }

    Unit* selectedTargets[2] = {nullptr, nullptr};
    GuidVector targets = AI_VALUE(GuidVector, "possible targets no los");

    for (auto i = targets.begin(); i != targets.end(); ++i)
    {
        Unit* unit = botAI->GetUnit(*i);
        if (!unit) { continue; }
        uint32 creatureId = unit->GetEntry();

        // Tank priority:
        // Hulking Corpse -> Crystal Handler
        if (PlayerbotAI::IsTank(bot))
        {
            if (creatureId == NPC_HULKING_CORPSE)
                selectedTargets[0] = unit;

            else if (creatureId == NPC_CRYSTAL_HANDLER)
                selectedTargets[1] = unit;

        }
        // Dedicated stairs dps is assigned.
        // Priority: Risen Shadowcaster -> Fetid Troll Corpse
        else if (stairsDps && bot == stairsDps)
        {
            if (creatureId == NPC_RISEN_SHADOWCASTER)
            {
                if (!selectedTargets[0] || bot->GetDistance(unit) < bot->GetDistance(selectedTargets[0]) - 5.0f)
                    selectedTargets[0] = unit;

            }
            else if (creatureId == NPC_FETID_TROLL_CORPSE)
            {
                if (!selectedTargets[1] || bot->GetDistance(unit) < bot->GetDistance(selectedTargets[1]) - 5.0f)
                    selectedTargets[1] = unit;
            }
        }
        // All other dps priority:
        // Crystal Handler -> Hulking Corpse
        else if (PlayerbotAI::IsDps(bot))
        {
            if (creatureId == NPC_CRYSTAL_HANDLER)
                selectedTargets[0] = unit;

            else if (creatureId == NPC_HULKING_CORPSE)
                selectedTargets[1] = unit;
        }
    }

    for (Unit* primaryTarget : selectedTargets)
    {
        // Attack the first valid target in the priority list
        if (primaryTarget)
        {
            if (AI_VALUE(Unit*, "current target") != primaryTarget)
            {
                return Attack(primaryTarget);
            }
            // Don't continue loop here, the target exists so we don't
            // want to move down the prio list. We just don't need to send attack
            // command again, just return false and exit the loop that way
            return false;
        }
    }
    return false;
}

bool DredTremorTotemAction::Execute(Event /*event*/)
{
    return botAI->CanCastSpell("tremor totem", bot) && botAI->CastSpell("tremor totem", bot);
}
