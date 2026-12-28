/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoSMultipliers.h"

#include <set>
#include <string>

#include "Action.h"
#include "AttackAction.h"
#include "ChooseTargetActions.h"
#include "DungeonStrategyUtils.h"
#include "FollowActions.h"
#include "GenericSpellActions.h"
#include "HoSActions.h"
#include "HoSTriggers.h"
#include "InstanceScript.h"
#include "Log.h"
#include "MovementActions.h"
#include "ThreatManager.h"
#include "Timer.h"
#include "ThreatHelpers.h"

float KrystallusMultiplier::GetValue(Action* action)
{
    Unit* boss = FindThreatTarget(bot, "krystallus");

    // No elemental beside the group: a Greater Fire Elemental is stoned by Ground Slam like a player and its Shatter
    // hit every member for 8-12k on top of theirs - three died to one Shatter that they would have lived through
    // without it (Halls of Stone full run 2347). Mirror images alike: each Shattered for 25k on every member (2351,
    // 2352). No summoned helpers at all.
    static std::set<std::string> const summons = {"fire elemental totem", "earth elemental totem", "mirror image",
                                                  "shadowfiend", "feral spirit", "army of the dead", "summon gargoyle"};
    if (summons.count(action->getName()))
    {
        Unit* target = AI_VALUE(Unit*, "current target");
        // Self-targeted summons can run before the caster has earned any threat on the selected boss.
        // Nor on the pack before him: a fire elemental put down there still lived 27-43 s later when he was pulled and
        // its Shatter killed two (runs 2480, 2517). He is not found by "find target" from that pack.
        constexpr float KRYSTALLUS_SUMMON_RANGE = 100.0f;
        Creature const* nearby = bot->FindNearestCreature(NPC_KRYSTALLUS, KRYSTALLUS_SUMMON_RANGE);
        bool const blocked = boss || nearby || (target && target->IsAlive() && target->GetEntry() == NPC_KRYSTALLUS);
        LOG_INFO("playerbots",
                 "krystallus-summon-gate app_ms={} bot={} action={} boss_found={} nearby={} target_entry={} "
                 "own_threatened={} combat={} engine={} multiplier={}",
                 getMSTime(), bot->GetName(), action->getName(), boss != nullptr, nearby != nullptr,
                 target ? target->GetEntry() : 0, bot->GetThreatMgr().GetThreatenedByMeList().size(), bot->IsInCombat(),
                 uint32(botAI->GetState()), blocked ? 0.0f : 1.0f);
        if (blocked)
            return 0.0f;
    }
    if (!boss)
        return 1.0f;

    if (dynamic_cast<MovementAction*>(action) && !dynamic_cast<ShatterSpreadAction*>(action) &&
        IsShatterPending(bot, boss))
        return 0.0f;

    return 1.0f;
}

