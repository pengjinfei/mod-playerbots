/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "InvalidTargetValue.h"
#include "AttackersValue.h"
#include "DungeonRunStrategy.h"
#include "Group.h"
#include "Playerbots.h"
#include "PvpValues.h"
#include "RtiTargetValue.h"
#include "Unit.h"

// The skull on a sheep is the order to break it: the kill order puts it there once nothing else is left, and target
// selection hands the skull out unchecked. Refused here, the sheep was picked up and dropped every tick at relevance 99
// until Polymorph ran out, with no heal and no step out of the fire: 126 ticks for a mage and a priest who died in a
// Shadow Void (Drak'Tharon, heroic-unified-2026-12-16 v2 realm 3; 36 of 152 runs had such a stretch).
static bool IsMarkedToKill(Player* bot, Unit* target)
{
    Group* group = bot->GetGroup();
    return group && group->GetTargetIcon(RtiTargetValue::skullIndex) == target->GetGUID();
}

bool InvalidTargetValue::Calculate()
{
    Unit* target = AI_VALUE(Unit*, qualifier);
    if (IsUnavailableCombatTarget(bot, target))
        return true;

    Unit* enemy = AI_VALUE(Unit*, "enemy player target");
    if (target && enemy && target == enemy && target->IsAlive())
        return false;

    if (target && qualifier == "current target")
    {
        // A target its spells may not open on, with no fight on, holds the bot in the combat engine for good: nothing
        // there drops it and following is out of combat. An elemental shaman kept a Risen Zombie that had left combat
        // at the Town Hall door, stood 44 yd off the group for four minutes and was killed alone by Salramm, who
        // spawned beside her (Culling, cos-1208c realm 4).
        if (!bot->IsInCombat() && !DungeonRunStrategy::CanAssistTarget(botAI, target))
            return true;
        return target->GetMapId() != bot->GetMapId() || target->HasUnitFlag(UNIT_FLAG_NOT_SELECTABLE) ||
               target->HasUnitFlag(UNIT_FLAG_NON_ATTACKABLE) || target->HasUnitFlag(UNIT_FLAG_NON_ATTACKABLE_2) ||
               !target->IsVisible() || !target->IsAlive() ||
               (target->IsPolymorphed() && !IsMarkedToKill(bot, target)) ||
               (target->IsCharmed() && target->IsPlayer() &&  // only a mind-controlled teammate is off limits
                target->ToPlayer()->GetTeamId(true) == bot->GetTeamId(true)) ||
               target->HasFearAura() || target->HasUnitState(UNIT_STATE_ISOLATED) || target->IsFriendlyTo(bot) ||
               !AttackersValue::IsValidTarget(target, bot);
    }

    return !target;
}
