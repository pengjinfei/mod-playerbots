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
#include "PoSActions.h"
#include "PoSTriggers.h"
#include "ThreatHelpers.h"

float ColdwraithMultiplier::GetValue(Action* action)
{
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

    if (!PlayerbotAI::IsHeal(bot) && boss->HasUnitState(UNIT_STATE_CASTING) && (boss->FindCurrentSpellBySpellId(SPELL_EXPLOSIVE_BARRAGE_ICK) || boss->FindCurrentSpellBySpellId(SPELL_EXPLOSIVE_BARRAGE_KRICK)))
        return 0.0f;  // Cancel all other actions when we need to handle Explosive Barrage

    return 1.0f;
}
