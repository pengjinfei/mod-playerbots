/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "UPTriggers.h"
#include <cmath>

#include "EncounterHelpers.h"
#include "InstanceScript.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"

bool SkadiFreezingCloudTrigger::IsActive()
{
    // Not FindThreatTarget: between gauntlet packs the group drops out of combat and a healer sat drinking in the
    // cloud until it died (12-11 b1 realm1, b2 realm6, b3 realm1, each followed by a wipe).
    Unit* bossMount = bot->FindNearestCreature(NPC_GRAUF, 250.0f, true);
    if (!bossMount) { return false; }

    // Need to check two conditions here - the persistent ground effect doesn't
    // seem to be detectable until 3-5 secs in, despite it dealing damage.
    // The initial breath triggers straight away but once it's over, the bots will run back on
    // to the freezing cloud and take damage.
    // Therefore check both conditions and trigger on either.

    // Check this one first, if true then we don't need to iterate over any objects
    if (bossMount->HasAura(SPELL_FREEZING_CLOUD_BREATH_RIGHT) || bossMount->HasAura(SPELL_FREEZING_CLOUD_BREATH_LEFT))
    {
        return true;
    }

    // Otherwise, check for persistent ground objects emitting the freezing cloud
    return !SkadiFreezingClouds(bot, SKADI_CLOUD_SEARCH_RANGE).empty();
}

std::vector<Unit*> SkadiFreezingClouds(Player* bot, float range)
{
    std::vector<Unit*> clouds;
    for (uint32 entry : { NPC_BREATH_TRIGGER, NPC_HARPOON_LOOT_SPARKLES, NPC_YMIRJAR_WARRIOR, NPC_YMIRJAR_WITCH_DOCTOR,
                          NPC_YMIRJAR_HARPOONER })
    {
        std::list<Creature*> creatures;
        bot->GetCreatureListWithEntryInGrid(creatures, entry, range);
        for (Creature* creature : creatures)
            if (creature->HasAura(SPELL_FREEZING_CLOUD))
                clouds.push_back(creature);
    }
    return clouds;
}

float SkadiBreathSafeY(Player* bot)
{
    Creature* grauf = bot->FindNearestCreature(NPC_GRAUF, 250.0f, true);
    if (!grauf)
        return 0.0f;

    float const left = SKADI_BREATH_SPLIT_Y - 6.0f, right = SKADI_BREATH_SPLIT_Y + 5.0f;
    if (grauf->HasAura(SPELL_FREEZING_CLOUD_BREATH_LEFT))
        return left;
    if (grauf->HasAura(SPELL_FREEZING_CLOUD_BREATH_RIGHT))
        return right;

    // The side shows before the breath: Grauf leaves the breach (520.5,-541.6) for a point over one half, 2.04 rad
    // off the breach for the left one (500.2,-501.7), 2.36 for the right (496.4,-517.6), and hovers there 2 s. The
    // aura comes with the first clouds: under it the east end was hit 0.1-0.3 s later, mid corridor about 1 s
    // (123 runs: 348 member-breaths still on the breathed half, 55 of them took 10k or more; q14 realm 3, a shaman
    // dead in 1 s). It comes back to the breach from the south, behind it.
    float const dx = grauf->GetPositionX() - 520.5f, dy = grauf->GetPositionY() + 541.6f;
    float const off = dx * dx + dy * dy;
    if (dy < 1.0f || off < 3.0f * 3.0f || off > 50.0f * 50.0f)
        return 0.0f;
    return std::atan2(dy, dx) < 2.20f ? left : right;
}

bool SkadiBreathSideTrigger::IsActive()
{
    float const safeY = SkadiBreathSafeY(bot);
    if (!safeY)
        return false;

    // Out of the clouds' reach, not just past the split: they hit 4.5 yd from their rows (3 yd and the player's
    // size), to y -514.7 on a left breath and -509.3 on a right one. A yard past the split counted as safe, 122 of
    // 417 standing there were hit.
    return safeY < SKADI_BREATH_SPLIT_Y ? bot->GetPositionY() > -515.2f : bot->GetPositionY() < -508.8f;
}

bool SkadiWhirlwindTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "skadi the ruthless");
    return boss && boss->HasAura(SPELL_SKADI_WHIRLWIND);
}

