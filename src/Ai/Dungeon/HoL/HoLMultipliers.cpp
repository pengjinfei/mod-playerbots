/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoLMultipliers.h"
#include "Action.h"
#include "ChooseTargetActions.h"
#include "GenericSpellActions.h"
#include "HoLActions.h"
#include "HoLTriggers.h"
#include "MovementActions.h"
#include "Playerbots.h"
#include "ShamanActions.h"
#include "Strategy.h"
#include "ThreatHelpers.h"
#include "WarriorActions.h"

float BjarngrimMultiplier::GetValue(Action* action)
{
    Unit* boss = FindThreatTarget(bot, "general bjarngrim");
    if (!boss || PlayerbotAI::IsHeal(bot)) { return 1.0f; }

    if (boss->HasUnitState(UNIT_STATE_CASTING) && boss->FindCurrentSpellBySpellId(SPELL_WHIRLWIND_BJARNGRIM))
    {
        if (dynamic_cast<MovementAction*>(action) && !dynamic_cast<AvoidWhirlwindAction*>(action))
        {
            return 0.0f;
        }
    }

    // Detect boss adds this way as sometimes they don't get added to threat table on dps bots,
    // and some dps just stand at range and don't engage the boss at all as they can't find the adds
    Unit* boss_add = nullptr;
    GuidVector targets = AI_VALUE(GuidVector, "possible targets no los");

    for (auto i = targets.begin(); i != targets.end(); ++i)
    {
        Unit* unit = botAI->GetUnit(*i);
        if (unit && unit->GetEntry() == NPC_STORMFORGED_LIEUTENANT)
        {
            boss_add = unit;
            break;
        }
    }

    if (!boss_add || PlayerbotAI::IsTank(bot)) { return 1.0f; }

    if (dynamic_cast<DpsAssistAction*>(action))
    {
        return 0.0f;
    }

    if (action->getThreatType() == Action::ActionThreatType::Aoe)
    {
        return 0.0f;
    }

    return 1.0f;
}

float VolkhanMultiplier::GetValue(Action* action)
{
    if (!FindThreatTarget(bot, "volkhan") || !PlayerbotAI::IsDps(bot)) { return 1.0f; }

    if (dynamic_cast<DpsAssistAction*>(action))
    {
        return 0.0f;
    }

    if (action->getThreatType() == Action::ActionThreatType::Aoe)
    {
        return 0.0f;
    }

    return 1.0f;
}

float IonarMultiplier::GetValue(Action* action)
{
    Unit* boss = FindThreatTarget(bot, "ionar");
    if (!boss) { return 1.0f; }

    // Check if the boss has dispersed into Sparks (not visible).
    if (!bot->CanSeeOrDetect(boss))
    {
        if (dynamic_cast<MovementAction*>(action)
            && !dynamic_cast<DispersePositionAction*>(action)
            && !dynamic_cast<StaticOverloadSpreadAction*>(action))
        {
            return 0.0f;
        }
    }

    if (boss->FindCurrentSpellBySpellId(SPELL_DISPERSE))
    {
        // Explicitly block the CastChargeAction during dispersal.
        if (dynamic_cast<CastChargeAction*>(action))
        {
            return 0.0f;
        }
    }
    return 1.0f;
}
float LokenMultiplier::GetValue(Action* action)
{
    Unit* boss = FindThreatTarget(bot, "loken");
    if (!boss) { return 1.0f; }

    if (dynamic_cast<FleeAction*>(action)) { return 0.0f; }

    // Prevent MovementActions during Lightning Nova unless it's AvoidLightningNovaAction.
    if (boss->FindCurrentSpellBySpellId(SPELL_LIGHTNING_NOVA))
    {
        if (dynamic_cast<MovementAction*>(action)
            && !dynamic_cast<AvoidLightningNovaAction*>(action))
        {
            return 0.0f;
        }

        // Specifically prevent Charge during Lightning Nova.
        if (dynamic_cast<CastChargeAction*>(action))
        {
            return 0.0f;
        }
    }

    return 1.0f;
}

float SiegebreakerTremorTotemMultiplier::GetValue(Action* action)
{
    if (bot->getClass() != CLASS_SHAMAN || !bot->HasSpell(SPELL_HOL_TREMOR_TOTEM))
        return 1.0f;

    bool const competing = dynamic_cast<CastStrengthOfEarthTotemAction*>(action) ||
                           dynamic_cast<CastStoneskinTotemAction*>(action) ||
                           dynamic_cast<CastEarthbindTotemAction*>(action) ||
                           dynamic_cast<CastCallOfTheElementsAction*>(action);
    return competing && FindAwakeSiegebreaker(bot) ? 0.0f : 1.0f;
}

