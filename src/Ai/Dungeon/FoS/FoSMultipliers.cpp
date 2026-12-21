/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "FoSMultipliers.h"
#include "ChooseTargetActions.h"
#include "CreatureAI.h"
#include "FoSActions.h"
#include "FoSTriggers.h"
#include "GenericSpellActions.h"
#include "InstanceScript.h"
#include "MovementActions.h"
#include "Playerbots.h"
#include "PriestActions.h"
#include "ShamanActions.h"
#include "ThreatHelpers.h"

float BronjahmMultiplier::GetValue(Action* action)
{
    Unit* boss = FindThreatTarget(bot, "bronjahm");
    // The last trash fight can spend the healer's three-minute Fear Ward just before Soulstorm.
    if (!boss && dynamic_cast<CastFearWardOnMainTankAction*>(action) && PlayerbotAI::IsHeal(bot))
    {
        constexpr uint32 bronjahm = 0;  // DATA_BRONJAHM in forge_of_souls.h
        InstanceScript const* instance = bot->GetInstanceScript();
        if (instance && instance->GetBossState(bronjahm) != DONE)
            if (CreatureBoundary const* room = instance->GetBossBoundary(bronjahm))
                if (!room->empty() && CreatureAI::IsInBounds(*room, bot))
                    return 0.0f;
    }
    if (!boss)
        return 1.0f;

    // Kept on Bronjahm, not off to a fragment - but only once he is the target: with none (the group came to him off
    // the trash, no scripted pull) the tank never chose him and did 1.5k damage in a five-minute fight he won by
    // eating the fragments (Forge of Souls full run, runs 2213, 2214).
    // Keep Fear Ward (3 min) for the priest's own storm phase (see BronjahmFearWardTrigger), not on the tank.
    if (dynamic_cast<CastFearWardOnMainTankAction*>(action))
        return 0.0f;

    if (dynamic_cast<TankAssistAction*>(action))
        return AI_VALUE(Unit*, "current target") == boss ? 0.0f : 1.0f;

    // In his storm phase everyone stacks on him (see BronjahmGroupPositionAction). Flee pushed a healer back out of
    // melee each time the stack move brought him in: 2-4 yd to and fro for 8 s, no cast-time heal, dead from 50%
    // to Magic's Bane (2026-12-13 fos_k2 realm5).
    if (BronjahmStormPhase(boss) && dynamic_cast<FleeAction*>(action))
        return 0.0f;

    if (bot->HasAura(SPELL_CORRUPT_SOUL))
    {
        if (dynamic_cast<MovementAction*>(action) && !dynamic_cast<MoveFromBronjahmAction*>(action))
        {
            return 0.0f;
        }
    }
    return 1.0f;
}

float BronjahmTremorTotemMultiplier::GetValue(Action* action)
{
    // The other earth totems would replace Tremor Totem in the one earth slot (same list as Delrissa, MgT), and so
    // would Call of the Elements (the elemental shaman's totem bar puts Stoneskin there); Totemic Recall removes it.
    bool const isCompeting = dynamic_cast<CastStrengthOfEarthTotemAction*>(action) ||
        dynamic_cast<CastStoneskinTotemAction*>(action) || dynamic_cast<CastEarthbindTotemAction*>(action) ||
        dynamic_cast<CastCallOfTheElementsAction*>(action) || dynamic_cast<CastTotemicRecallAction*>(action);
    if (!isCompeting || bot->getClass() != CLASS_SHAMAN)
        return 1.0f;

    return BronjahmStormPhase(FindThreatTarget(bot, "bronjahm")) ? 0.0f : 1.0f;
}

float AttackFragmentMultiplier::GetValue(Action* action)
{
    Unit* fragment = nullptr;

    GuidVector targets = AI_VALUE(GuidVector, "possible targets no los");

    for (auto& target : targets)
    {
        Unit* unit = botAI->GetUnit(target);
        if (unit && unit->GetEntry() == NPC_CORRUPTED_SOUL_FRAGMENT)
        {
            fragment = unit;
            break;
        }
    }

    // Not in his storm phase: then the position action only brings people into the circle (see it).
    if (fragment && PlayerbotAI::IsDps(bot) && dynamic_cast<BronjahmGroupPositionAction*>(action) &&
        !BronjahmStormPhase(FindThreatTarget(bot, "bronjahm")))
        return 0.0f;

    return 1.0f;
}
