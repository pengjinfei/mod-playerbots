/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoLTriggers.h"

#include <algorithm>
#include <cmath>

#include "Playerbots.h"
#include "ThreatHelpers.h"

bool StormforgedLieutenantTrigger::IsActive()
{
    if (!PlayerbotAI::IsDps(bot)) { return false; }

    GuidVector targets = AI_VALUE(GuidVector, "possible targets");

    for (auto& target : targets)
    {
        Unit* unit = botAI->GetUnit(target);
        if (unit && unit->IsInCombat() &&
            unit->GetEntry() == NPC_STORMFORGED_LIEUTENANT)
        {
            return true;
        }
    }
    return false;
}

bool BjarngrimWhirlwindTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "general bjarngrim");
    if (!boss) { return false; }

    return boss->HasUnitState(UNIT_STATE_CASTING) && boss->FindCurrentSpellBySpellId(SPELL_WHIRLWIND_BJARNGRIM);
}

// Follow the tank south across the respawning Slags, only on the pit floor and never up the ramp.
bool BehindInSlagPit(Player* bot, Unit* tank)
{
    return tank && tank != bot && tank->IsAlive() && tank->IsInMap(bot) && !bot->getAttackers().empty() &&
           std::abs(bot->GetPositionZ() - 23.3f) < 1.0f && std::abs(tank->GetPositionZ() - 23.3f) < 1.0f &&
           bot->GetPositionY() - tank->GetPositionY() > 15.0f;
}

bool SlagPitCatchUpTrigger::IsActive()
{
    return bot->IsInCombat() && BehindInSlagPit(bot, AI_VALUE(Unit*, "main tank"));
}

bool SteamThreat(Unit const* source, Unit const* tank)
{
    if (!source || source->GetEntry() != NPC_HOL_STEAMRAGER || !source->IsAlive())
        return false;
    if (source->GetVictim())
        return true;

    // A walking patrol can fire on its first combat update. Do not wait for a victim to appear.
    constexpr float approach = 32.0f;
    return tank && tank->IsAlive() && !source->IsInCombat() && source->isMoving() &&
           source->GetExactDist(tank) <= approach && source->HasInArc(float(M_PI_2), tank) &&
           source->IsWithinLOSInMap(tank);
}

bool SteamExposed(Unit const* source, Position const* point, bool ranged, Unit const* tank)
{
    // Steam Blast also hits at point-blank range, even behind its caster.
    constexpr float radius = 15.0f;
    constexpr float contact = 2.0f;
    constexpr float arc = 53.0f * float(M_PI) / 180.0f;
    constexpr float margin = 2.0f;
    constexpr float wideArc = 70.0f * float(M_PI) / 180.0f;
    float const range = ranged ? radius + margin : radius;
    float const halfArc = (ranged ? wideArc : arc) * 0.5f;
    Unit const* victim = source->GetVictim();
    if (victim && (source->GetExactDist2d(point) <= contact ||
                   (source->GetExactDist2d(point) <= range && source->HasInArc(halfArc * 2.0f, point))))
        return true;

    Unit const* aim = victim ? victim : tank;
    if (!aim || !source->isMoving() || source->IsWithinMeleeRange(aim))
        return false;

    // Intersect the point with the cone swept along the approach, up to contact with the tank.
    float const angle = source->GetAngle(aim);
    float const dx = point->GetPositionX() - source->GetPositionX();
    float const dy = point->GetPositionY() - source->GetPositionY();
    float const along = dx * std::cos(angle) + dy * std::sin(angle);
    float const side = std::abs(dx * std::sin(angle) - dy * std::cos(angle));
    float const travel = std::max(0.0f, source->GetExactDist2d(aim) - contact);
    float const nearest = along - std::clamp(along, 0.0f, travel);
    if (nearest * nearest + side * side <= contact * contact)
        return true;

    float const axial = std::max(along - travel, side / std::tan(halfArc));
    return axial <= along && axial * axial + side * side <= range * range;
}