bool BerserkerFearNear(PlayerbotAI* botAI, Player* bot)
{
    if (bot->getClass() != CLASS_SHAMAN)
        return false;
    for (ObjectGuid guid : botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get())
        if (guid.GetEntry() == NPC_YMIRJAR_BERSERKER)
            return true;
    return false;
}

bool BerserkerTremorTrigger::IsActive()
{
    return BerserkerFearNear(botAI, bot) && !AI_VALUE2(bool, "has totem", "tremor totem");
}

bool YmironBaneTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "king ymiron");
    if (!boss) { return false; }

    return boss->FindCurrentSpellBySpellId(SPELL_BANE) || boss->HasAura(SPELL_BANE);
}

Unit* FixatingWolf(Player* member)
{
    Aura* fixate = member->GetAura(SPELL_WOLF_FIXATE);
    Unit* wolf = fixate ? fixate->GetCaster() : nullptr;
    return wolf && wolf->IsAlive() ? wolf : nullptr;
}

Player* WolfFixatedCloth(Player* bot, Unit*& wolf)
{
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;
    Player* found = nullptr;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == bot || !member->IsAlive() || member->GetMapId() != bot->GetMapId() ||
            (member->getClass() != CLASS_PRIEST && member->getClass() != CLASS_MAGE))
            continue;
        Unit* fixating = FixatingWolf(member);
        if (fixating && (!found || member->getClass() == CLASS_PRIEST))
        {
            found = member;
            wolf = fixating;
        }
    }
    return found;
}

bool WolfFixateTrigger::IsActive()
{
    Unit* wolf = nullptr;
    return bot->getClass() == CLASS_PALADIN && WolfFixatedCloth(bot, wolf) && !wolf->HasUnitState(UNIT_STATE_STUNNED);
}

// The wolf biting this priest, unless the paladin has stopped it or its bites.
static Unit* WolfOnPriest(Player* bot, PlayerbotAI* botAI)
{
    Unit* wolf = bot->getClass() == CLASS_PRIEST ? FixatingWolf(bot) : nullptr;
    return wolf && !wolf->HasUnitState(UNIT_STATE_STUNNED) && !botAI->HasAura("hand of protection", bot) ? wolf
                                                                                                           : nullptr;
}

bool WolfFixateOnPriestTrigger::IsActive()
{
    if (!WolfOnPriest(bot, botAI))
        return false;
    Aura* fixate = bot->GetAura(SPELL_WOLF_FIXATE);
    int32 const elapsed = fixate->GetMaxDuration() - fixate->GetDuration();
    return elapsed >= WOLF_FIXATE_UNANSWERED_MS && elapsed <= WOLF_FIXATE_ANSWER_WINDOW_MS;
}

bool WolfFixateOnRogueTrigger::IsActive()
{
    Unit* wolf = bot->getClass() == CLASS_ROGUE ? FixatingWolf(bot) : nullptr;
    return wolf && !wolf->HasUnitState(UNIT_STATE_STUNNED);
}

bool WolfFixateOnPriestHurtTrigger::IsActive()
{
    return bot->GetHealthPct() < WOLF_FIXATE_SELF_HEAL_PCT && WolfOnPriest(bot, botAI);
}

Unit* YmironBaneUp(Player* bot)
{
    Unit* boss = FindThreatTarget(bot, "king ymiron");
    if (!boss || !(boss->FindCurrentSpellBySpellId(SPELL_BANE) || boss->HasAura(SPELL_BANE)))
        return nullptr;
    return boss;
}

Unit* StepOutBoss(PlayerbotAI* botAI, Player* bot, float& clear)
{
    if (botAI->IsTank(bot))
        return nullptr;
    clear = YMIRON_BANE_CLEAR;
    if (Unit* baned = YmironBaneUp(bot))
        return baned;
    if (!botAI->IsRanged(bot))
        return nullptr;
    Unit* boss = FindThreatTarget(bot, "king ymiron");
    if (!boss && (boss = FindThreatTarget(bot, "gortok palehoof")))
        clear = GORTOK_SMASH_RADIUS + bot->GetCombatReach() + 1.0f;
    // Not from a boss that is on the member itself: running would take it from the tank.
    return boss && boss->GetVictim() != bot ? boss : nullptr;
}

