/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "EnemyHealerTargetValue.h"
#include "Playerbots.h"
#include "ServerFacade.h"
#include "SpellMgr.h"

Unit* EnemyHealerTargetValue::Calculate()
{
    std::string const spell = qualifier;

    GuidVector attackers = botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get();
    Unit* target = botAI->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    for (ObjectGuid const guid : attackers)
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || unit == target)
            continue;

        if (ServerFacade::instance().GetDistance2d(bot, unit) > botAI->GetRange("spell"))
            continue;

        if (!botAI->IsInterruptableSpellCasting(unit, spell))
            continue;

        Spell* spell = unit->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (spell && spell->m_spellInfo->IsPositive())
            return unit;

        spell = unit->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        if (spell && spell->m_spellInfo->IsPositive())
            return unit;
    }

    return nullptr;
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
