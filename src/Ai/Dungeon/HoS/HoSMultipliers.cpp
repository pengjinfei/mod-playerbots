/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoSMultipliers.h"

#include <set>
#include <string>

#include "Action.h"
#include "ChooseTargetActions.h"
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
    Unit* boss = AI_VALUE2(Unit*, "find target", "krystallus");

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

    // Check both of these... the spell is applied first, debuff later.
    // Neither is active for the full duration so we need to trigger off both
    if (bot->HasAura(SPELL_GROUND_SLAM) || bot->HasAura(DEBUFF_GROUND_SLAM))
    {
        if (dynamic_cast<MovementAction*>(action) && !dynamic_cast<ShatterSpreadAction*>(action))
        {
            return 0.0f;
        }
    }
    return 1.0f;
}

float TribunalMultiplier::GetValue(Action* action)
{
    // Righteous Defense is kept for the protector waves: as the fallback of a Hand of Reckoning that could not be cast
    // it went on a golem or a stormcaller, and the next wave of three protectors reached the priest (run 2473) or the
    // mage (run 2510) with both taunts on cooldown. "righteous defense on party" is a different action and stays.
    constexpr uint32 TRIBUNAL_BOSS_INDEX = 2;
    if (action->getName() != "righteous defense")
        return 1.0f;
    InstanceScript const* instance = bot->GetInstanceScript();
    return bot->GetMapId() == MAP_HALLS_OF_STONE && instance &&
                   instance->GetBossState(TRIBUNAL_BOSS_INDEX) == IN_PROGRESS
               ? 0.0f
               : 1.0f;
}

float SjonnirMultiplier::GetValue(Action* action)
{
    Unit* boss = FindThreatTarget(bot, "sjonnir the ironshaper");
    if (!boss) { return 1.0f; }

    if (boss->HasUnitState(UNIT_STATE_CASTING) && boss->FindCurrentSpellBySpellId(SPELL_LIGHTNING_RING))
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