bool SteamFlankTrigger::IsActive()
{
    if (!bot->IsInCombat() || PlayerbotAI::IsTank(bot))
        return false;

    bool const ranged = PlayerbotAI::IsHeal(bot) || PlayerbotAI::IsRanged(bot);
    Unit* tank = AI_VALUE(Unit*, "main tank");
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "possible targets no los"))
    {
        Unit* unit = botAI->GetUnit(guid);
        if (SteamThreat(unit, tank) && unit->GetVictim() != bot && SteamExposed(unit, bot, ranged, tank))
            return true;
    }
    return false;
}

bool SlagBurstTrigger::IsActive()
{
    if (bot->getClass() != CLASS_ROGUE || !bot->IsInCombat() || !bot->HasSpell(SPELL_HOL_FEINT))
        return false;

    Unit* tank = AI_VALUE(Unit*, "main tank");
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!tank || tank == bot || !target || !bot->IsWithinMeleeRange(target))
        return false;

    // Death Shock reaches 10 yd. Slags dying together can hit for 16k in 3 s even with the tank holding them.
    uint32 dying = 0;
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
    {
        Unit* unit = botAI->GetUnit(guid);
        if (unit && unit->GetEntry() == NPC_HOL_MOLTEN_SLAG && unit->IsAlive() && unit->GetVictim() == tank &&
            unit->GetHealthPct() <= 50.0f && bot->GetExactDist(unit) <= 12.0f && ++dying >= 2)
            return true;
    }
    return false;
}

bool VolkhanTrigger::IsActive()
{
    return FindThreatTarget(bot, "volkhan") && PlayerbotAI::IsDps(bot);
}

bool IonarStaticOverloadTrigger::IsActive()
{
    GuidVector members = AI_VALUE(GuidVector, "group members");
    for (auto& member : members)
    {
        Unit* unit = botAI->GetUnit(member);
        if (unit && unit->HasAura(SPELL_STATIC_OVERLOAD))
        {
            return true;
        }
    }
    return false;
}

bool IonarBallLightningTrigger::IsActive()
{
    if (PlayerbotAI::IsMelee(bot)) { return false; }

    Unit* boss = FindThreatTarget(bot, "ionar");
    if (!boss) { return false; }

    return boss->HasUnitState(UNIT_STATE_CASTING) && boss->FindCurrentSpellBySpellId(SPELL_BALL_LIGHTNING);
}

bool IonarTankAggroTrigger::IsActive()
{
    if (!PlayerbotAI::IsTank(bot)) { return false; }

    if (!FindThreatTarget(bot, "ionar")) { return false; }

    return AI_VALUE2(bool, "has aggro", "current target");
}

bool IonarDisperseTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "ionar");
    if (!boss) { return false; }

    return !bot->CanSeeOrDetect(boss) || boss->FindCurrentSpellBySpellId(SPELL_DISPERSE);
}

bool LokenRangedTrigger::IsActive()
{
    return !PlayerbotAI::IsMelee(bot) && FindThreatTarget(bot, "loken");
}

bool LokenLightningNovaTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "loken");
    if (!boss) { return false; }

    return boss->HasUnitState(UNIT_STATE_CASTING) && boss->FindCurrentSpellBySpellId(SPELL_LIGHTNING_NOVA);
}

Creature* FindAwakeSiegebreaker(Player* bot)
{
    std::list<Creature*> siegebreakers;
    bot->GetCreatureListWithEntryInGrid(siegebreakers, NPC_HOL_TITANIUM_SIEGEBREAKER, 40.0f);
    for (Creature* siegebreaker : siegebreakers)
        if (siegebreaker->IsAlive() && siegebreaker->IsInCombat())
            return siegebreaker;
    return nullptr;
}

// A feared member runs some 15 yd, and in the Hall of the Watchers onto an areatrigger not yet crossed: it wakes
// two to four more guards that go for that member alone, 5 s later (at_hol_hall_of_watchers). The shaman was feared
// with the first shout of a fight, ran into the next trigger and was killed there by the guards it woke
// (hol-run-2026-12-14 b3 realm 7); no shaman cast Tremor Totem in 24 runs, 122 fears on non-tanks.
bool SiegebreakerTremorTotemTrigger::IsActive()
{
    return bot->getClass() == CLASS_SHAMAN && bot->HasSpell(SPELL_HOL_TREMOR_TOTEM) && FindAwakeSiegebreaker(bot) &&
           !AI_VALUE2(bool, "has totem", "tremor totem");
}
