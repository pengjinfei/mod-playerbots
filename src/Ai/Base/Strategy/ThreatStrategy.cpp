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

// One average swing as the character sheet shows it, attack power included, before armor.
static float WeaponSwing(Player* bot, WeaponAttackType att)
{
    auto const average = [bot](uint16 low, uint16 high)
    { return (bot->GetFloatValue(low) + bot->GetFloatValue(high)) / 2.0f; };
    if (att == OFF_ATTACK)
        return bot->haveOffhandWeapon() ? average(UNIT_FIELD_MINOFFHANDDAMAGE, UNIT_FIELD_MAXOFFHANDDAMAGE) : 0.0f;
    if (att == RANGED_ATTACK)
        return average(UNIT_FIELD_MINRANGEDDAMAGE, UNIT_FIELD_MAXRANGEDDAMAGE);
    return average(UNIT_FIELD_MINDAMAGE, UNIT_FIELD_MAXDAMAGE);
}

static float WeaponSpellDamage(Player* bot, Unit* target, SpellInfo const* info)
{
    WeaponAttackType const att = info->DmgClass == SPELL_DAMAGE_CLASS_RANGED                    ? RANGED_ATTACK
                                 : info->HasAttribute(SPELL_ATTR3_REQUIRES_OFF_HAND_WEAPON) ? OFF_ATTACK
                                                                                                : BASE_ATTACK;
    bool weapon = false;
    float flat = 0.0f;
    float pct = 1.0f;
    for (uint8 i = EFFECT_0; i < MAX_SPELL_EFFECTS; ++i)
        switch (info->Effects[i].Effect)
        {
            case SPELL_EFFECT_WEAPON_DAMAGE:
            case SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL:
            case SPELL_EFFECT_NORMALIZED_WEAPON_DMG:
                weapon = true;
                flat += info->Effects[i].CalcValue(bot);
                break;
            case SPELL_EFFECT_WEAPON_PERCENT_DAMAGE:
                weapon = true;
                pct *= info->Effects[i].CalcValue(bot) / 100.0f;
                break;
            default:
                break;
        }
    if (!weapon)
        return 0.0f;
    float const damage = (WeaponSwing(bot, att) + flat) * pct;
    if (!(info->SchoolMask & SPELL_SCHOOL_MASK_NORMAL))
        return damage;
    return Unit::CalcArmorReducedDamage(bot, target, damage, info);
}

// Direct damage as a crit: without it the mage still pulled with crits of twice the estimate (5 of the 14 pulls left in
// lpass1051 and hpass1052). Counting weapon attacks as nothing, a rogue used Mutilate at 98% of the tank's threat, was
// at 119% after it and dead 6 s later (lfull1113 realm 2); 48 of 72 rogue pulls had such an attack in the 2.5 s before.
// shortcut: DoTs and poisons count as nothing, add them if rogues still pull.
float ThreatCeilingMultiplier::ExpectedThreat(Unit* target, SpellInfo const* info) const
{
    float damage = WeaponSpellDamage(bot, target, info);
    for (uint8 i = EFFECT_0; i < MAX_SPELL_EFFECTS; ++i)
    {
        if (info->Effects[i].Effect == SPELL_EFFECT_SCHOOL_DAMAGE)
            damage += bot->SpellDamageBonusDone(target, info, info->Effects[i].CalcValue(bot), SPELL_DIRECT_DAMAGE, i);
        // Mutilate is two spells of its own, one for each hand.
        else if (info->Effects[i].Effect == SPELL_EFFECT_TRIGGER_SPELL)
            if (SpellInfo const* hit = sSpellMgr->GetSpellInfo(info->Effects[i].TriggerSpell))
                damage += WeaponSpellDamage(bot, target, hit);
    }
    return 2.0f * damage;
}

