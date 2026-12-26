/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "OCTriggers.h"
#include "DungeonRunActions.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"

bool DrakosUnstableSphereTrigger::IsActive()
{
    // Melee stay on the boss: they get hit anyway and it just causes a lot of running around and chaos. Once he is dead
    // his spheres still go off, and everyone steps clear of them.
    if (bot->IsInCombat() && (PlayerbotAI::IsTank(bot) || PlayerbotAI::IsMelee(bot)))
        return false;

    GuidVector targets = AI_VALUE(GuidVector, "nearest hostile npcs");
    for (auto& target : targets)
    {
        Unit* unit = botAI->GetUnit(target);
        if (unit && unit->GetEntry() == NPC_UNSTABLE_SPHERE)
        {
            return true;
        }
    }
    return false;
}

Unit* OccMasterlessDrakeTarget(Player* bot)
{
    if (bot->GetMapId() != OCULUS_MAP_ID)
        return nullptr;

    Creature* eregos = bot->FindNearestCreature(NPC_LEY_GUARDIAN_EREGOS, 250.0f, true);
    if (!eregos || eregos->HasUnitFlag(UNIT_FLAG_NON_ATTACKABLE))
        return nullptr;

    return eregos;
}

Player* OccMasterlessDrakeAnchor(Player* bot)
{
    Group* group = bot->GetGroup();
    Player* leader = group ? ObjectAccessor::GetPlayer(*bot, group->GetLeaderGUID()) : nullptr;
    return leader != bot ? leader : nullptr;
}

static DungeonRunAdvanceAction* OccDungeonRun(Player* player)
{
    PlayerbotAI* ai = player ? GET_PLAYERBOT_AI(player) : nullptr;
    return ai ? dynamic_cast<DungeonRunAdvanceAction*>(ai->GetAiObjectContext()->GetAction("dungeon run advance"))
              : nullptr;
}

// Anyone still fighting or under Urom's Frostbomb: the essence does not work in combat (SPELL_FAILED_AFFECTING_COMBAT),
// and once the rest flew up and pulled Eregos the one left on Urom's platform never got off it.
static bool StillAtRisk(Player* bot)
{
    return bot->IsInCombat() || bot->HasAura(SPELL_FROSTBOMB_UROM) || bot->HasAura(SPELL_TIME_BOMB);
}

static bool OccGroupNotReadyToMount(Player* bot)
{
    Group* group = bot->GetGroup();
    if (!group)
        return StillAtRisk(bot);
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        if (Player* member = ref->GetSource();
            member && member->IsAlive() && member->IsInMap(bot) && StillAtRisk(member))
            return true;
    return false;
}

bool OccWantsDrake(PlayerbotAI* botAI)
{
    Player* bot = botAI->GetBot();
    if (Player* master = botAI->GetMaster())
        return master->GetVehicleBase() && (botAI->HasGameClientMaster() || !StillAtRisk(bot));

    if (bot->GetMapId() != OCULUS_MAP_ID)
        return false;
    // Not while Urom's Frostbomb still ticks on anyone: nobody heals on a drake, and a member mounted at half health
    // with it died in 15 s, the group after him (oc_eregos8 realm 6). Nor while anyone fights: left in combat, he cannot
    // mount and dies on the platform under Eregos's volleys (oc_eregos8b realms 1, 2).
    if (OccMasterlessDrakeTarget(bot))
        return !OccGroupNotReadyToMount(bot);

    if (Player* anchor = OccMasterlessDrakeAnchor(bot))
        return anchor->GetVehicleBase() != nullptr;

    DungeonRunAdvanceAction* run = OccDungeonRun(bot);
    // Not before Drakos's last sphere is gone, 18 seconds at most: the others mount after the leader, and nobody steps
    // clear of a sphere while he waits to mount.
    return run && run->WantsToFly() && !bot->FindNearestCreature(NPC_UNSTABLE_SPHERE, 100.0f);
}

bool OccMasterlessLanding(Player* bot)
{
    Player* anchor = OccMasterlessDrakeAnchor(bot);
    if (!anchor || anchor->GetVehicleBase())
        return false;

    DungeonRunAdvanceAction* run = OccDungeonRun(anchor);
    return run && run->Landing();
}

bool DrakeMountTrigger::IsActive() { return !bot->GetVehicleBase() && OccWantsDrake(botAI); }

bool DrakeDismountTrigger::IsActive()
{
    // Not during Eregos: when the leader lost his drake there, the others followed him down onto the cache platform
    // and were killed there by his volleys, on foot (oc_eregos8c realm 6).
    if (Unit* eregos = OccMasterlessDrakeTarget(bot); eregos && eregos->IsInCombat())
        return false;

    Player* master = botAI->GetMaster();
    if (!master)
        return bot->GetVehicleBase() && OccMasterlessLanding(bot);

    return !master->GetVehicleBase() && bot->GetVehicleBase();
}

bool EregosPlanarAnomalyTrigger::IsActive()
{
    Unit* vehicleBase = bot->GetVehicleBase();
    if (bot->GetMapId() != OCULUS_MAP_ID || !vehicleBase)
        return false;

    return vehicleBase->FindNearestCreature(NPC_PLANAR_ANOMALY, PLANAR_ANOMALY_DANGER_RANGE, true) != nullptr;
}

bool GroupFlyingTrigger::IsActive()
{
    Player* master = botAI->GetMaster();
    if (!master)
        return bot->GetMapId() == OCULUS_MAP_ID && bot->GetVehicleBase();

    return master->GetVehicleBase() && bot->GetVehicleBase();
}

bool DrakeCombatTrigger::IsActive()
{
    GuidVector targets = AI_VALUE(GuidVector, "possible targets");
    if (!targets.empty())
        return true;

    // Masterless parties have nobody to start the fight from a drake: open on Eregos ourselves.
    return !botAI->GetMaster() && bot->GetVehicleBase() && OccMasterlessDrakeTarget(bot);
}

bool VarosCloudstriderTrigger::IsActive()
{
    return FindThreatTarget(bot, "varos cloudstrider");
}

bool UromArcaneExplosionTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "mage-lord urom");
    return boss && boss->FindCurrentSpellBySpellId(SPELL_EMPOWERED_ARCANE_EXPLOSION);
}

bool UromTimeBombTrigger::IsActive()
{
    return bot->HasAura(SPELL_TIME_BOMB);
}

bool UromFrostbombAfterFightTrigger::IsActive()
{
    return !bot->IsInCombat() && bot->HasAura(SPELL_FROSTBOMB_UROM);
}
