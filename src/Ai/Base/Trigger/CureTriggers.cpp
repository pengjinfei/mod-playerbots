/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CureTriggers.h"

#include "Playerbots.h"
#include "SpellMgr.h"
#include "WorldBuffAction.h"

bool NeedCureTrigger::IsActive()
{
    Unit* target = GetTarget();
    return target && target->IsInWorld() && botAI->HasAuraToDispel(target, dispelType);
}

Value<Unit*>* AttackerAuraDispelTrigger::GetTargetValue()
{
    return context->GetValue<Unit*>("attacker to dispel", std::to_string(dispelType) + " " + spell);
}

// The value already ran the core's dispel test.
bool AttackerAuraDispelTrigger::IsActive() { return GetTarget() != nullptr; }

Value<Unit*>* PartyMemberNeedCureTrigger::GetTargetValue()
{
    return context->GetValue<Unit*>("party member to dispel", dispelType);
}

bool PartyMemberNeedCureTrigger::IsActive()
{
    Unit* target = GetTarget();
    if (!target || !target->IsInWorld())
        return false;

    uint32 const spellId = AI_VALUE2(uint32, "spell id", spell);
    SpellInfo const* info = spellId && bot->HasSpell(spellId) ? sSpellMgr->GetSpellInfo(spellId) : nullptr;
    uint32 const remaining = info ? bot->GetSpellHistory()->GetRemainingGlobalCooldown(info) : 0;
    if (remaining)
    {
        // Check again as the global cooldown ends, before another spell takes the next free turn.
        if (remaining < uint32(checkInterval))
        {
            lastCheckTime -= uint32(checkInterval) - remaining;
            GetTargetValue()->Reset();  // The cached unit or its curse may be gone by then.
        }
        return false;
    }

    return true;
}

bool NeedWorldBuffTrigger::IsActive() { return !WorldBuffAction::NeedWorldBuffs(bot).empty(); }