float HoLMeleeApproachMultiplier::GetValue(Action* action)
{
    // Leave medium and critical heals ahead of a sidestep.
    if (action->getName() == "steam flank" && PlayerbotAI::IsHeal(bot))
        return (ACTION_MEDIUM_HEAL - 1) / (ACTION_MOVE + 8);

    if (action->getName() == "follow" && (PlayerbotAI::IsHeal(bot) || PlayerbotAI::IsRanged(bot)))
    {
        Unit* tank = AI_VALUE(Unit*, "main tank");
        constexpr float support = 25.0f;
        if (tank && tank != bot && tank->IsAlive() && tank->IsInMap(bot) && bot->GetExactDist(tank) <= support)
            for (Unit* unit : tank->getAttackers())
                if (unit->GetEntry() == NPC_HOL_STEAMRAGER && unit->IsAlive() && unit->GetVictim() == tank &&
                    bot->IsWithinLOSInMap(tank) &&
                    (PlayerbotAI::IsHeal(bot) || unit->isMoving() || bot->IsWithinLOSInMap(unit)))
                    return 0.0f;
    }

    if (action->getName() != "reach melee" || !PlayerbotAI::IsMelee(bot) || !PlayerbotAI::IsDps(bot))
        return 1.0f;

    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target || !target->IsAlive())
        return 1.0f;
    Unit* tank = AI_VALUE(Unit*, "main tank");
    if (!tank || tank == bot || !tank->IsAlive() || target->GetVictim() != tank)
        return 1.0f;

    if (target->GetEntry() == NPC_HOL_MOLTEN_SLAG)
    {
        // Feint needs a melee target. Only delay a chase from outside a cluster, never strand a rogue inside.
        constexpr float blast = 10.0f;
        constexpr float follow = 15.0f;
        constexpr float floor = 23.3f;
        if (bot->getClass() != CLASS_ROGUE || bot->HasAura(SPELL_HOL_FEINT) || !bot->getAttackers().empty() ||
            std::abs(bot->GetPositionZ() - floor) > 1.0f || std::abs(tank->GetPositionZ() - floor) > 1.0f ||
            bot->GetExactDist2d(tank) > follow || bot->IsWithinMeleeRange(target))
            return 1.0f;

        uint32 dying = 0;
        for (Unit* slag : tank->getAttackers())
        {
            if (slag->GetEntry() != NPC_HOL_MOLTEN_SLAG || !slag->IsAlive() || slag->GetVictim() != tank ||
                slag->GetHealthPct() > 50.0f)
                continue;
            if (bot->GetExactDist2d(slag) <= blast)
                return 1.0f;
            if (target->GetExactDist2d(slag) <= blast)
                ++dying;
        }
        if (dying < 2)
            return 1.0f;
        LOG_DEBUG("playerbots", "hol slag delaying melee approach dying={}", dying);
        return 0.0f;
    }

    if (target->GetEntry() != NPC_HOL_STEAMRAGER && target->GetEntry() != NPC_HOL_FIRESTORM)
        return 1.0f;

    // Do not undo a sidestep by chasing the previous pack into the patrol's approach.
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "possible targets no los"))
    {
        Unit* unit = botAI->GetUnit(guid);
        if (unit && !unit->GetVictim() && SteamThreat(unit, tank) && SteamExposed(unit, target, false, tank))
            return 0.0f;
    }
    // A Firestorm often arrives first. Running to it crosses the same lane as chasing a Steamrager.
    for (Unit* other : tank->getAttackers())
        if (other->GetEntry() == NPC_HOL_STEAMRAGER && other->IsAlive() && other->GetVictim() == tank &&
            other->isMoving() && !other->IsWithinMeleeRange(tank))
            return 0.0f;
    return 1.0f;
}

float HoLThreatMultiplier::GetValue(Action* action)
{
    // Scorch can start before its caster enters combat. Check the enemy instead.
    // Shoot reports no threat, but a wand hit can take a Berserker off a tank with no threat yet.
    if ((action->getThreatType() == Action::ActionThreatType::None || PlayerbotAI::IsHeal(bot)) &&
        !dynamic_cast<CastShootAction*>(action))
        return 1.0f;
    if (PlayerbotAI::IsTank(bot) || dynamic_cast<CastHealingSpellAction*>(action))
        return 1.0f;

    std::string const name = action->getName();
    if (name == "wind shear" || name == "kick" || name == "counterspell")
        return 1.0f;

    // Thunderstorm targets self and Frost Nova reports single threat, but both hit nearby enemies.
    // CastDebuffSpellOnAttackerAction reports the singular name even though the factory key is plural.
    bool const nearby = name == "thunderstorm" || name == "frost nova";
    bool const area = nearby || action->getThreatType() == Action::ActionThreatType::Aoe || name == "living bomb" ||
                      name == "living bomb on attacker" || name == "fire nova" || name == "fan of knives";
    if (!area && action->GetTargetName() != "current target")
        return 1.0f;

    // A statue can be ordered onto the tank and a Berserker can be running in on shield threat alone.
    auto const waiting = [&](Unit* unit)
    {
        if (!unit)
            return false;
        bool const berserker = unit->GetEntry() == NPC_HOL_HARDENED_STEEL_BERSERKER;
        if ((!berserker && unit->GetEntry() != NPC_HOL_TITANIUM_SIEGEBREAKER &&
             unit->GetEntry() != NPC_HOL_TITANIUM_THUNDERER) ||
            !unit->IsAlive() || !unit->IsInCombat() || unit->IsImmuneToPC() ||
            (nearby && bot->GetDistance(unit) > 10.0f))
            return false;

        Unit* tank = AI_VALUE(Unit*, "main tank");
        if (!tank || !tank->IsAlive() || unit->GetVictim() != tank)
            return false;

        // Reserve room for a critical Fireball or Pyroblast and Ignite before risking Windfury (HoL r8).
        constexpr float SINGLE_ROOM = 4000.0f;
        constexpr float BURST_ROOM = 10000.0f;
        return unit->GetThreatMgr().GetThreat(bot) + ((area || berserker) ? BURST_ROOM : SINGLE_ROOM) >
               unit->GetThreatMgr().GetThreat(tank);
    };

    if (waiting(AI_VALUE(Unit*, "current target")))
        return 0.0f;

    if (area)
        for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
            if (waiting(botAI->GetUnit(guid)))
                return 0.0f;

    return 1.0f;
}