// Interrupts, stuns, silences, dispels, threat drops and leaps away go out however high the threat is: that is when they
// matter most.
static bool IsControlOrThreatDrop(SpellInfo const* info)
{
    constexpr uint32 SOULSHATTER = 29858;  // only a dummy effect
    return info->Id == SOULSHATTER || info->HasEffect(SPELL_EFFECT_INTERRUPT_CAST) ||
           info->HasEffect(SPELL_EFFECT_THREAT) || info->HasEffect(SPELL_EFFECT_DISPEL) ||
           info->HasEffect(SPELL_EFFECT_STEAL_BENEFICIAL_BUFF) || info->HasEffect(SPELL_EFFECT_LEAP) ||
           info->HasEffect(SPELL_EFFECT_LEAP_BACK) || info->HasAura(SPELL_AURA_MOD_STUN) ||
           info->HasAura(SPELL_AURA_MOD_SILENCE);
}

float ThreatCeilingMultiplier::GetValue(Action* action)
{
    if (!action || action->getThreatType() == Action::ActionThreatType::None ||
        dynamic_cast<CastHealingSpellAction*>(action))
        return 1.0f;
    if (!bot->GetGroup() || !bot->GetMap()->IsNonRaidDungeon() || PlayerbotAI::IsTank(bot))
        return 1.0f;

    // Dead before it reaches anybody.
    Unit* target = action->GetTarget();
    if (!target || !target->CanHaveThreatList() || target->GetHealth() < bot->GetMaxHealth())
        return 1.0f;

    Unit* tank = AI_VALUE(Unit*, "main tank");
    if (!tank || tank == bot || !tank->IsAlive() || !tank->IsInMap(bot))
        return 1.0f;

    ThreatManager& threat = target->GetThreatMgr();
    if (threat.GetFixateTarget())
        return 1.0f;

    CastSpellAction* cast = dynamic_cast<CastSpellAction*>(action);
    SpellInfo const* info = cast ? sSpellMgr->GetSpellInfo(AI_VALUE2(uint32, "spell id", cast->getSpell())) : nullptr;
    if (info && IsControlOrThreatDrop(info))
        return 1.0f;

    // What the bot does now is threat for the tank. Not ThreatManager::HasRedirects: Vigilance is one too, for 10%.
    constexpr uint32 TRICKS_OF_THE_TRADE = 57934, TRICKS_PROC = 59628, MISDIRECTION = 34477, MISDIRECTION_PROC = 35079;
    for (uint32 redirect : { TRICKS_OF_THE_TRADE, TRICKS_PROC, MISDIRECTION, MISDIRECTION_PROC })
        if (bot->HasAura(redirect))
            return 1.0f;

    float const mine = threat.GetThreat(bot);
    float const tanks = threat.GetThreat(tank);
    if (target->GetVictim() == bot)
        return target->IsWithinMeleeRange(tank) && !tank->HasUnitState(UNIT_STATE_LOST_CONTROL) && tanks > 0.5f * mine
                   ? 0.0f
                   : 1.0f;
    if (target->GetVictim() != tank)
        return 1.0f;
    // A caster shooting at the tank from afar, which the tank is not on: nobody would ever hit it if the group waited.
    if (!target->IsWithinMeleeRange(tank) && tank->GetVictim() != target)
        return 1.0f;

    float coming = info ? ExpectedThreat(target, info) : 0.0f;
    // The swings that land before the next decision, whatever is held back.
    if (bot->GetVictim() == target && bot->HasUnitState(UNIT_STATE_MELEE_ATTACKING))
    {
        float const swings = WeaponSwing(bot, BASE_ATTACK) + WeaponSwing(bot, OFF_ATTACK);
        coming += Unit::CalcArmorReducedDamage(bot, target, swings, nullptr);
    }
    // A missile on its way has not added its threat yet.
    Spell const* flying = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    if (flying && flying->getState() == SPELL_STATE_DELAYED &&
        flying->m_targets.GetUnitTargetGUID() == target->GetGUID())
        coming += ExpectedThreat(target, flying->GetSpellInfo());

    return mine + coming < (target->IsWithinMeleeRange(bot) ? 1.1f : 1.3f) * tanks ? 1.0f : 0.0f;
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
