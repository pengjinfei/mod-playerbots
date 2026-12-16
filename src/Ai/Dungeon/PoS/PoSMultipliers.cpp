/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "PoSMultipliers.h"
#include "AttackAction.h"
#include "ChooseTargetActions.h"
#include "GenericSpellActions.h"
#include "MovementActions.h"
#include "Playerbots.h"
#include "PoSActions.h"
#include "PoSTriggers.h"
#include "ReachTargetActions.h"
#include "ThreatHelpers.h"

float ColdwraithMultiplier::GetValue(Action* action)
{
    // The priest was still out of combat when rebuffing drew both opening Frostbolts (h2 r6).
    if (dynamic_cast<GroupBuffSpellAction*>(action))
    {
        Unit* tank = AI_VALUE(Unit*, "main tank");
        if (tank && tank->IsInCombat())
            for (auto const& [guid, ref] : tank->GetThreatMgr().GetThreatenedByMeList())
                if (Unit* caster = ref->GetOwner())
                    if (caster->GetEntry() == NPC_WRATHBONE_COLDWRAITH && caster->IsSummon() && caster->IsAlive())
                        return 0.0f;
        return 1.0f;
    }

    // Fleeing a tanked Warrior can put the Coldwraith beyond the tank's healer leash.
    if (dynamic_cast<FleeAction*>(action) && PlayerbotAI::IsHeal(bot))
    {
        Unit* target = AI_VALUE(Unit*, "current target");
        Unit* tank = AI_VALUE(Unit*, "main tank");
        if (!tank || !tank->IsPlayer() || !target || target->GetEntry() != NPC_FALLEN_WARRIOR || !target->IsSummon() ||
            target->GetVictim() != tank)
            return 1.0f;

        PlayerbotAI* tankAI = GET_PLAYERBOT_AI(tank->ToPlayer());
        if (!tankAI)
            return 1.0f;

        for (Unit* attacker : bot->getAttackers())
            if (attacker->IsWithinMeleeRange(bot))
                return 1.0f;

        float const margin = tankAI->GetRange("heal") - sPlayerbotAIConfig.FleeDistance;
        for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
            if (Unit* unit = botAI->GetUnit(guid))
                if (unit->GetEntry() == NPC_WRATHBONE_COLDWRAITH && unit->IsAlive() && bot->GetExactDist(unit) > margin)
                    return 0.0f;

        return 1.0f;
    }

    if (!PlayerbotAI::IsDps(bot))
        return 1.0f;
    if (!dynamic_cast<DpsAssistAction*>(action) && action->getThreatType() != Action::ActionThreatType::Aoe)
        return 1.0f;
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
        if (Unit* unit = botAI->GetUnit(guid))
            if (unit->GetEntry() == NPC_WRATHBONE_COLDWRAITH && unit->IsAlive())
                return 0.0f;
    return 1.0f;
}

float TyrannusMultiplier::GetValue(Action* action)
{
    if (!PlayerbotAI::IsDps(bot))
        return 1.0f;
    if (!dynamic_cast<DpsAssistAction*>(action) && action->getThreatType() != Action::ActionThreatType::Aoe)
        return 1.0f;
    Unit* boss = FindThreatTarget(bot, "scourgelord tyrannus");
    return boss && boss->IsAlive() && boss->IsInCombat() ? 0.0f : 1.0f;
}

float OverlordsBrandMultiplier::GetValue(Action* action)
{
    if (!BrandedDamageDealer(bot))
        return 1.0f;
    return dynamic_cast<AttackAction*>(action) || dynamic_cast<DpsAssistAction*>(action) ||
                   action->getThreatType() != Action::ActionThreatType::None
               ? 0.0f
               : 1.0f;
}

float IckAndKrickMultiplier::GetValue(Action* action)
{
    Unit* boss = FindThreatTarget(bot, "ick");
    if (!boss)
        return 1.0f;

    if (dynamic_cast<IckAndKrickAction*>(action))
        return 1.0f;

    bool const poisonNova = boss->HasUnitState(UNIT_STATE_CASTING) &&
                            (boss->FindCurrentSpellBySpellId(SPELL_POISON_NOVA_POS) || boss->FindCurrentSpellBySpellId(SPELL_POISON_NOVA_POS_HC));
    if (poisonNova && bot->GetExactDist2d(boss) < 20.0f)
        return 0.0f;  // Cancel all other actions when we need to handle Poison Nova
    // Nobody outside walks in while it is cast: the priest at 36 yd went to heal the tank, crossed Ick and took the
    // 28.8k nova at 13 yd (pos_amb r7).
    if (poisonNova && dynamic_cast<MovementAction*>(action) && !dynamic_cast<KrickToxicWasteAction*>(action) &&
        !dynamic_cast<AvoidAoeAction*>(action))
        return 0.0f;

    if (bot->GetExactDist2d(boss) < 15.0f && bot->HasAura(SPELL_PURSUIT) && !PlayerbotAI::IsTank(bot))
        return 0.0f;  // Cancel all other actions when we need to handle Pursuit

    if (boss->HasUnitState(UNIT_STATE_CASTING) && (boss->FindCurrentSpellBySpellId(SPELL_EXPLOSIVE_BARRAGE_ICK) ||
                                                  boss->FindCurrentSpellBySpellId(SPELL_EXPLOSIVE_BARRAGE_KRICK)))
    {
        if (!PlayerbotAI::IsHeal(bot))
            return 0.0f;
        // Chasing a healthy ally after dodging walked the priest into three orbs (pos-ambush e2b r7).
        if (dynamic_cast<ReachPartyMemberToHealAction*>(action))
            if (Unit* target = AI_VALUE(Unit*, "party member to heal no los"))
                if (target->GetHealthPct() > sPlayerbotAIConfig.LowHealth)
                    return 0.0f;
    }

    return 1.0f;
}