bool YmironBaneStepOutTrigger::IsActive()
{
    float clear = 0.0f;
    Unit* boss = StepOutBoss(botAI, bot, clear);
    return boss && bot->GetExactDist2d(boss) < clear;
}

GameObject* SkadiNearestLauncher(Player* bot)
{
    GameObject* launcher = nullptr;
    for (uint32 entry : { GO_HARPOON_LAUNCHER_1, GO_HARPOON_LAUNCHER_2, GO_HARPOON_LAUNCHER_3 })
        if (GameObject* go = bot->FindNearestGameObject(entry, 250.0f))
            if (!launcher || bot->GetDistance(go) < bot->GetDistance(launcher))
                launcher = go;
    return launcher;
}

// After a reset a new Grauf waits at the far end; the carriers stood at the launchers for good and the group never
// gathered to start again (hpass821 realm 7).
bool SkadiHarpoonReady(Player* bot)
{
    InstanceScript const* instance = bot->GetInstanceScript();
    return instance && instance->GetData(DATA_SKADI_THE_RUTHLESS) == IN_PROGRESS &&
           bot->HasItemCount(ITEM_HARPOON, 1) && bot->FindNearestCreature(NPC_GRAUF, 250.0f, true);
}

bool SkadiCarrierWaitsForTank(Player* bot)
{
    GameObject* launcher = SkadiNearestLauncher(bot);
    if (!launcher || bot->GetDistance(launcher) <= INTERACTION_DISTANCE - 1.0f)
        return false;
    Player* tank = EncounterHelpers::GetGroupMainTank(bot);
    return tank && tank != bot && tank->IsAlive() && tank->GetDistance(launcher) > 25.0f;
}

Unit* SkadiNextGauntletAdd(Player* bot)
{
    Unit* nearest = nullptr;
    for (uint32 entry : { NPC_YMIRJAR_WARRIOR, NPC_YMIRJAR_WITCH_DOCTOR, NPC_YMIRJAR_HARPOONER })
    {
        std::list<Creature*> adds;
        bot->GetCreatureListWithEntryInGrid(adds, entry, 150.0f);
        for (Creature* add : adds)
        {
            if (!add->IsAlive() || !add->IsHostileTo(bot) || !add->isTargetableForAttack(true, bot))
                continue;
            if (!nearest || bot->GetExactDist2d(add) < bot->GetExactDist2d(nearest))
                nearest = add;
        }
    }
    return nearest;
}

uint32 SkadiGauntletAddsNear(Unit* center, Player* bot, float range)
{
    uint32 count = 0;
    for (uint32 entry : { NPC_YMIRJAR_WARRIOR, NPC_YMIRJAR_WITCH_DOCTOR, NPC_YMIRJAR_HARPOONER })
    {
        std::list<Creature*> adds;
        center->GetCreatureListWithEntryInGrid(adds, entry, range);
        for (Creature* add : adds)
            if (add->IsAlive() && add->IsHostileTo(bot) && add->isTargetableForAttack(true, bot))
                ++count;
    }
    return count;
}

bool SkadiHoldsBack(Player* bot, PlayerbotAI* botAI)
{
    if (botAI->IsTank(bot) || !bot->FindNearestCreature(NPC_GRAUF, 250.0f, true))
        return false;
    Player* tank = EncounterHelpers::GetGroupMainTank(bot);
    if (!tank || tank == bot || !tank->IsAlive() || bot->GetDistance(tank) > 28.0f)
        return false;
    for (uint32 entry : { NPC_YMIRJAR_WARRIOR, NPC_YMIRJAR_WITCH_DOCTOR, NPC_YMIRJAR_HARPOONER })
    {
        std::list<Creature*> adds;
        bot->GetCreatureListWithEntryInGrid(adds, entry, 45.0f);
        for (Creature* add : adds)
            if (add->IsAlive() && add->isMoving() && !add->IsInCombat() && add->IsHostileTo(bot) &&
                tank->GetDistance(add) < bot->GetDistance(add))
                return true;
    }
    return false;
}

bool SvalaHealCover(Player* bot)
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (member && member != bot && member->IsAlive() && PlayerbotAI::IsHeal(member) && member->IsInMap(bot) &&
            !member->HasUnitState(UNIT_STATE_STUNNED) && bot->GetDistance(member) <= 40.0f)
            return true;
    }
    return false;
}

