/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "VHTriggers.h"
#include "GameTime.h"
#include "Playerbots.h"
#include "Spell.h"
#include "SpellAuras.h"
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

static bool IsVioletHoldKeeper(Unit* unit)
{
    return unit && (unit->GetEntry() == NPC_PORTAL_GUARDIAN || unit->GetEntry() == NPC_PORTAL_KEEPER_1 ||
                    unit->GetEntry() == NPC_PORTAL_KEEPER_2);
}

bool IsTankedVioletHoldKeeper(Unit* target)
{
    if (!IsVioletHoldKeeper(target) || !target->IsAlive())
        return false;

    Unit* victim = target->GetVictim();
    return victim && victim->IsPlayer() && PlayerbotAI::IsTank(victim->ToPlayer());
}

Creature* VioletHoldPortalKeeper(Player* bot)
{
    Creature* best = nullptr;
    for (uint32 entry : {NPC_PORTAL_GUARDIAN, NPC_PORTAL_KEEPER_1, NPC_PORTAL_KEEPER_2})
        if (Creature* keeper = bot->FindNearestCreature(entry, 80.0f))
            if (IsTankedVioletHoldKeeper(keeper) && bot->IsValidAttackTarget(keeper) &&
                (!best || bot->GetDistance(keeper) < bot->GetDistance(best)))
                best = keeper;
    return best;
}

Creature* VioletHoldOpenPortal(Player* bot, float range)
{
    std::list<Creature*> portals;
    bot->GetCreatureListWithEntryInGrid(portals, NPC_TELEPORTATION_PORTAL, range);
    Creature* nearest = nullptr;
    for (Creature* portal : portals)
        if (portal->IsAlive() && portal->IsVisible() &&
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

bool VioletHoldAddsDue(Creature* portal)
{
    // The visible channel starts when the keeper appears, even if it engages much later.
    constexpr uint32 portalChannel = 58012;
    constexpr int64 interval = 20;
    constexpr int64 lead = 5;
    Spell const* channel = portal->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
    Unit* keeper = channel ? channel->m_targets.GetUnitTarget() : nullptr;
    Aura const* aura = keeper ? keeper->GetAura(portalChannel, portal->GetGUID()) : nullptr;
    if (!aura)
        return false;

    int64 const age = GameTime::GetGameTime().count() - aura->GetApplyTime();
    return age >= interval - lead && (age % interval >= interval - lead || age % interval <= 1);
}

bool VioletHoldAddsOnPlayer(Player* bot)
{
    for (Unit* attacker : bot->getAttackers())
    {
        // Azure invaders, spellbreakers, binders and mage slayers, including the later waves.
        switch (attacker->GetEntry())
        {
            case 30661:
            case 30961:
            case 30662:
            case 30962:
            case 30663:
            case 30918:
            case 30664:
            case 30963:
            // Elite squads take the same routes to the seal.
            case 30666:
            case 30667:
            case 30668:
            case 32191:
                return true;
        }
    }
    return false;
}

bool PortalSpawnTrigger::IsActive()
{
    if (!bot->IsInCombat() || PlayerbotAI::IsTank(bot))
        return false;
    if (PlayerbotAI::IsDps(bot) && VioletHoldAddsOnPlayer(bot))
    {
        Player* tank = VioletHoldTank(bot);
        return tank && !bot->IsWithinMeleeRange(tank);
    }

    Unit* target = AI_VALUE(Unit*, "current target");
    bool const ranged = PlayerbotAI::IsHeal(bot) || PlayerbotAI::IsRangedDps(bot);
    Creature* portal = VioletHoldOpenPortal(bot, VH_PORTAL_AWAIT);
    if (!portal)
        return false;

    float const dist = bot->GetExactDist(portal);
    if (VioletHoldAddsDue(portal))
        return dist < VH_ADD_CLEAR || (!ranged && IsVioletHoldKeeper(target));

    if (!bot->IsWithinDist(portal, VH_PORTAL_CLEAR, false))
        return false;

    if (ranged)
        return true;

    Unit* victim = target ? target->GetVictim() : nullptr;
    return !(victim && victim->IsPlayer() && PlayerbotAI::IsTank(victim->ToPlayer()));
}

bool PortalAwaitTrigger::IsActive()
{
    if (bot->IsInCombat() || PlayerbotAI::IsTank(bot))
        return false;
    Creature* portal = VioletHoldOpenPortal(bot, VH_PORTAL_AWAIT);
    Player* tank = VioletHoldTank(bot);
    // A healer below the ramp may never enter combat while waiting out of sight of a fighting tank.
    return portal && tank && !tank->IsInCombat() && tank->GetExactDist(portal) <= VH_TANK_APPROACH &&
           tank->GetDistance(bot) <= VH_GROUP_RANGE;
}

bool PortalKeeperTrigger::IsActive()
{
    return bot->IsInCombat() && botAI->IsDps(bot) && !IsTankedVioletHoldKeeper(AI_VALUE(Unit*, "current target")) &&
           VioletHoldPortalKeeper(bot);
}
