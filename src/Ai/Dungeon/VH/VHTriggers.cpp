/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "VHTriggers.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"

bool ErekemTargetTrigger::IsActive()
{
    return FindThreatTarget(bot, "erekem") && PlayerbotAI::IsDps(bot);
}

bool IchoronTargetTrigger::IsActive()
{
    return FindThreatTarget(bot, "ichoron") && !PlayerbotAI::IsHeal(bot);
}

bool VoidShiftTrigger::IsActive()
{
    if (!FindThreatTarget(bot, "zuramat the obliterator")) { return false; }

    return bot->HasAura(SPELL_VOID_SHIFTED) && !PlayerbotAI::IsHeal(bot);
}

bool ShroudOfDarknessTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "zuramat the obliterator");
    return boss && boss->HasAura(SPELL_SHROUD_OF_DARKNESS);
}

bool CyanigosaPositioningTrigger::IsActive()
{
    if (!FindThreatTarget(bot, "cyanigosa")) { return false; }

    // Include healers here for now, otherwise they stand in things
    return !PlayerbotAI::IsTank(bot) && !PlayerbotAI::IsRangedDps(bot);
}

Creature* VioletHoldPortalKeeper(Player* bot)
{
    Creature* best = nullptr;
    for (uint32 entry : {NPC_PORTAL_GUARDIAN, NPC_PORTAL_KEEPER_1, NPC_PORTAL_KEEPER_2})
        if (Creature* keeper = bot->FindNearestCreature(entry, 80.0f))
            if (bot->IsValidAttackTarget(keeper) && (!best || bot->GetDistance(keeper) < bot->GetDistance(best)))
                best = keeper;
    return best;
}

Creature* VioletHoldOpenPortal(Player* bot, float range, bool visibleOnly)
{
    std::list<Creature*> portals;
    bot->GetCreatureListWithEntryInGrid(portals, NPC_TELEPORTATION_PORTAL, range);
    Creature* nearest = nullptr;
    for (Creature* portal : portals)
        if (portal->IsAlive() && (!visibleOnly || portal->IsVisible()) &&
            (!nearest || bot->GetExactDist(portal) < bot->GetExactDist(nearest)))
            nearest = portal;
    return nearest;
}

Player* VioletHoldTank(Player* bot)
{
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        if (Player* member = ref->GetSource())
            if (member->IsAlive() && member->IsInMap(bot) && PlayerbotAI::IsTank(member))
                return member;
    return nullptr;
}

static bool IsVioletHoldKeeper(Unit* unit)
{
    return unit && (unit->GetEntry() == NPC_PORTAL_GUARDIAN || unit->GetEntry() == NPC_PORTAL_KEEPER_1 ||
                    unit->GetEntry() == NPC_PORTAL_KEEPER_2);
}

bool PortalSpawnTrigger::IsActive()
{
    if (!bot->IsInCombat())
        return false;
    Unit* target = AI_VALUE(Unit*, "current target");
    if (PlayerbotAI::IsTank(bot))
    {
        if (!IsVioletHoldKeeper(target) || target->GetVictim() != bot || target->GetGUID() == unfollowedKeeper)
            return false;
        // Wide enough to still find the keeper's portal from the point off it (one portal is open at a time).
        Creature* portal = VioletHoldOpenPortal(bot, VH_PORTAL_CLEAR + VH_PORTAL_STAND);
        if (!portal || target->GetExactDist(portal) >= VH_PORTAL_DRAG)
            return false;
        // Stepped off and it did not come: a caster stays on its portal and casts at the tank, the melee stood at it
        // on the portal alone and the next invaders killed the rogue (vh_stairs2 realms 3 and 4). Back to it, so that
        // what steps out finds the tank there too.
        if (bot->GetExactDist(portal) >= VH_PORTAL_CLEAR + 2.0f && !target->isMoving())
        {
            unfollowedKeeper = target->GetGUID();
            return false;
        }
        return bot->GetExactDist(portal) < VH_PORTAL_CLEAR;
    }
    if (PlayerbotAI::IsHeal(bot) || PlayerbotAI::IsRangedDps(bot))
        return VioletHoldOpenPortal(bot, VH_PORTAL_CLEAR);
    if (!VioletHoldOpenPortal(bot, VH_PORTAL_CLEAR, false))
        return false;
    Unit* victim = target ? target->GetVictim() : nullptr;
    return !(victim && victim->IsPlayer() && PlayerbotAI::IsTank(victim->ToPlayer()));
}

bool PortalAwaitTrigger::IsActive()
{
    if (bot->IsInCombat() || PlayerbotAI::IsTank(bot))
        return false;
    Creature* portal = VioletHoldOpenPortal(bot, VH_PORTAL_AWAIT);
    Player* tank = VioletHoldTank(bot);
    return portal && tank && tank->GetExactDist(portal) <= VH_PORTAL_DRAG;
}

bool PortalKeeperTrigger::IsActive()
{
    return bot->IsInCombat() && botAI->IsDps(bot) && VioletHoldPortalKeeper(bot);
}
