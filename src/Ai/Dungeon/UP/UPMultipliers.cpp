/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "UPMultipliers.h"

#include <string>
#include "ChooseTargetActions.h"
#include "GenericSpellActions.h"
#include "MovementActions.h"
#include "Playerbots.h"
#include "ReachTargetActions.h"
#include "ThreatHelpers.h"
#include "UPActions.h"
#include "UPTriggers.h"

float SkadiMultiplier::GetValue(Action* action)
{
    // A bot carrying a harpoon stays at the launcher until it fires; only the freezing cloud may move it. While it
    // waits for the tank to reach the launchers it moves with the group as usual.
    if (bot->HasItemCount(ITEM_HARPOON, 1) && dynamic_cast<MovementAction*>(action) &&
        !dynamic_cast<SkadiHarpoonLaunchAction*>(action) && !dynamic_cast<AvoidFreezingCloudAction*>(action) &&
        !dynamic_cast<SkadiBreathSideAction*>(action) &&
        bot->FindNearestCreature(NPC_GRAUF, 250.0f, true) && !SkadiCarrierWaitsForTank(bot))
        return 0.0f;

    // While holding back (SkadiHoldsBack) only the cloud, breath and harpoon moves still go.
    if (dynamic_cast<MovementAction*>(action) && !dynamic_cast<SkadiHoldBackAction*>(action) &&
        !dynamic_cast<AvoidFreezingCloudAction*>(action) && !dynamic_cast<SkadiBreathSideAction*>(action) &&
        !dynamic_cast<SkadiHarpoonPickupAction*>(action) && !dynamic_cast<SkadiHarpoonLaunchAction*>(action) &&
        SkadiHoldsBack(bot, botAI))
        return 0.0f;

    Unit* boss = FindThreatTarget(bot, "skadi the ruthless");
    if (!boss) { return 1.0f; }

    Unit* bossMount = FindThreatTarget(bot, "grauf");

    if (!bossMount)
    // Actual bossfight (dismounted)
    {
        if (boss->HasAura(SPELL_SKADI_WHIRLWIND))
        {
            if (dynamic_cast<MovementAction*>(action) && !dynamic_cast<AvoidSkadiWhirlwindAction*>(action))
            {
                return 0.0f;
            }
        }
    }
    else
    {
        // Bots tend to get stuck trying to attack the boss in the sky, not the adds on the ground
        if (dynamic_cast<AttackAction*>(action)
            && (action->GetTarget() == boss || action->GetTarget() == bossMount))
        {
            return 0.0f;
        }

        // TODO: BELOW IS EXPERIMENTAL
        // Meant to stop the jittery movement when dodging the breath.
        // Currently causes issues with making the bots unresponsive and often getting the healer killed.
        // Semi-glitchy movement is better than semi-afk bots, so this is commented out until it gets improved

        // bool cloudActive = false;
        // // Need to check two conditions here - the persistent ground effect doesn't
        // // seem to be detectable until 3-5 secs in, despite it dealing damage.
        // // The initial breath triggers straight away but once it's over, the bots will run back on
        // // to the frezzing cloud and take damage.
        // // Therefore check both conditions and trigger on either.

        // // Check this one early, if true then we don't need to iterate over any objects
        // if (bossMount->HasAura(SPELL_FREEZING_CLOUD_BREATH_RIGHT))
        // {
        //     cloudActive = true;
        // }

        // // Otherwise, check for persistent ground objects emitting the freezing cloud
        // GuidVector objects = AI_VALUE(GuidVector, "nearest hostile npcs");
        // for (auto i = objects.begin(); i != objects.end(); ++i)
        // {
        //     Unit* unit = botAI->GetUnit(*i);
        //     if (unit && unit->GetEntry() == NPC_BREATH_TRIGGER)
        //     {
        //         Unit::AuraApplicationMap const& Auras = unit->GetAppliedAuras();
        //         for (Unit::AuraApplicationMap::const_iterator itr = Auras.begin(); itr != Auras.end(); ++itr)
        //         {
        //             Aura* aura = itr->second->GetBase();
        //             if (aura && aura->GetId() == SPELL_FREEZING_CLOUD)
        //             {
        //                 cloudActive = true;
        //                 break;
        //             }
        //         }
        //     }
        // }

        // if (cloudActive)
        // {
        //     if (dynamic_cast<MovementAction*>(action) && !dynamic_cast<AvoidFreezingCloudAction*>(action))
        //     {
        //         return 0.0f;
        //     }
        // }
    }

    return 1.0f;
}

