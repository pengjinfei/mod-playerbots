/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "DpsTargetValue.h"

#include <algorithm>

#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "ReachTargetActions.h"
#include "Strategy.h"

class FindMaxThreatGapTargetStrategy : public FindTargetStrategy
{
public:
    FindMaxThreatGapTargetStrategy(PlayerbotAI* botAI) : FindTargetStrategy(botAI), minThreat(0) {}

    void CheckAttacker(Unit* attacker, ThreatManager* threatMgr) override
    {
        if (!attacker->IsAlive())
            return;

        if (foundHighPriority)
            return;

        if (IsHighPriority(attacker))
        {
            result = attacker;
            foundHighPriority = true;
            return;
        }
        if (!result || CalcThreatGap(attacker, threatMgr) > CalcThreatGap(result, &result->GetThreatMgr()))
            result = attacker;
    }
    float CalcThreatGap(Unit* attacker, ThreatManager* threatMgr)
    {
        Unit* victim = attacker->GetVictim();
        return threatMgr->GetThreat(victim) - threatMgr->GetThreat(attacker);
    }

protected:
    float minThreat;
};

// caster
class CasterFindTargetSmartStrategy : public FindTargetStrategy
{
public:
    CasterFindTargetSmartStrategy(PlayerbotAI* botAI, float dps)
        : FindTargetStrategy(botAI), dps_(dps), targetExpectedLifeTime(1000000)
    {
        result = nullptr;
    }

    void CheckAttacker(Unit* attacker, ThreatManager* /*threatMgr*/) override
    {
        if (Group* group = botAI->GetBot()->GetGroup())
        {
            ObjectGuid guid = group->GetTargetIcon(4);
            if (guid && attacker->GetGUID() == guid)
                return;
        }
        if (!attacker->IsAlive())
            return;

        if (foundHighPriority)
            return;

        if (IsHighPriority(attacker))
        {
            result = attacker;
            foundHighPriority = true;
            return;
        }
        float expectedLifeTime = attacker->GetHealth() / dps_;
        // Unit* victim = attacker->GetVictim();
        if (!result || IsBetter(attacker, result))
        {
            targetExpectedLifeTime = expectedLifeTime;
            result = attacker;
        }
    }
    bool IsBetter(Unit* new_unit, Unit* old_unit)
    {
        float new_time = new_unit->GetHealth() / dps_;
        float old_time = old_unit->GetHealth() / dps_;
        // [5-30] > (5-0] > (20-inf)
        int new_level = GetIntervalLevel(new_unit);
        int old_level = GetIntervalLevel(old_unit);
        if (new_level != old_level)
            return new_level > old_level;

        int32_t level = new_level;
        if (level % 10 == 2 || level % 10 == 0)
            return new_time < old_time;
        // dont switch targets when all of them with low health
        Unit* currentTarget = botAI->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
        if (currentTarget == new_unit)
            return true;

        if (currentTarget == old_unit)
            return false;

        return new_time > old_time;
    }
    int32_t GetIntervalLevel(Unit* unit)
    {
        float time = unit->GetHealth() / dps_;
        float dis = unit->GetDistance(botAI->GetBot());
        float attackRange = PlayerbotAI::IsRanged(botAI->GetBot()) ? sPlayerbotAIConfig.SpellDistance
                                                                   : sPlayerbotAIConfig.MeleeDistance;
        attackRange += 5.0f;
        int level = dis < attackRange ? 10 : 0;
        if (time >= 5 && time <= 30)
            return level + 2;

        if (time > 30)
            return level;

        return level + 1;
    }

protected:
    float dps_;
    float targetExpectedLifeTime;
};

// General
class GeneralFindTargetSmartStrategy : public FindTargetStrategy
{
public:
    GeneralFindTargetSmartStrategy(PlayerbotAI* botAI, float dps)
        : FindTargetStrategy(botAI), dps_(dps), targetExpectedLifeTime(1000000)
    {
    }