float TribunalMultiplier::GetValue(Action* action)
{
    // Righteous Defense is kept for the protector waves: as the fallback of a Hand of Reckoning that could not be cast
    // it went on a golem or a stormcaller, and the next wave of three protectors reached the priest (run 2473) or the
    // mage (run 2510) with both taunts on cooldown. "righteous defense on party" is a different action and stays.
    constexpr uint32 TRIBUNAL_BOSS_INDEX = 2;
    // A healer does not walk up to wand: the priest went 30 yd from the room to where the waves come down for a
    // Shoot and three of them killed it in half a second (h12 realm 1); 18-37 such walks a batch (h8-h12).
    bool const healerWalksToWand = action->getName() == "reach spell" && PlayerbotAI::IsHeal(bot);
    Unit* target = AI_VALUE(Unit*, "current target");
    bool const tank = PlayerbotAI::IsTank(bot);
    bool const upTheStairs =
        (action->getName() == "reach melee" || action->getName() == "reach spell") &&
        (HoSTribunal::StormcallerUpStairs(target, tank ? HoSTribunal::StairsFootForTank(botAI)
                                                       : HoSTribunal::StairsFootForDps(botAI, target)) ||
         (!tank && action->getName() == "reach spell" &&
          HoSTribunal::StormcallerUpStairs(target, HoSTribunal::STAIRS_FOOT) &&
          bot->GetExactDist(target) <= HoSTribunal::RANGED_REACHES));
    // Not across a front, nor to one still running in: "tribunal melee out of cleave" walks to its back.
    if (action->getName() == "reach melee" && !tank && PlayerbotAI::IsMelee(bot))
        if (target)
        {
            std::vector<Cleave> const cleaves = HoSTribunal::TribunalCleaves(bot);
            if (InCleaveJump(cleaves, *target) ||
                std::any_of(cleaves.begin(), cleaves.end(),
                            [&](Cleave const& cleave) { return cleave.attacker == target; }))
                return 0.0f;
        }
    if (!tank && !PlayerbotAI::IsHeal(bot) && IsAreaDamageAction(action->getName()) && HoSTribunal::LooseWave(botAI))
        return 0.0f;
    // Nor after the tank, up there on the last of a wave: a caster has its own spot in the room. All three went up
    // between two waves, and the next came down on the priest (lfull1131 realm 3, a wipe). Only in combat: the event
    // starts with Brann, at the top of the stairs, and it is by "follow" that they come down before the first wave.
    bool const casterFollows = !tank && !PlayerbotAI::IsMelee(bot) && dynamic_cast<FollowAction*>(action) &&
                               HoSTribunal::InTribunalFight(bot);
    if (action->getName() != "righteous defense" && !healerWalksToWand && !upTheStairs && !casterFollows)
        return 1.0f;
    InstanceScript const* instance = bot->GetInstanceScript();
    return bot->GetMapId() == MAP_HALLS_OF_STONE && instance &&
                   instance->GetBossState(TRIBUNAL_BOSS_INDEX) == IN_PROGRESS
               ? 0.0f
               : 1.0f;
}

float MaidenMultiplier::GetValue(Action* action)
{
    // She has no frontal attack: any side of her does for a melee. "set behind" walked the rogue into the storm under
    // her; "reach melee" pulls it back in while every spot in reach is in a storm.
    std::string const& name = action->getName();
    if (name != "set behind" && name != "reach melee")
        return 1.0f;
    Unit* maiden = HoSMaiden::MeleeMaiden(botAI, bot);
    if (!maiden)
        return 1.0f;
    if (name == "set behind")
        return 0.0f;
    float x, y, z;
    return HoSMaiden::MeleeSpotOutOfStorm(bot, maiden, HoSMaiden::Storms(bot), x, y, z) ? 1.0f : 0.0f;
}

float TheurgistMultiplier::GetValue(Action* action)
{
    // No walking back into the line it just left (2 s at most).
    std::string const& name = action->getName();
    if (name != "reach melee" && name != "reach spell" && name != "set behind")
        return 1.0f;
    return bot->GetMapId() == MAP_HALLS_OF_STONE && !PlayerbotAI::IsTank(bot) && HoSTheurgist::Casting(bot) ? 0.0f
                                                                                                             : 1.0f;
}

float SjonnirMultiplier::GetValue(Action* action)
{
    Unit* boss = FindThreatTarget(bot, "sjonnir the ironshaper");
    if (!boss) { return 1.0f; }

    if (SjonnirShieldedMelee(botAI) && (dynamic_cast<AttackAction*>(action) ||
                                        dynamic_cast<DpsAssistAction*>(action) ||
                                        action->getThreatType() != Action::ActionThreatType::None))
        return 0.0f;

    if (IsSjonnirCastingRing(boss))
    {
        // Problematic since there's a lot of movement on this boss, will prevent players from positioning
        // well to deal with adds etc. during the channel period. Takes a bit of work to improve this though
        if (dynamic_cast<MovementAction*>(action) && !dynamic_cast<AvoidLightningRingAction*>(action))
        {
            return 0.0f;
        }
    }
    return 1.0f;
}
