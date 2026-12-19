/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "VHMultipliers.h"
#include "ChooseTargetActions.h"
#include "FollowActions.h"
#include "FoodActions.h"
#include "Playerbots.h"
#include "ReachTargetActions.h"
#include "ThreatHelpers.h"
#include "VHActions.h"
#include "VHTriggers.h"

float PortalKeeperMultiplier::GetValue(Action* action)
{
    // The tank does not sit down with a portal open: its keeper sends a squad every 20 s and elites step out 10 s
    // after it opens, and a drinker sleeps through both. At 58% mana it drank in the middle of the room with a keeper
    // up, the squad came to the group and two of its four went for the mage, dead in 2 s (heroic-unified hg0 realm 2).
    if ((dynamic_cast<DrinkAction*>(action) || dynamic_cast<EatAction*>(action)) && PlayerbotAI::IsTank(bot) &&
        VioletHoldOpenPortal(bot, VH_PORTAL_AWAIT + VH_GROUP_RANGE))
        return 0.0f;

    // A top-up can wait for the wave. Still cast in place and move immediately for a wounded party member.
    if (dynamic_cast<ReachPartyMemberToHealAction*>(action))
    {
        Unit* target = AI_VALUE(Unit*, "party member to heal no los");
        if (target && target->GetHealthPct() > sPlayerbotAIConfig.MediumHealth)
            if (Creature* portal = VioletHoldOpenPortal(bot, VH_PORTAL_AWAIT))
                if (VioletHoldAddsDue(portal))
                    return 0.0f;
        return 1.0f;
    }

    // "await off portal" (2) is the lowest thing a bot can do, and the walk in to a target (20, 21) went over it for
    // anyone the tank's fight had put on the combat engine without a hit of its own yet. The rogue walked 30 yd up
    // to the keeper in the 3 s before its squad stepped out and was the one they went for (wb1 realm 6, down to 6%);
    // the priest, going in to wand it, stood on the portal as they did (c1 realm 8, dead of three hits at once).
    // The portal from as far as the rule reaches (the tank 30 yd from it, the bot 35 yd from the tank): looked for
    // within 30 yd of the bot, the priest and the mage set out from 36 and 44 yd (hd1 realms 7 and 4).
    // In combat too, to a target at the portal the tank fights on: "move from portal" takes one off it 5 s before a
    // squad and nothing kept it off, the rogue 25 yd out walked back to the keeper and reached it as the four stepped
    // out (c1 realm 6, down to 29%; 5 of the 21 squads that went for someone at the portal in c0-hd1).
    // And by "follow", to the tank on that keeper: down the ramp the mage lost sight of the keeper, dropped it, and
    // followed the tank back up 2 s before the squad (wi0 realm 4, down to 11%; the shaman in realm 3, 40%).
    bool const follows = bot->IsInCombat() && dynamic_cast<FollowAction*>(action);
    if (follows || dynamic_cast<ReachMeleeAction*>(action) || dynamic_cast<ReachSpellAction*>(action))
    {
        if (PlayerbotAI::IsTank(bot))
            return 1.0f;
        Creature* portal = VioletHoldOpenPortal(bot, VH_PORTAL_AWAIT + VH_GROUP_RANGE);
        Player* tank = VioletHoldTank(bot);
        Unit* to = follows ? tank : AI_VALUE(Unit*, "current target");
        bool const walksIn = !bot->IsInCombat() || (portal && tank && tank->IsInCombat() && to &&
                                                    to->GetExactDist(portal) < VH_ADD_CLEAR);
        return walksIn && VioletHoldAwaitsOffPortal(bot, portal, tank) ? 0.0f : 1.0f;
    }

    // Finish the keeper without switching to an add or pulling its reinforcements with area damage.
    if (!dynamic_cast<DpsAssistAction*>(action) && action->getThreatType() != Action::ActionThreatType::Aoe)
        return 1.0f;

    return PlayerbotAI::IsDps(bot) && IsTankedVioletHoldKeeper(AI_VALUE(Unit*, "current target")) ? 0.0f : 1.0f;
}

float ErekemMultiplier::GetValue(Action* action)
{
    if (!FindThreatTarget(bot, "erekem") || !PlayerbotAI::IsDps(bot)) { return 1.0f; }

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

float IchoronMultiplier::GetValue(Action* action)
{
    if (!FindThreatTarget(bot, "ichoron")) { return 1.0f; }

    if (dynamic_cast<DpsAssistAction*>(action)
        || dynamic_cast<TankAssistAction*>(action)
        || dynamic_cast<DropTargetAction*>(action))
    {
        return 0.0f;
    }
    return 1.0f;
}

float ZuramatMultiplier::GetValue(Action* action)
{
    Unit* boss = FindThreatTarget(bot, "zuramat the obliterator");
    if (!boss) { return 1.0f; }

    if (bot->HasAura(SPELL_VOID_SHIFTED))
    {
        if (dynamic_cast<DpsAssistAction*>(action) || dynamic_cast<TankAssistAction*>(action))
        {
            return 0.0f;
        }
    }

    if (boss->HasAura(SPELL_SHROUD_OF_DARKNESS) && dynamic_cast<AttackAction*>(action))
    {
        return 0.0f;
    }
    return 1.0f;
}
