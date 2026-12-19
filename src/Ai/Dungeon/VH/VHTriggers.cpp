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

bool VioletHoldAddsDue(Creature* portal, int64 lead)
{
    // The visible channel starts when the keeper appears, even if it engages much later.
    constexpr uint32 portalChannel = 58012;
    constexpr int64 interval = 20;
    Spell const* channel = portal->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
    Unit* keeper = channel ? channel->m_targets.GetUnitTarget() : nullptr;
    Aura const* aura = keeper ? keeper->GetAura(portalChannel, portal->GetGUID()) : nullptr;
    if (!aura)
        return false;

    int64 const age = GameTime::GetGameTime().count() - aura->GetApplyTime();
    return age >= interval - lead && (age % interval >= interval - lead || age % interval <= 1);
}

static bool IsVioletHoldInvader(Unit* unit)
{
    // Azure invaders, spellbreakers, binders and mage slayers, including the later waves.
    switch (unit->GetEntry())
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
    return false;
}

bool VioletHoldAddsOnPlayer(Player* bot)
{
    for (Unit* attacker : bot->getAttackers())
        if (IsVioletHoldInvader(attacker))
            return true;
    return false;
}

Unit* VioletHoldLooseInvader(Player* bot, GuidVector const& targets, float range)
{
    Unit* best = nullptr;
    bool bestOnMember = false;
    for (ObjectGuid const& guid : targets)
    {
        Unit* unit = ObjectAccessor::GetUnit(*bot, guid);
        if (!unit || !unit->IsAlive() || !IsVioletHoldInvader(unit) || bot->GetExactDist(unit) > range)
            continue;
        Unit* victim = unit->GetVictim();
        bool const onMember = victim && victim->IsPlayer() && !PlayerbotAI::IsTank(victim->ToPlayer());
        if (victim && !onMember)
            continue;
        if (!best || (onMember && !bestOnMember) ||
            (onMember == bestOnMember && bot->GetExactDist(unit) < bot->GetExactDist(best)))
        {
            best = unit;
            bestOnMember = onMember;
        }
    }
    return best;
}

bool SquadOpenerTrigger::IsActive()
{
    return PlayerbotAI::IsTank(bot) &&
           VioletHoldLooseInvader(bot, AI_VALUE(GuidVector, "possible targets no los"), VH_SQUAD_SIGHT);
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

bool VioletHoldAwaitsOffPortal(Player* bot, Creature* portal, Player* tank)
{
    // The tank anywhere near the portal, not only on it: waiting 20 yd down the ramp to pull a keeper, it had the
    // group round it at 19-22 yd as the keeper's invaders stepped out, and three of them hit the mage at once (wy1
    // realm 2, dead). Off the portal the others are behind the tank.
    if (!portal || !tank || tank->GetExactDist(portal) > VH_PORTAL_AWAIT || tank->GetDistance(bot) > VH_GROUP_RANGE)
        return false;
    if (!tank->IsInCombat())
        return true;
    // A healer below the ramp may never enter combat while waiting out of sight of a fighting tank: with the tank
    // on the keeper, only while its next invaders are about to step out, and from far enough off. Walking up then, a
    // mage reached the tank 2.4 s before them and was the one they went for (hu2 realm 1, dead). 10 s: the walk in
    // from 23 yd, a tick or two to join the fight, and the walk out again. A healer goes in for a wounded tank.
    return VioletHoldAddsDue(portal, 10) && bot->GetExactDist(portal) >= VH_ADD_CLEAR &&
           !(PlayerbotAI::IsHeal(bot) && tank->GetHealthPct() <= sPlayerbotAIConfig.MediumHealth);
}

bool PortalAwaitTrigger::IsActive()
{
    if (bot->IsInCombat() || PlayerbotAI::IsTank(bot))
        return false;
    return VioletHoldAwaitsOffPortal(bot, VioletHoldOpenPortal(bot, VH_PORTAL_AWAIT), VioletHoldTank(bot));
}

bool PortalKeeperTrigger::IsActive()
{
    return bot->IsInCombat() && botAI->IsDps(bot) && !IsTankedVioletHoldKeeper(AI_VALUE(Unit*, "current target")) &&
           VioletHoldPortalKeeper(bot);
}
