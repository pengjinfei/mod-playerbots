/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "ShamanActions.h"
#include "Action.h"
#include "AttackersValue.h"
#include "CellImpl.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "Spell.h"
#include "SpellMgr.h"
#include "ThreatManager.h"
#include "TotemsShamanStrategy.h"
#include <list>

bool CastTotemAction::isUseful()
{
    return CastBuffSpellAction::isUseful()
        && !AI_VALUE2(bool, "has totem", name)
        && !botAI->HasAura(buff, bot);
}

bool CastMagmaTotemAction::isUseful() {
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target || !bot->IsWithinMeleeRange(target))
        return false;

    return CastTotemAction::isUseful() && !AI_VALUE2(bool, "has totem", name);
}

bool CastFireNovaAction::isUseful() {
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target)
        return false;

    Creature* fireTotem = bot->GetMap()->GetCreature(bot->m_SummonSlot[1]);
    if (!fireTotem)
        return false;

    if (target->GetDistance(fireTotem) > 8.0f)
        return false;

    return CastMeleeSpellAction::isUseful();
}

bool CastCleansingTotemAction::isUseful()
{
    return CastTotemAction::isUseful() && !AI_VALUE2(bool, "has totem", "mana tide totem");
}

// Will only cast Stoneclaw Totem if low on health and not in a group
bool CastStoneclawTotemAction::isUseful()
{
    return !bot->GetGroup();
}

static float EstimatedCritDamage(Player* bot, SpellInfo const* info)
{
    SpellEffectInfo const& hit = info->Effects[EFFECT_0];
    SpellBonusEntry const* bonus = sSpellMgr->GetSpellBonusData(info->Id);
    float const coeff = bonus ? bonus->direct_damage : hit.BonusMultiplier;
    return 2.0f * (hit.BasePoints + hit.DieSides + coeff * bot->SpellBaseDamageBonusDone(info->GetSchoolMask()));
}

bool CastThunderstormAction::isUseful()
{
    if (!CastSpellAction::isUseful())
        return false;

    bool const knockback = IsBlocked(bot, SPELL_GLYPH_OF_THUNDERSTORM);
    Unit* tank =
        !knockback && bot->GetMap()->IsNonRaidDungeon() && bot->GetGroup() ? AI_VALUE(Unit*, "main tank") : nullptr;
    if (!knockback && (!tank || tank == bot || !tank->IsAlive() || !tank->IsInMap(bot)))
        return true;

    uint32 const spellId = AI_VALUE2(uint32, "spell id", spell);
    SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
    if (!info || bot->GetSpellHistory()->HasCooldown(spellId))
        return false;

    // The glyph removes knockback but still deals damage. Leave the tank room for a crit on every mob
    // it holds: three changed targets together with only 752 threat to spare (Drak'Tharon, hx2 realm 7).
    SpellEffectInfo const& hit = info->Effects[EFFECT_0];
    float const burst = knockback ? 0.0f : EstimatedCritDamage(bot, info);
    float const blastRadius = hit.CalcRadius(bot) + bot->GetLeewayBonusRadius();
    std::list<Unit*> units;
    Acore::AnyUnfriendlyUnitInObjectRangeCheck check(bot, bot, blastRadius);
    Acore::UnitListSearcher<Acore::AnyUnfriendlyUnitInObjectRangeCheck> searcher(bot, units, check);
    Cell::VisitObjects(bot, searcher, blastRadius);
    Spell const* pending = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    for (Unit* unit : units)
    {
        if (unit->GetExactDist(bot) > blastRadius + (unit->IsControlledByPlayer() ? 0.0f : unit->GetCombatReach()) ||
            !AttackersValue::IsPossibleTarget(unit, bot, blastRadius))
            continue;
        if (knockback)
            return false;
        if (unit->GetVictim() != tank)
            continue;

        // A missile already on its way hasn't added its threat yet.
        if (pending && pending->getState() == SPELL_STATE_DELAYED &&
            pending->m_targets.GetUnitTargetGUID() == unit->GetGUID() &&
            pending->GetSpellInfo()->HasEffect(SPELL_EFFECT_SCHOOL_DAMAGE))
            return false;

        if (unit->GetThreatMgr().GetThreat(tank) - unit->GetThreatMgr().GetThreat(bot) < burst)
            return false;
    }
    return true;
}

// Will only cast Lava Burst if Flame Shock is on the target
bool CastLavaBurstAction::isUseful()
{
    Unit* target = GetTarget();
    if (!target)
        return false;

    static const uint32 FLAME_SHOCK_SPELL_IDS[] =
        {8050, 8052, 8053, 10447, 10448, 29228, 25457, 49232, 49233};

    ObjectGuid botGuid = bot->GetGUID();
    for (uint32 spellId : FLAME_SHOCK_SPELL_IDS)
    {
        if (!target->HasAura(spellId, botGuid))
            continue;

        // Flame Shock guarantees a crit. At the start of a pull even a low threat percentage can be too close.
        if (bot->GetGroup() && bot->GetMap()->IsNonRaidDungeon())
        {
            Unit* tank = AI_VALUE(Unit*, "main tank");
            if (tank && tank != bot && tank->IsAlive() && target->GetVictim() == tank)
            {
                SpellInfo const* info = sSpellMgr->GetSpellInfo(AI_VALUE2(uint32, "spell id", spell));
                ThreatManager& threat = target->GetThreatMgr();
                if (info && threat.GetThreat(tank) - threat.GetThreat(bot) < EstimatedCritDamage(bot, info))
                    return false;
            }
        }
        return true;
    }

    return false;
}

// Logic for making a guardian (spirit wolf) use a spell (spirit walk)
// There is no existing code for guardians casting spells in the AC/Playerbots repo.
bool CastSpiritWalkAction::Execute(Event /*event*/)
{
    constexpr uint32 SPIRIT_WOLF = 29264;
    constexpr uint32 SPIRIT_WALK_SPELL = 58875;

    for (Unit* unit : bot->m_Controlled)
    {
        if (unit->GetEntry() == SPIRIT_WOLF && unit->HasSpell(SPIRIT_WALK_SPELL))
        {
            unit->CastSpell(unit, SPIRIT_WALK_SPELL, false);
            return true;
        }
    }

    return false;
}

// Set Strategy Assigned Totems (Actions) - First, it checks
// the highest-rank spell the bot knows for each totem type,
// then adds it to the Call of the Elements bar.
bool SetTotemAction::Execute(Event /*event*/)
{
    uint32 totemSpell = 0;
    for (size_t i = 0; i < totemSpellIdsCount; ++i)
    {
        if (bot->HasSpell(totemSpellIds[i]))
        {
            totemSpell = totemSpellIds[i];
            break;
        }
    }

    if (!totemSpell)
        return false;

    if (ActionButton const* button = bot->GetActionButton(actionButtonId);
        button && button->GetType() == ACTION_BUTTON_SPELL &&
        button->GetAction() == totemSpell)
    {
        return false;
    }

    bot->addActionButton(actionButtonId, totemSpell, ACTION_BUTTON_SPELL);
    return true;
}

Value<Unit*>* CastPurgeAction::GetTargetValue()
{
    return context->GetValue<Unit*>("attacker to dispel", std::to_string(DISPEL_MAGIC) + " purge");
}
