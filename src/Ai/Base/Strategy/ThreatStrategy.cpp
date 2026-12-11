/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "ThreatStrategy.h"
#include "GenericSpellActions.h"
#include "Map.h"
#include "Playerbots.h"

float ThreatMultiplier::GetValue(Action* action)
{
    if (AI_VALUE(bool, "neglect threat"))
    {
        return 1.0f;
    }

    if (!action || action->getThreatType() == Action::ActionThreatType::None)
        return 1.0f;

    if (!AI_VALUE(bool, "group"))
        return 1.0f;

    if (action->getThreatType() == Action::ActionThreatType::Aoe)
    {
        uint8 threat = AI_VALUE2(uint8, "threat", "aoe");
        if (threat >= 50)
            return 0.0f;
    }

    uint8 threat = AI_VALUE2(uint8, "threat", "current target");
    if (threat >= 80)
        return 0.0f;

    return 1.0f;
}

float OpeningThreatMultiplier::GetValue(Action* action)
{
    constexpr uint32 OPENING_MS = 4000;
    if (!action || dynamic_cast<CastHealingSpellAction*>(action) ||
        (action->getThreatType() != Action::ActionThreatType::Aoe && !dynamic_cast<CastDebuffSpellOnAttackerAction*>(action)))
        return 1.0f;
    if (!bot->GetGroup() || botAI->IsTank(bot))
        return 1.0f;
    Unit* tank = AI_VALUE(Unit*, "main tank");
    if (!tank || tank == bot || !tank->IsAlive())
        return 1.0f;

    uint32 const now = getMSTime();
    // Only the opening of a fight: a mob joining a fight already going is left alone. Gating every fresh add kept the mage
    // off Blizzard through the Utgarde Pinnacle gauntlet, where adds keep coming (Blizzard 13 -> 3 casts in its first
    // 1000 s, xd5 realm 2 against xd1), and the run stalled after a death there.
    if (!bot->IsInCombat())
        combatStart = 0;
    else if (!combatStart)
        combatStart = now;
    if (combatStart && getMSTimeDiff(combatStart, now) >= OPENING_MS)
    {
        firstSeen.clear();
        return 1.0f;
    }
    std::unordered_map<ObjectGuid, uint32> seen;
    bool fresh = false;
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
    {
        // Timed from the attacker's combat, not from its first listing: the tank's pull target is listed while the tank
        // walks to it, and a Living Bomb went on such a target 2.2 s into its fight (pos_open first try, realm 6).
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsInCombat())
        {
            fresh = true;
            continue;
        }
        auto const it = firstSeen.find(guid);
        uint32 const since = it != firstSeen.end() ? it->second : now;
        seen[guid] = since;
        fresh = fresh || getMSTimeDiff(since, now) < OPENING_MS;
    }
    firstSeen.swap(seen);
    return fresh ? 0.0f : 1.0f;
}

void ThreatStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new ThreatMultiplier(botAI));
}

float FocusMultiplier::GetValue(Action* action)
{
    if (!action)
    {
        return 1.0f;
    }
    if (action->getThreatType() == Action::ActionThreatType::Aoe && !dynamic_cast<CastHealingSpellAction*>(action))
    {
        return 0.0f;
    }
    if (dynamic_cast<CastDebuffSpellOnAttackerAction*>(action))
    {
        return 0.0f;
    }
    return 1.0f;
}

void FocusStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new FocusMultiplier(botAI));
}