float SvalaMultiplier::GetValue(Action* action)
{
    // No new attack or spell on a channeler without heal cover, or at the Shadows in the Dark stack cap (see
    // SvalaChannelerBlocked).
    if (dynamic_cast<SvalaChannelerStopAction*>(action) ||
        !bot->FindNearestCreature(NPC_RITUAL_CHANNELER, 100.0f, true))
        return 1.0f;
    Unit* target = action->GetTarget();
    if (SvalaIsChanneler(bot, target) && SvalaChannelerBlocked(bot))
        return 0.0f;
    return 1.0f;
}

float YmironMultiplier::GetValue(Action* action)
{
    Unit* boss = FindThreatTarget(bot, "king ymiron");
    if (!boss) { return 1.0f; }

    // He walks to a spirit boat on his own (rooted there for the channel) and runs back to his victim afterwards: the
    // tank and the melee wait where they fought, as players do. Chasing, the tank met him halfway to the boat, the
    // fight drifted across the hall and the casters ended up beside a boat stop (107 of 119 walks, fix16).
    Unit* victim = boss->GetVictim();
    if (!botAI->IsRanged(bot) &&
        (boss->HasUnitFlag(UNIT_FLAG_DISABLE_MOVE) || (victim && !boss->IsWithinMeleeRange(victim))) &&
        (dynamic_cast<ReachTargetAction*>(action) || dynamic_cast<CombatFormationMoveAction*>(action)))
    {
        return 0.0f;
    }

    if (boss->FindCurrentSpellBySpellId(SPELL_BANE) || boss->HasAura(SPELL_BANE))
    {
        if (dynamic_cast<AttackAction*>(action))
        {
            return 0.0f;
        }
        // Out of Bane's reach the rest stay put until it ends: following or chasing would walk them back in.
        if (!botAI->IsTank(bot) && dynamic_cast<MovementAction*>(action) &&
            !dynamic_cast<YmironBaneStepOutAction*>(action))
        {
            return 0.0f;
        }
        // Nor what hits him without being aimed at him: in the 1.5 s before each Bane reflect the tank's Consecration
        // (22 of 51), Holy Shield and Seal of Vengeance, the shaman's Flame Shock, the mage's Living Bomb and
        // Flamestrike, the priest's wand and the rogue's poison - three full-group wipes at Ymiron (my-mac runs 100220,
        // 100224; 100223 lost three).
        static char const* const BANE_REFLECTED[] = { "consecration", "holy shield", "shoot", "flame shock",
            "living bomb", "flamestrike", "blizzard", "fan of knives", "arcane explosion", "holy nova", "fire nova",
            "searing totem", "magma totem", "seal of vengeance", "seal of corruption", "hammer of wrath" };
        std::string const name = action->getName();
        for (char const* reflected : BANE_REFLECTED)
            if (name == reflected)
                return 0.0f;
        // Bane reflects every hit on Ymiron, not just melee: spells cast on him (tank judgements, priest smites,
        // rogue/mage abilities) made Bane (59302) over half of all damage taken on heroic.
        // Whatever the spell is aimed at Ymiron through: the tank's Hammer of the Righteous and Judgement still went
        // to him under Bane with its current target cleared (20 of 39 reflects, my-mac run 100229).
        if (CastSpellAction* spell = dynamic_cast<CastSpellAction*>(action))
        {
            if (spell->GetTarget() == boss ||
                (spell->GetTargetName() == "current target" && AI_VALUE(Unit*, "current target") == boss))
            {
                return 0.0f;
            }
        }
    }
    return 1.0f;
}

float BerserkerTremorMultiplier::GetValue(Action* action)
{
    if (!BerserkerFearNear(botAI, bot))
        return 1.0f;
    // Call of the Elements sets the whole bar, its earth totem too.
    std::string const name = action->getName();
    return name == "strength of earth totem" || name == "stoneskin totem" || name == "call of the elements" ? 0.0f
                                                                                                          : 1.0f;
}
