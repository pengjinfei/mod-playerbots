/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "UKTriggers.h"
#include "Playerbots.h"
#include "AiObjectContext.h"
#include "Creature.h"
#include "HealthTriggers.h"
#include "Log.h"
#include "Map.h"
#include "ModelIgnoreFlags.h"
#include "Playerbots.h"
#include "Spell.h"
#include "Unit.h"

#include <algorithm>
#include <list>
#include "ThreatHelpers.h"

namespace
{
    constexpr float kIngvarDarkSmashConeRadians = 1.04719755f;
}

Unit* FindIngvarCrowdingMember(PlayerbotAI* botAI, Player* bot)
{
    Unit* nearest = nullptr;
    float nearestDistance = kIngvarSpreadRadius;
    for (ObjectGuid const& guid : botAI->GetAiObjectContext()->GetValue<GuidVector>("group members")->Get())
    {
        if (guid == bot->GetGUID())
            continue;

        Unit* member = botAI->GetUnit(guid);
        if (!member || !member->IsAlive() || member->GetMapId() != bot->GetMapId())
            continue;

        float const distance = bot->GetExactDist2d(member);
        if (distance < nearestDistance)
        {
            nearest = member;
            nearestDistance = distance;
        }
    }
    return nearest;
}

bool KelesethFrostTombTrigger::IsActive()
{
    GuidVector members = AI_VALUE(GuidVector, "group members");
    for (auto& member : members)
    {
        Unit* unit = botAI->GetUnit(member);
        if (unit && unit->HasAura(SPELL_FROST_TOMB))
        {
            return true;
        }
    }
    return false;
}

bool DalronnDpsTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "dalronn the controller");
    if (!boss || !boss->isTargetableForAttack()) { return false; }

    // This doesn't cause issues with healers currently and they will continue to heal even when included here
    return !PlayerbotAI::IsTank(bot);
}

bool IngvarDreadfulRoarTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss) { return false; }

    if (boss->FindCurrentSpellBySpellId(SPELL_DREADFUL_ROAR))
    {
        return true;
    }
    return false;
}

bool IngvarSmashTankTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss || !PlayerbotAI::IsTank(bot)) { return false; }

    // Ingvar's script casts the base spell IDs (42669/42723). The spell system
    // resolves their heroic effects to 59706/59709. Its instantaneous cast is
    // not reliably visible as a current Spell to playerbot ticks, but the script
    // roots the boss for exactly the 3.75 s smash window.
    if (boss->FindCurrentSpellBySpellId(SPELL_SMASH_N) ||
        boss->FindCurrentSpellBySpellId(SPELL_DARK_SMASH_N) || boss->HasUnitState(UNIT_STATE_ROOT))
    {
        LOG_DEBUG("playerbots", "Ingvar diagnostic: smash trigger active bot={} boss={} dist={:.2f}",
                  bot->GetName(), boss->GetGUID().ToString(), bot->GetExactDist2d(boss));
        return true;
    }
    return false;
}

bool IngvarDarkSmashNonTankTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss || PlayerbotAI::IsTank(bot) || boss->GetDisplayId() != INGVAR_UNDEAD_DISPLAY_ID ||
        !boss->HasUnitState(UNIT_STATE_ROOT))
        return false;

    // The hero spell's unique-target list is the union of its effects. Only
    // effect 0 is the 60 degree front cone; move non-tanks out of that arc.
    // Do not require current target == boss: a healer or targetless member can
    // be in the cone even when it is not currently attacking Ingvar.
    // HasInArc carries no range term. Effect 0 stops at 10 yd (SpellRadius index 13),
    // so a member beyond that radius is not in the cone at all.
    bool const inFrontCone = boss->HasInArc(kIngvarDarkSmashConeRadians, bot) &&
        bot->GetExactDist2d(boss) <= kIngvarSmashConeRadius;
    if (inFrontCone)
    {
        Unit* currentTarget = AI_VALUE(Unit*, "current target");
        LOG_DEBUG("playerbots", "Ingvar diagnostic: dark-smash trigger bot={} boss={} current_target={} "
                                   "target_is_boss={} "
                                   "front_60=true",
                  bot->GetName(), boss->GetGUID().ToString(),
                  currentTarget ? currentTarget->GetGUID().ToString() : "none", currentTarget == boss);
    }
    return inFrontCone;
}

bool IngvarContactClearanceTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    // 阈值必须覆盖整条 2.0 码 boundary 旁路带并留余量：此前的 1.5 码低于旁路半径，
    // 停在 1.7–1.99 码的近战既不会触发清理、又照样被 effect 0 选中。
    bool const active = boss && !PlayerbotAI::IsTank(bot) && bot->GetExactDist2d(boss) < kIngvarMeleeClearance;
    if (active)
        LOG_DEBUG("playerbots", "Ingvar diagnostic: contact-clearance trigger bot={} distance={:.2f}",
                  bot->GetName(), bot->GetExactDist2d(boss));
    return active;
}

bool NotBehindIngvarTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    Unit* currentTarget = AI_VALUE(Unit*, "current target");
    if (!boss || currentTarget != boss || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot))
        return false;

    // The rear arc is melee's answer to the 10 yd front cone, because melee cannot
    // leave the cone's radius and keep contact. Members that do not need contact are
    // handled by `ingvar ranged clearance` instead and must not be pulled inwards here.
    if (PlayerbotAI::IsRanged(bot))
        return false;

    return !AI_VALUE2(bool, "behind", "current target");
}

