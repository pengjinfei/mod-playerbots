/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "FoSMultipliers.h"
#include "ChooseTargetActions.h"
#include "FoSActions.h"
#include "FoSTriggers.h"
#include "GenericSpellActions.h"
#include "MovementActions.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"

float BronjahmMultiplier::GetValue(Action* action)
{
    Unit* boss = FindThreatTarget(bot, "bronjahm");
    if (!boss)
        return 1.0f;

    // Kept on Bronjahm, not off to a fragment - but only once he is the target: with none (the group came to him off
    // the trash, no scripted pull) the tank never chose him and did 1.5k damage in a five-minute fight he won by
    // eating the fragments (Forge of Souls full run, runs 2213, 2214).
    if (dynamic_cast<TankAssistAction*>(action))
        return AI_VALUE(Unit*, "current target") == boss ? 0.0f : 1.0f;

    if (bot->HasAura(SPELL_CORRUPT_SOUL))
    {
        if (dynamic_cast<MovementAction*>(action) && !dynamic_cast<MoveFromBronjahmAction*>(action))
        {
            return 0.0f;
        }
    }
    return 1.0f;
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

    if (fragment && PlayerbotAI::IsDps(bot) && dynamic_cast<BronjahmGroupPositionAction*>(action))
        return 0.0f;

    return 1.0f;
}