bool SvalaIsChanneler(Player* bot, Unit* unit)
{
    // Compared, never dereferenced: "current target" and action targets are raw pointers that outlive the channelers'
    // despawn (b14 realm 4 crashed reading one).
    if (!unit)
        return false;
    std::list<Creature*> channelers;
    bot->GetCreatureListWithEntryInGrid(channelers, NPC_RITUAL_CHANNELER, 100.0f);
    for (Creature* channeler : channelers)
        if (channeler == unit && channeler->IsAlive())
            return true;
    return false;
}

bool SvalaChannelerBlocked(Player* bot)
{
    uint32 stacks = 0;
    Unit::AuraApplicationMapBounds shadows = bot->GetAppliedAuras().equal_range(SPELL_SHADOWS_IN_THE_DARK_DOT);
    for (Unit::AuraApplicationMap::const_iterator itr = shadows.first; itr != shadows.second; ++itr)
        stacks += itr->second->GetBase()->GetStackAmount();
    return !SvalaHealCover(bot) || stacks >= SVALA_SHADOWS_STACK_CAP;
}

Unit* SvalaChannelerAimedAt(Player* bot, PlayerbotAI* botAI)
{
    if (SvalaIsChanneler(bot, bot->GetVictim()))
        return bot->GetVictim();
    Unit* current = botAI->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    if (SvalaIsChanneler(bot, current))
        return current;
    for (CurrentSpellTypes type : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL })
        if (Spell* spell = bot->GetCurrentSpell(type))
            if (SvalaIsChanneler(bot, spell->m_targets.GetUnitTarget()))
                return spell->m_targets.GetUnitTarget();
    return nullptr;
}

bool SvalaRitualHealSpotTrigger::IsActive()
{
    return botAI->IsHeal(bot) && bot->FindNearestCreature(NPC_RITUAL_CHANNELER, 100.0f, true) &&
           bot->GetExactDist(SVALA_HEAL_SPOT_X, SVALA_HEAL_SPOT_Y, SVALA_HEAL_SPOT_Z) > 5.0f;
}

bool SkadiTankPackTrigger::IsActive()
{
    return botAI->IsTank(bot) && bot->FindNearestCreature(NPC_GRAUF, 250.0f, true) &&
           SkadiGauntletAddsNear(bot, bot, 8.0f) >= 2;
}

Unit* SkadiOnGround(Player* bot)
{
    Creature* skadi = bot->FindNearestCreature(NPC_SKADI_THE_RUTHLESS, 150.0f, true);
    if (!skadi || skadi->GetVehicle() || !skadi->IsInCombat() || !skadi->isTargetableForAttack(true, bot))
        return nullptr;
    return skadi;
}

// Held at the Harpoon Launchers, the group has Skadi land among it when Grauf falls: the tank was still out of combat
// and he whirlwinded the healer to death in 30 s, the wipe followed (my-mac run 100215).
bool SkadiLandedTrigger::IsActive()
{
    if (!botAI->IsTank(bot))
        return false;
    Unit* skadi = SkadiOnGround(bot);
    return skadi && AI_VALUE(Unit*, "current target") != skadi;
}

bool SkadiTankPullNextTrigger::IsActive()
{
    if (!botAI->IsTank(bot) || !bot->FindNearestCreature(NPC_GRAUF, 250.0f, true))
        return false;

    // Busy with a pack already: finish it first.
    if (!AI_VALUE(GuidVector, "attackers").empty())
        return false;

    return SkadiNextGauntletAdd(bot) != nullptr;
}

bool SkadiHarpoonPickupTrigger::IsActive()
{
    // Damage dealers fetch harpoons; the tank holds the gauntlet adds and the healer stays on the group.
    if (botAI->IsTank(bot) || botAI->IsHeal(bot) || bot->HasItemCount(ITEM_HARPOON, 1))
        return false;

    if (!bot->FindNearestCreature(NPC_GRAUF, 250.0f, true))
        return false;

    GameObject* harpoon = bot->FindNearestGameObject(GO_HARPOON, 60.0f);
    return harpoon && harpoon->isSpawned();
}

bool SkadiHarpoonLaunchTrigger::IsActive()
{
    return SkadiHarpoonReady(bot);
}
