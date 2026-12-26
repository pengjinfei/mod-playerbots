/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "EnemyHealerTargetValue.h"
#include "DungeonRunStrategy.h"
#include "Playerbots.h"
#include "ServerFacade.h"
#include "SpellMgr.h"

bool IsBeingCast(Spell const* cast)
{
    return cast->getState() == SPELL_STATE_CASTING ||
           (cast->getState() == SPELL_STATE_PREPARING && cast->GetCastTime() > 0);
}

bool CanBeInterrupted(Spell const* cast)
{
    SpellInfo const* info = cast->GetSpellInfo();
    if (info->PreventionType != SPELL_PREVENTION_TYPE_SILENCE || !IsBeingCast(cast))
        return false;
    return cast->GetCurrentContainer() == CURRENT_CHANNELED_SPELL
               ? (info->ChannelInterruptFlags & CHANNEL_INTERRUPT_FLAG_INTERRUPT) != 0
               : (info->InterruptFlags & SPELL_INTERRUPT_FLAG_INTERRUPT) != 0;
}

CastThreat GetCastThreat(Player* bot, Unit* caster)
{
    CastThreat worst = CastThreat::Ordinary;
    for (CurrentSpellTypes slot : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
    {
        Spell* cast = caster->GetCurrentSpell(slot);
        if (!cast || !IsBeingCast(cast))
            continue;

        SpellInfo const* info = cast->GetSpellInfo();
        for (AuraType aura : {SPELL_AURA_PERIODIC_HEAL, SPELL_AURA_MOD_POSSESS, SPELL_AURA_MOD_CONFUSE,
                              SPELL_AURA_MOD_CHARM, SPELL_AURA_AOE_CHARM, SPELL_AURA_MOD_FEAR, SPELL_AURA_MOD_STUN,
                              SPELL_AURA_MOD_SILENCE, SPELL_AURA_MOD_PACIFY_SILENCE})
            if (info->HasAura(aura))
                return CastThreat::Control;
        if (info->HasEffect(SPELL_EFFECT_HEAL) || info->HasEffect(SPELL_EFFECT_HEAL_PCT) ||
            info->HasEffect(SPELL_EFFECT_HEAL_MAX_HEALTH))
            return CastThreat::Control;

        if (info->IsPositive())
        {
            worst = CastThreat::Heavy;
            continue;
        }

        // One that hits several is measured against the bot, not against the tank it is aimed at.
        Unit* victim = ObjectAccessor::GetUnit(*caster, cast->m_targets.GetUnitTargetGUID());
        if (!victim || info->IsAffectingArea())
            victim = bot;
        int32 damage = 0;
        for (SpellEffectInfo const& effect : info->GetEffects())
        {
            if (effect.Effect != SPELL_EFFECT_SCHOOL_DAMAGE)
                continue;
            damage += effect.CalcValue(caster);
            if (effect.ChainTarget > 1)
                victim = bot;
        }
        if (damage >= int32(victim->CountPctFromCurHealth(30)) && damage > 0)
            worst = CastThreat::Heavy;
    }

    return worst;
}

// In the interrupt's own reach.
static bool InReach(Player* bot, Unit* unit, SpellInfo const* interrupt)
{
    return bot->IsWithinCombatRange(unit, interrupt->GetMaxRange(false, bot)) && bot->IsWithinLOSInMap(unit);
}

Unit* EnemyHealerTargetValue::Calculate()
{
    uint32 const spellId = AI_VALUE2(uint32, "spell id", qualifier);
    SpellInfo const* interrupt = spellId ? sSpellMgr->GetSpellInfo(spellId) : nullptr;
    if (!interrupt)
        return nullptr;

    Unit* target = AI_VALUE(Unit*, "current target");
    Unit* best = nullptr;
    CastThreat worst = CastThreat::Ordinary;
    for (ObjectGuid const guid : AI_VALUE(GuidVector, "attackers"))
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !botAI->IsInterruptableSpellCasting(unit, qualifier))
            continue;

        CastThreat const threat = GetCastThreat(bot, unit);
        if (threat < worst || threat == CastThreat::Ordinary || (threat == worst && unit != target))
            continue;

        // Out of reach, it would hide the one next to the bot; before the tank has it, the bot would pull it.
        if (!InReach(bot, unit, interrupt) || !DungeonRunStrategy::CanAssistTarget(botAI, unit))
            continue;

        best = unit;
        worst = threat;
    }

    return best;
}

bool ControlCasterInFightValue::Calculate()
{
    uint32 const spellId = AI_VALUE2(uint32, "spell id", qualifier);
    SpellInfo const* interrupt = spellId ? sSpellMgr->GetSpellInfo(spellId) : nullptr;
    if (!interrupt)
        return false;

    bool found = false;
    for (ObjectGuid const guid : AI_VALUE(GuidVector, "attackers"))
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsAlive())
            continue;

        if (botAI->IsInterruptableSpellCasting(unit, qualifier) && GetCastThreat(bot, unit) == CastThreat::Control)
            known.insert(unit->GetEntry());

        found |= known.count(unit->GetEntry()) && !unit->IsImmunedToSpell(interrupt) &&
                 !unit->HasBreakableByDamageCrowdControlAura() && InReach(bot, unit, interrupt);
    }

    return found;
}

Unit* AttackerToDispelValue::Calculate()
{
    // qualifier "<dispel type> <spell name>", e.g. "1 purge"
    std::size_t const sep = qualifier.find(' ');
    if (sep == std::string::npos)
        return nullptr;
    uint32 const dispelType = atoi(qualifier.c_str());
    uint32 const spellId = AI_VALUE2(uint32, "spell id", qualifier.substr(sep + 1));
    SpellInfo const* spellInfo = spellId ? sSpellMgr->GetSpellInfo(spellId) : nullptr;
    if (!spellInfo)
        return nullptr;

    float const range = botAI->GetRange("spell");
    // The core's own test (Unit::GetDispellableAuraList, as Spell::CheckCast uses it) plus range, immunity, sight.
    auto canStrip = [&](Unit* unit)
    {
        if (!unit || !unit->IsAlive() || ServerFacade::instance().GetDistance2d(bot, unit) > range ||
            unit->IsImmunedToSpell(spellInfo, bot))
            return false;
        DispelChargesList dispellable;
        unit->GetDispellableAuraList(bot, 1 << dispelType, dispellable, spellInfo);
        return !dispellable.empty() && bot->IsWithinLOSInMap(unit);
    };

    Unit* target = botAI->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    if (canStrip(target))
        return target;

    // A healer's global cooldowns belong to its heals: it strips only what it is attacking, as before.
    if (PlayerbotAI::IsHeal(bot))
        return nullptr;

    Unit* best = nullptr;
    float bestDist = range;
    GuidVector attackers = botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get();
    for (ObjectGuid const guid : attackers)
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || unit == target)
            continue;

        float const dist = ServerFacade::instance().GetDistance2d(bot, unit);
        if (dist > bestDist || !canStrip(unit))
            continue;

        best = unit;
        bestDist = dist;
    }

    return best;
}