    void CheckAttacker(Unit* attacker, ThreatManager*) override
    {
        if (Group* group = botAI->GetBot()->GetGroup())
        {
            ObjectGuid guid = group->GetTargetIcon(4);
            if (guid && attacker->GetGUID() == guid)
                return;
        }
        if (!attacker->IsAlive())
            return;

        if (foundHighPriority)
            return;

        if (IsHighPriority(attacker))
        {
            result = attacker;
            foundHighPriority = true;
            return;
        }
        float expectedLifeTime = attacker->GetHealth() / dps_;
        // Unit* victim = attacker->GetVictim();
        if (!result || IsBetter(attacker, result))
        {
            targetExpectedLifeTime = expectedLifeTime;
            result = attacker;
        }
    }
    bool IsBetter(Unit* new_unit, Unit* old_unit)
    {
        float new_time = new_unit->GetHealth() / dps_;
        float old_time = old_unit->GetHealth() / dps_;
        int new_level = GetIntervalLevel(new_unit);
        int old_level = GetIntervalLevel(old_unit);
        if (new_level != old_level)
        {
            return new_level > old_level;
        }
        // attack enemy in range and with lowest health
        int level = new_level;
        if (level == 10)
            return new_time < old_time;

        // all targets are far away, choose the closest one
        return botAI->GetBot()->GetDistance(new_unit) < botAI->GetBot()->GetDistance(old_unit);
    }
    int32_t GetIntervalLevel(Unit* unit)
    {
        float dis = unit->GetDistance(botAI->GetBot());
        float attackRange = PlayerbotAI::IsRanged(botAI->GetBot()) ? sPlayerbotAIConfig.SpellDistance
                                                                   : sPlayerbotAIConfig.MeleeDistance;
        attackRange += 5.0f;
        int level = dis < attackRange ? 10 : 0;
        return level;
    }

protected:
    float dps_;
    float targetExpectedLifeTime;
};

// combo
class ComboFindTargetSmartStrategy : public FindTargetStrategy
{
public:
    ComboFindTargetSmartStrategy(PlayerbotAI* botAI, float dps)
        : FindTargetStrategy(botAI), dps_(dps), targetExpectedLifeTime(1000000)
    {
    }

    void CheckAttacker(Unit* attacker, ThreatManager*) override
    {
        if (Group* group = botAI->GetBot()->GetGroup())
        {
            ObjectGuid guid = group->GetTargetIcon(4);
            if (guid && attacker->GetGUID() == guid)
                return;
        }
        if (!attacker->IsAlive())
            return;

        if (foundHighPriority)
            return;

        if (IsHighPriority(attacker))
        {
            result = attacker;
            foundHighPriority = true;
            return;
        }
        float expectedLifeTime = attacker->GetHealth() / dps_;
        // Unit* victim = attacker->GetVictim();
        if (!result || IsBetter(attacker, result))
        {
            targetExpectedLifeTime = expectedLifeTime;
            result = attacker;
        }
    }
    bool IsBetter(Unit* new_unit, Unit* old_unit)
    {
        float new_time = new_unit->GetHealth() / dps_;
        float old_time = old_unit->GetHealth() / dps_;
        // [5-20] > (5-0] > (20-inf)
        int new_level = GetIntervalLevel(new_unit);
        int old_level = GetIntervalLevel(old_unit);
        if (new_level != old_level)
            return new_level > old_level;

        // attack enemy in range and with lowest health
        int level = new_level;
        Player* bot = botAI->GetBot();
        if (level == 10)
        {
            Unit* combo_unit = bot->GetComboTarget();
            if (new_unit == combo_unit)
                return true;

            return new_time < old_time;
        }
        // all targets are far away, choose the closest one
        return bot->GetDistance(new_unit) < bot->GetDistance(old_unit);
    }
    int32_t GetIntervalLevel(Unit* unit)
    {
        float dis = unit->GetDistance(botAI->GetBot());
        float attackRange = PlayerbotAI::IsRanged(botAI->GetBot()) ? sPlayerbotAIConfig.SpellDistance
                                                                   : sPlayerbotAIConfig.MeleeDistance;
        attackRange += 5.0f;
        int level = dis < attackRange ? 10 : 0;
        return level;
    }

protected:
    float dps_;
    float targetExpectedLifeTime;
};

// Timed on every calculation, also while an icon decides, and kept while the mob is out of sight: the hold runs once.
void DpsTargetValue::TimeAttackers()
{
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
        _firstSeen.try_emplace(guid, getMSTime());

    std::erase_if(_firstSeen, [this](auto const& seen)
    {
        Unit* unit = botAI->GetUnit(seen.first);
        return !unit || !unit->IsAlive() || !unit->IsInCombat();
    });
}

