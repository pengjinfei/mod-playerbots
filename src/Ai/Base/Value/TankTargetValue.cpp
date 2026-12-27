/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "TankTargetValue.h"
#include "AiObjectContext.h"
#include "AttackersValue.h"
#include "Group.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "Strategy.h"

class FindTargetForTankStrategy : public FindNonCcTargetStrategy
{
public:
    FindTargetForTankStrategy(PlayerbotAI* botAI) : FindNonCcTargetStrategy(botAI), minThreat(0) {}

    void CheckAttacker(Unit* creature, ThreatManager* threatMgr) override
    {
        if (!creature || !creature->IsAlive())
            return;

        Player* bot = botAI->GetBot();
        float threat = threatMgr->GetThreat(bot);
        if (!result)
        {
            minThreat = threat;
            result = creature;
        }
        // neglect if victim is main tank, or no victim (for untauntable target)
        if (Unit* victim = threatMgr->CanHaveThreatList() ? threatMgr->GetCurrentVictim() : creature->GetVictim())
        {
            if (victim->ToPlayer() && PlayerbotAI::IsMainTank(victim->ToPlayer()))
                return;
        }
        if (minThreat >= threat)
        {
            minThreat = threat;
            result = creature;
        }
    }

protected:
    float minThreat;
};

class FindTankTargetSmartStrategy : public FindTargetStrategy
{
public:
    FindTankTargetSmartStrategy(PlayerbotAI* botAI) : FindTargetStrategy(botAI) {}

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

        // A passive unit that attacks no one can never be held, so "not held yet" ranked it above everything: the
        // tank spent 90% of Amanitar's fight on her mushrooms, which respawn in place (Ahn'kahet heroic, 2026-09-25).
        if (Creature* creature = attacker->ToCreature())
            if (creature->HasReactState(REACT_PASSIVE) && !creature->GetVictim())
                return;

        if (!result || IsBetter(attacker, result))
            result = attacker;
    }
    bool IsBetter(Unit* new_unit, Unit* old_unit)
    {
        Player* bot = botAI->GetBot();
        // if group has multiple tanks, explicit main tank just focus on the current target
        Unit* currentTarget = botAI->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
        if (currentTarget && PlayerbotAI::IsExplicitMainTank(bot) && PlayerbotAI::GetGroupTankNum(bot) > 1)
        {
            if (old_unit == currentTarget)
                return false;

            if (new_unit == currentTarget)
                return true;
        }
        float new_threat = new_unit->GetThreatMgr().GetThreat(bot);
        float old_threat = old_unit->GetThreatMgr().GetThreat(bot);
        float new_dis = bot->GetDistance(new_unit);
        float old_dis = bot->GetDistance(old_unit);
        // not held? -> slipping? -> withinMelee? -> distance, or threat lead within melee
        if (GetIntervalLevel(new_unit) != GetIntervalLevel(old_unit))
            return GetIntervalLevel(new_unit) > GetIntervalLevel(old_unit);

        // Held but none in reach: walk to the nearest. The least threat picked an elemental 22 yd out, past the leash to
        // the healer, and the tank stood 7 s with a caster 8 yd away (Ahn'kahet heroic, hpass841 realm 5).
        int32_t interval = GetIntervalLevel(new_unit);
        if (interval >= 2 || (interval == 0 && bot->GetMap()->IsNonRaidDungeon()))
            return new_dis < old_dis;

        // In reach: the one nearest to being pulled off first. The least own threat left the focus target alone: in 63 of
        // 73 pulls the tank had spent the 8 s before mostly on other mobs (five-man heroics, round 105).
        if (interval == 1 && bot->GetMap()->IsNonRaidDungeon())
            return ThreatLead(new_unit) < ThreatLead(old_unit);

        return new_threat < old_threat;
    }
    // Threat another member still has to gain to lead the list, counted as in PlayerbotAI::IsThreatSlipping.
    float ThreatLead(Unit* unit)
    {
        Player* bot = botAI->GetBot();
        ThreatManager& mgr = unit->GetThreatMgr();
        float const own = mgr.GetThreat(bot);
        float lead = own;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->GetSource();
                if (!member || member == bot || !member->IsAlive() || PlayerbotAI::IsTank(member))
                    continue;
                float const margin = member->IsWithinMeleeRange(unit) ? 1.0f : 1.15f;
                lead = std::min(lead, own * margin - mgr.GetThreat(member));
            }
        return lead;
    }
    int32_t GetIntervalLevel(Unit* unit)
    {
        if (!botAI->HasAggro(unit))
            return 3;

        // Held, but someone else leads its threat list: next, and kept until the tank leads again.
        if (botAI->IsThreatSlipping(unit))
            return 2;

        if (botAI->GetBot()->IsWithinMeleeRange(unit))
            return 1;

        return 0;
    }
};

Unit* TankTargetValue::Calculate()
{
    GuidSet const exclusions = GatherStrategyTargetExclusions(botAI, TargetValueExclusionType::TankTarget);
    std::string const rti = botAI->GetAiObjectContext()->GetValue<std::string>("rti")->Get();
    Unit* rtiTarget = RtiTargetValue::Calculate();
    if (rtiTarget && exclusions.find(rtiTarget->GetGUID()) == exclusions.end())
    {
        Unit* victim = rtiTarget->GetVictim();

        if (victim && victim != bot)
        {
            if (Player* victimPlayer = victim->ToPlayer())
            {
                // rti target is attacking a non-tank player
                if (!PlayerbotAI::IsTank(victimPlayer))
                    return rtiTarget;
                // rti target is attacking a tank player, check if the tank is a bot and has the same rti setting
                PlayerbotAI* victimBotAI = GET_PLAYERBOT_AI(victimPlayer);
                if (!victimBotAI || victimBotAI->GetAiObjectContext()->GetValue<std::string>("rti")->Get() != rti)
                    return rtiTarget;
            }
        }
    }

    // FindTargetForTankStrategy strategy(botAI);
    FindTankTargetSmartStrategy strategy(botAI);
    return FindTarget(&strategy, exclusions);
}
