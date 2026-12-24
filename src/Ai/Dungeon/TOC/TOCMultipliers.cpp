/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "TOCMultipliers.h"
#include "Action.h"
#include "GenericSpellActions.h"
#include "MovementActions.h"
#include "Playerbots.h"
#include "ShamanActions.h"
#include "TOCActions.h"
#include "TOCTriggers.h"
#include "Timer.h"
#include "WipeAction.h"
#include "ThreatHelpers.h"

namespace
{
constexpr uint32 SPARE_MOUNT_CHECK_MS = 500;
}

float ToCJoustMultiplier::GetValue(Action* action)
{
    if (botAI->GetState() != BOT_STATE_COMBAT)
        return 1.0f;

    Unit* vehicleBase = bot->GetVehicleBase();
    if (!vehicleBase)
    {
        if (dynamic_cast<ToCMountAction*>(action) || dynamic_cast<ToCLanceAction*>(action) ||
            dynamic_cast<ToCUELanceAction*>(action) || dynamic_cast<WipeAction*>(action))
            return 1.0f;

        return SpareMountNearby() ? 0.0f : 1.0f;
    }

    uint32 entry = vehicleBase->GetEntry();
    if (entry != NPC_ARGENT_BATTLEWORG && entry != NPC_ARGENT_WARHORSE)
        return 1.0f;

    if (dynamic_cast<MovementAction*>(action) && !dynamic_cast<ToCMountedAction*>(action))
        return 0.0f;

    return 1.0f;
}

bool ToCJoustMultiplier::SpareMountNearby()
{
    uint32 now = getMSTime();
    if (now >= mountCheckAt)
    {
        spareMount = ToCMountAction::FindMount(botAI) != nullptr;
        mountCheckAt = now + SPARE_MOUNT_CHECK_MS;
    }

    return spareMount;
}

// At 25% Paletress casts Holy Nova, summons the Memory and stuns the whole group for 5 s while her Smites go on
// (boss_argent_challenge.cpp, ScheduleHealthCheckEvent(25)): nobody takes her there while a member is hurt. The rogue
// went in at 52%, and the nova and the next Smite killed it under the stun (heroic-unified-2026-12-16 hs1 realm 5).
static bool HurtBeforeConfess(Player* bot, Unit* boss)
{
    // The group took her from 44% to 25% in 3 s (lt1 realm 2): a band it crosses in a second holds nobody.
    if (!boss->HealthBelowPct(40) || !boss->HealthAbovePct(25))
        return false;

    Group* group = bot->GetGroup();
    if (!group)
        return bot->HealthBelowPct(70);

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        if (Player* member = ref->GetSource())
            if (member->IsAlive() && member->GetMapId() == bot->GetMapId() && member->HealthBelowPct(70))
                return true;

    return false;
}

float PaletressShieldMultiplier::GetValue(Action* action)
{
    Unit* boss = FindThreatTarget(bot, "argent confessor paletress");
    if (!boss)
    {
        _memoryCalled = false;
        return 1.0f;
    }

    if (!boss->HasAura(SPELL_PALETRESS_REFLECTIVE_SHIELD))
    {
        // She heals herself back over 25% behind the shield; the stun does not come twice.
        if (_memoryCalled || !HurtBeforeConfess(bot, boss))
            return 1.0f;
    }
    else
    {
        _memoryCalled = true;
        bool memoryAlive = false;
        GuidVector targets = AI_VALUE(GuidVector, "possible targets");
        for (ObjectGuid const& guid : targets)
        {
            Unit* unit = botAI->GetUnit(guid);
            if (unit && unit != boss && unit->IsAlive() && unit->IsInCombat())
            {
                memoryAlive = true;
                break;
            }
        }
        if (!memoryAlive)
            return 1.0f;

        if (dynamic_cast<ToCPaletressShieldAction*>(action))
            return 1.0f;

        // The shaman's other earth totems and Call of the Elements would put Strength of Earth back over the Tremor
        // Totem.
        if (dynamic_cast<CastStrengthOfEarthTotemAction*>(action) || dynamic_cast<CastStoneskinTotemAction*>(action) ||
            dynamic_cast<CastEarthbindTotemAction*>(action) || dynamic_cast<CastCallOfTheElementsAction*>(action))
            return bot->HasSpell(SPELL_TOC_TREMOR_TOTEM) ? 0.0f : 1.0f;
    }

    Unit* current = AI_VALUE(Unit*, "current target");
    if (dynamic_cast<AttackAction*>(action) && (action->GetTarget() == boss || current == boss))
        return 0.0f;

    if (CastSpellAction* spell = dynamic_cast<CastSpellAction*>(action))
        if (spell->GetTargetName() == "current target" && (current == boss || spell->GetTarget() == boss))
            return 0.0f;

    return 1.0f;
}

float ToCHeroismMultiplier::GetValue(Action* action)
{
    std::string const name = action->getName();
    if (name != "heroism" && name != "bloodlust")
        return 1.0f;

    // It went on the argent trash at ~330 s (10 min cooldown), so it was never up for the ~55 s Memory phase, where
    // random Holy Smites and the Memory's spells kill non-tanks (toc-1208b..i: 6 of 28 Paletress fights had deaths).
    Unit* target = AI_VALUE(Unit*, "current target");
    // The Black Knight's third phase, a ghost whose Death's Bite stacks on everyone, is the one that kills: 6 of the 12
    // Trial runs with a death in 106. Cast at the pull it covered only the first 8 s of that phase's 22.
    if (target && target->GetEntry() == NPC_BLACK_KNIGHT)
        return target->GetDisplayId() == DISPLAY_BLACK_KNIGHT_GHOST ? 1.0f : 0.0f;

    return IsPaletressMemoryPhase(botAI, bot) ? 1.0f : 0.0f;
}