// A mob that has just joined is the tank's to hit first: a damage dealer stays on what the tank already holds. Only a
// preference, and only for a moment - mobs the tank never goes to must still be killed.
void DpsTargetValue::HoldForTank(GuidSet& exclusions)
{
    constexpr uint32 HOLD_MS = 3000;
    Unit* tank = AI_VALUE(Unit*, "main tank");
    Group* group = bot->GetGroup();
    if (!group || !tank || tank == bot || !tank->IsAlive() || !bot->GetMap()->IsNonRaidDungeon())
        return;

    float const reach =
        (PlayerbotAI::IsRanged(bot) ? sPlayerbotAIConfig.SpellDistance : sPlayerbotAIConfig.MeleeDistance) + 5.0f;
    ObjectGuid const moon = group->GetTargetIcon(4);
    Unit* current = AI_VALUE(Unit*, "current target");
    GuidVector const prioritized = AI_VALUE(GuidVector, "prioritized targets");
    GuidVector fresh;
    bool alternative = false;
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsAlive() || exclusions.count(guid))
            continue;

        if (unit->GetThreatMgr().GetThreat(tank) > 0.0f)
        {
            alternative = alternative || (guid != moon && unit->GetDistance(bot) < reach &&
                                          !unit->HasBreakableByDamageCrowdControlAura());
            continue;
        }
        // Not one this bot is already on, nor one whose victim is stunned: that member cannot wait for the tank.
        Unit* victim = unit->GetThreatMgr().GetLastVictim();
        auto const seen = _firstSeen.find(guid);
        if (unit != current && unit->GetThreatMgr().GetThreat(bot) <= 0.0f && seen != _firstSeen.end() &&
            getMSTimeDiff(seen->second, getMSTime()) < HOLD_MS &&
            !(victim && victim != tank && victim->HasUnitState(UNIT_STATE_STUNNED)) &&
            std::find(prioritized.begin(), prioritized.end(), guid) == prioritized.end())
            fresh.push_back(guid);
    }
    if (alternative)
        exclusions.insert(fresh.begin(), fresh.end());
}

// Kept from a target beside a pack nobody pulled, a melee dps hits what the tank holds meanwhile: a rogue stood idle for
// 22 s, the skull on a Horde Ranger 14 yd from the tank and a Berserker in the tank's face (lfull821 realm 6). Not the
// tank's own target, which changes every few seconds.
Unit* DpsTargetValue::Calculate()
{
    Unit* pick = Pick();
    if (!pick || !bot->GetMap()->IsNonRaidDungeon() || bot->IsWithinMeleeRange(pick) ||
        !ReachTargetAction::WakesPackAhead(botAI, pick))
        return pick;

    // Read again: the cached value WakesPackAhead saw may have run out in between.
    Unit* tank = AI_VALUE(Unit*, "main tank");
    if (!tank)
        return pick;

    Unit* current = AI_VALUE(Unit*, "current target");
    GuidSet const exclusions = GatherStrategyTargetExclusions(botAI, TargetValueExclusionType::DpsTarget);
    Unit* held = nullptr;
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsAlive() || unit == pick || unit->GetVictim() != tank || !tank->IsWithinMeleeRange(unit) ||
            unit->HasBreakableByDamageCrowdControlAura() || exclusions.count(guid))
            continue;
        if (unit == current)
            return unit;
        if (!held || bot->GetDistance(unit) < bot->GetDistance(held))
            held = unit;
    }
    return held ? held : pick;
}

Unit* DpsTargetValue::Pick()
{
    TimeAttackers();
    GuidSet exclusions = GatherStrategyTargetExclusions(botAI, TargetValueExclusionType::DpsTarget);
    Unit* rti = RtiTargetValue::Calculate();
    if (rti && exclusions.find(rti->GetGUID()) == exclusions.end())
        return rti;

    HoldForTank(exclusions);

    float dps = AI_VALUE(float, "estimated group dps");

    if (botAI->GetNearGroupMemberCount() > 3)
    {
        if (PlayerbotAI::IsCaster(bot))
        {
            // Caster find target strategy avoids casting spells on enemies
            // with too low health to ensure the effectiveness of casting
            CasterFindTargetSmartStrategy strategy(botAI, dps);
            return TargetValue::FindTarget(&strategy, exclusions);
        }
        else if (PlayerbotAI::IsCombo(bot))
        {
            ComboFindTargetSmartStrategy strategy(botAI, dps);
            return TargetValue::FindTarget(&strategy, exclusions);
        }
    }
    GeneralFindTargetSmartStrategy strategy(botAI, dps);
    return TargetValue::FindTarget(&strategy, exclusions);
}

class FindMaxHpTargetStrategy : public FindTargetStrategy
{
public:
    FindMaxHpTargetStrategy(PlayerbotAI* botAI) : FindTargetStrategy(botAI), maxHealth(0) {}

    void CheckAttacker(Unit* attacker, ThreatManager*) override
    {
        if (Group* group = botAI->GetBot()->GetGroup())
        {
            ObjectGuid guid = group->GetTargetIcon(4);
            if (guid && attacker->GetGUID() == guid)
                return;
        }

        if (!result || result->GetHealth() < attacker->GetHealth())
            result = attacker;
    }

protected:
    float maxHealth;
};

Unit* DpsAoeTargetValue::Calculate()
{
    GuidSet const exclusions = GatherStrategyTargetExclusions(botAI, TargetValueExclusionType::DpsTarget);
    Unit* rti = RtiTargetValue::Calculate();
    if (rti && exclusions.find(rti->GetGUID()) == exclusions.end())
        return rti;

    FindMaxHpTargetStrategy strategy(botAI);
    return TargetValue::FindTarget(&strategy, exclusions);
}
