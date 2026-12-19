/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "AKMultipliers.h"
#include "AKActions.h"
#include "AKTriggers.h"
#include "Action.h"
#include "ChooseTargetActions.h"
#include "GenericSpellActions.h"
#include "MovementActions.h"
#include "ReachTargetActions.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"

float ElderNadoxMultiplier::GetValue(Action* action)
{
    if (!FindThreatTarget(bot, "elder nadox")) { return 1.0f; }

    Unit* guardian = FindThreatTarget(bot, "ahn'kahar guardian");
    if (guardian)
    {
        if (dynamic_cast<DpsAssistAction*>(action))
        {
            return 0.0f;
        }
    }
    return 1.0f;
}

// Her ten worshippers kneel in two groups of five, 55-70 yd off her, and stay there unless someone comes near. Chasing a
// fleeing Twilight Initiate the tank went to 15 yd of the south group, all five came with Jedoga and the group wiped
// (run 2044). As players do: melee let a target that runs to them go, the casters finish it from range.
float JedogaKneelingWorshippersMultiplier::GetValue(Action* action)
{
    if (!dynamic_cast<ReachTargetAction*>(action) || botAI->IsRanged(bot))
        return 1.0f;
    if (!FindThreatTarget(bot, "jedoga shadowseeker"))
        return 1.0f;
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target || target->GetEntry() == NPC_TWILIGHT_WORSHIPPER_OK)
        return 1.0f;
    std::list<Creature*> worshippers;
    target->GetCreatureListWithEntryInGrid(worshippers, NPC_TWILIGHT_WORSHIPPER_OK, JEDOGA_KNEELING_CLEARANCE);
    for (Creature* worshipper : worshippers)
        if (worshipper->IsAlive() && !worshipper->IsInCombat())
            return 0.0f;
    return 1.0f;
}

// The ledge over the Twilight floor below Taldaram's ramp, where the group waits while the tank pulls: the casters below
// see no one there and have to come up. The healer, assisting while there was nothing to heal, walked down to the
// west pack's casters for sight and the rogue after them, and the four elites behind came (run 2105, wipe). As players
// do: no one but the tank goes down; what is pulled comes up.
float TwilightLedgeMultiplier::GetValue(Action* action)
{
    ReachTargetAction* reach = dynamic_cast<ReachTargetAction*>(action);
    if (!reach || !reach->ChasesEnemy() || botAI->IsTank(bot))
        return 1.0f;
    float const x = bot->GetPositionX(), y = bot->GetPositionY(), z = bot->GetPositionZ();
    if (x < TWILIGHT_LEDGE_MIN_X || x > TWILIGHT_LEDGE_MAX_X || y < TWILIGHT_LEDGE_MIN_Y || y > TWILIGHT_LEDGE_MAX_Y ||
        z < TWILIGHT_LEDGE_MIN_Z)
        return 1.0f;
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target || target->GetPositionZ() > z - TWILIGHT_LEDGE_DROP)
        return 1.0f;
    return 0.0f;
}

// An Eye of Taldaram counterspells the one it is attacking as soon as that one casts (smart_scripts 30285 event 13:
// victim casting, Dark Counterspell 59111 - interrupt and 8 s school lockout). Healing threat turned an Eye on the
// priest, the next cast was cut, and the tank died under the four elites before the lockout ended (ak-run-2026-12-13
// b1 realms 1 and 7; 7 of 9 deaths at these packs came in the 35 of 141 fights with a counterspell). As players do:
// with an Eye on you, instants only (shield, renew, mending) until the tank has it back.
float EyeCounterspellMultiplier::GetValue(Action* action)
{
    CastSpellAction* cast = dynamic_cast<CastSpellAction*>(action);
    if (!cast)
        return 1.0f;
    bool watched = false;
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
    {
        Unit* unit = botAI->GetUnit(guid);
        if (unit && unit->GetEntry() == NPC_EYE_OF_TALDARAM && unit->IsAlive() && unit->GetVictim() == bot)
        {
            watched = true;
            break;
        }
    }
    if (!watched)
        return 1.0f;
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(AI_VALUE2(uint32, "spell id", cast->getSpell()));
    if (!spellInfo || (spellInfo->CalcCastTime(bot) == 0 && !spellInfo->IsChanneled()))
        return 1.0f;
    return 0.0f;
}

float JedogaShadowseekerMultiplier::GetValue(Action* action)
{
    if (!FindThreatTarget(bot, "jedoga shadowseeker")) { return 1.0f; }

    Unit* volunteer = nullptr;
    GuidVector targets = AI_VALUE(GuidVector, "possible targets no los");

    for (auto i = targets.begin(); i != targets.end(); ++i)
    {
        Unit* unit = botAI->GetUnit(*i);
        if (unit && unit->GetEntry() == NPC_TWILIGHT_VOLUNTEER)
        {
            volunteer = unit;
            break;
        }
    }

    if (volunteer)
    {
        if (dynamic_cast<DpsAssistAction*>(action))
        {
            return 0.0f;
        }
    }
    return 1.0f;
}

float ForgottenOneMultiplier::GetValue(Action* action)
{
    if (!FindThreatTarget(bot, "forgotten one")) { return 1.0f; }

    // Not the step out of a crash about to land: on its way back to its place, or to the tank, a bot was denied it
    // 538 times in 24 runs and 17 crashes of 36 still hit someone (heroic-unified c2, hc2, hd2).
    if (bot->isMoving() && dynamic_cast<MovementAction*>(action) && !dynamic_cast<AkDodgeAreaCastAction*>(action))
        return 0.0f;
    return 1.0f;
}