bool IngvarRangedClearanceTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss || PlayerbotAI::IsTank(bot))
        return false;

    if (!PlayerbotAI::IsRanged(bot) && !PlayerbotAI::IsHeal(bot))
        return false;

    // Effect 0 of Smash / Dark Smash cannot select anything past 10 yd, and the boss
    // turns to its victim constantly, so for these roles the safe criterion is range
    // rather than the momentary rear arc.
    if (!bot->IsInCombat() || !boss->IsInCombat())
        return false;

    bool const active = bot->GetExactDist2d(boss) < kIngvarRangedClearance;
    if (active)
        LOG_DEBUG("playerbots", "Ingvar diagnostic: ranged-clearance trigger bot={} distance={:.2f}",
                  bot->GetName(), bot->GetExactDist2d(boss));
    return active;
}

bool IngvarSpreadTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss || PlayerbotAI::IsTank(bot))
        return false;

    // Only hold a spread position once the encounter is running: before the pull the
    // party is still on its prepared marks and must not scatter off them.
    if (!bot->IsInCombat() || !boss->IsInCombat())
        return false;

    // Melee has to keep contact, so it cannot trade its position for separation.
    if (!PlayerbotAI::IsRanged(bot) && !PlayerbotAI::IsHeal(bot))
        return false;

    Unit* crowd = FindIngvarCrowdingMember(botAI, bot);
    if (crowd)
        LOG_DEBUG("playerbots", "Ingvar diagnostic: spread trigger bot={} crowd={} distance={:.2f}",
                  bot->GetName(), crowd->GetName(), bot->GetExactDist2d(crowd));
    return crowd != nullptr;
}

Unit* FindIngvarLosAnchor(PlayerbotAI* botAI, Player* bot)
{
    Unit* tank = botAI->GetAiObjectContext()->GetValue<Unit*>("main tank")->Get();
    if (tank && tank->IsAlive() && tank != bot && tank->GetMapId() == bot->GetMapId())
        return tank;

    // 主坦阵亡时锚点退回 boss：这时"能看见战斗"仍然是治疗/驱散/输出的共同前提。
    return FindThreatTarget(bot, "ingvar the plunderer");
}

bool IngvarPointHasLosTo(Player* bot, Unit* anchor, float x, float y, float z)
{
    if (!anchor || !bot->IsInWorld() || !bot->GetMap())
        return true;

    float ax = anchor->GetPositionX();
    float ay = anchor->GetPositionY();
    float az = anchor->GetPositionZ() + anchor->GetCollisionHeight();
    return bot->GetMap()->isInLineOfSight(x, y, z + bot->GetCollisionHeight(), ax, ay, az,
                                          bot->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS,
                                          VMAP::ModelIgnoreFlags::Nothing);
}

bool IngvarHasLosTo(Player* bot, Unit* anchor)
{
    return IngvarPointHasLosTo(bot, anchor, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
}

bool IngvarLosLostTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss || !bot->IsInCombat() || !boss->IsInCombat())
        return false;

    // 近战贴着坦克打，不会被柱子隔开；坦克本人就是锚点。
    if (PlayerbotAI::IsTank(bot) || (!PlayerbotAI::IsRanged(bot) && !PlayerbotAI::IsHeal(bot)))
        return false;

    Unit* anchor = FindIngvarLosAnchor(botAI, bot);
    if (!anchor || anchor == bot)
        return false;

    // 超出取值层本来就够不到的距离时，问题是距离不是视线，交给既有的接近动作。
    if (bot->GetExactDist2d(anchor) > sPlayerbotAIConfig.HealDistance * 2)
        return false;

    if (IngvarHasLosTo(bot, anchor))
        return false;

    LOG_DEBUG("playerbots", "Ingvar diagnostic: los lost bot={} anchor={} dist={:.2f}",
              bot->GetName(), anchor->GetName(), bot->GetExactDist2d(anchor));
    return true;
}

bool IngvarDownTopUpTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss || !boss->HasUnitFlag2(UNIT_FLAG2_FEIGN_DEATH) || !PlayerbotAI::IsHeal(bot) ||
        AI_VALUE2(uint8, "mana", "self target") < kIngvarTopUpManaPct)
        return false;

    Unit* target = AI_VALUE(Unit*, "party member to heal");
    return target && target->IsPlayer() && target->GetHealthPct() < kIngvarTopUpHealthPct &&
           botAI->CanCastSpell(OffhealSpellName(bot), target);
}

bool IngvarShadowAxeTrigger::IsActive()
{
    std::list<Creature*> axes;
    bot->GetCreatureListWithEntryInGrid(axes, NPC_THROW, 20.0f);
    return std::any_of(axes.begin(), axes.end(), [](Creature const* axe)
    {
        return axe && axe->IsAlive();
    });
}

Unit* UkEngagedProtoDrake(PlayerbotAI* botAI, Player* bot)
{
    Unit* best = nullptr;
    float bestDist = 40.0f;
    for (ObjectGuid const guid : botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get())
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsAlive() || !unit->IsInCombat() || unit->GetEntry() != NPC_ENSLAVED_PROTO_DRAKE)
            continue;
        float const dist = bot->GetExactDist2d(unit);
        if (dist < bestDist)
        {
            best = unit;
            bestDist = dist;
        }
    }
    return best;
}

bool UkProtoDrakeFrontTrigger::IsActive()
{
    if (PlayerbotAI::IsTank(bot) || !bot->IsInCombat())
        return false;

    Unit* drake = UkEngagedProtoDrake(botAI, bot);
    if (!drake)
        return false;

    float const dist = bot->GetExactDist2d(drake);
    float const reach = drake->GetCombatReach();
    bool const inBreath = dist < kProtoDrakeBreathRadius + reach + kProtoDrakeMargin && drake->HasInArc(M_PI, bot);
    bool const inKnock = !PlayerbotAI::IsMelee(bot) && dist < kProtoDrakeKnockRadius + reach + kProtoDrakeMargin;
    return inBreath || inKnock;
}
