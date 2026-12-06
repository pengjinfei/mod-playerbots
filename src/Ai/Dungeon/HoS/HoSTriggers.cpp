/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoSTriggers.h"

#include <algorithm>
#include <list>

#include "AiObjectContext.h"
#include "AreaDefines.h"
#include "Creature.h"
#include "Group.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "Playerbots.h"
#include "Spell.h"
#include "ThreatManager.h"
#include "Timer.h"
#include "ThreatHelpers.h"

Unit* HoSTribunal::FindPickupProtectorTarget(PlayerbotAI* botAI)
{
    Player* bot = botAI->GetBot();
    constexpr uint32 TRIBUNAL_BOSS_INDEX = 2;
    constexpr uint32 PROTECTOR_ENTRY = 27983;
    InstanceScript const* instance = bot->GetInstanceScript();
    Group const* group = bot->GetGroup();
    if (bot->GetMapId() != MAP_HALLS_OF_STONE || !bot->GetMap()->IsHeroic() || !bot->IsAlive() || !bot->IsInCombat() ||
        bot->getClass() != CLASS_PALADIN || !PlayerbotAI::IsTank(bot) || bot->HasUnitState(UNIT_STATE_LOST_CONTROL) ||
        !instance || instance->GetBossState(TRIBUNAL_BOSS_INDEX) != IN_PROGRESS || !group)
        return nullptr;

    AiObjectContext* context = botAI->GetAiObjectContext();
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target || target->GetEntry() != PROTECTOR_ENTRY || !target->IsAlive() || !target->IsInWorld() ||
        !bot->IsInMap(target) || !bot->InSamePhase(target) || !bot->IsValidAttackTarget(target) ||
        !bot->IsWithinMeleeRange(target))
        return nullptr;

    Unit* holder = target->GetVictim();
    Player* victim = holder ? holder->ToPlayer() : nullptr;
    if (!victim || !victim->IsAlive() || !victim->IsInWorld() || !group->IsMember(victim->GetGUID()) ||
        !bot->IsInMap(victim) || !bot->InSamePhase(victim) || PlayerbotAI::IsTank(victim))
        return nullptr;

    return target;
}

bool TribunalPickupProtectorTrigger::IsActive()
{
    Unit* target = HoSTribunal::FindPickupProtectorTarget(botAI);
    return target && botAI->CanCastSpell("hand of reckoning", target);
}

bool HoSTribunal::IsHealerActive(PlayerbotAI* botAI)
{
    Player* bot = botAI->GetBot();
    InstanceScript const* instance = bot->GetInstanceScript();
    constexpr uint32 TRIBUNAL_BOSS_INDEX = 2;
    return bot->GetMapId() == MAP_HALLS_OF_STONE && bot->GetMap()->IsHeroic() && bot->IsAlive() && bot->IsInCombat() &&
           PlayerbotAI::IsHeal(bot) && instance && instance->GetBossState(TRIBUNAL_BOSS_INDEX) == IN_PROGRESS;
}

bool HoSTribunal::IsSmashSource(Player const* bot, Creature const* source)
{
    return source && source->GetEntry() == NPC_CUSTODIAN && source->IsAlive() && source->IsInCombat() &&
           bot->IsInMap(source) && bot->InSamePhase(source);
}

bool HoSTribunal::CalculateHealerSmashExposure(PlayerbotAI* botAI)
{
    if (!IsHealerActive(botAI))
        return false;

    Player* bot = botAI->GetBot();
    std::list<Creature*> sources;
    bot->GetCreatureListWithEntryInGrid(sources, NPC_CUSTODIAN, SMASH_EXPOSURE_DISTANCE);
    return std::any_of(
        sources.begin(), sources.end(), [bot](Creature const* source)
        { return IsSmashSource(bot, source) && bot->GetExactDist2d(source) <= SMASH_EXPOSURE_DISTANCE; });
}

bool TribunalHealerAvoidSmashTrigger::IsActive()
{
    return HoSTribunal::IsHealerActive(botAI) && AI_VALUE(bool, "tribunal healer smash exposure");
}

namespace
{
void TraceKrystallusSpreadTrigger(PlayerbotAI* botAI, Unit const* boss, bool active)
{
    Player* bot = botAI->GetBot();
    InstanceScript const* instance = bot->GetInstanceScript();
    // HoS stores Krystallus's encounter state in GetData(BOSS_KRYSTALLUS).
    constexpr uint32 DATA_KRYSTALLUS = 0;
    if (!instance || instance->GetData(DATA_KRYSTALLUS) != IN_PROGRESS)
        return;

    Group const* group = bot->GetGroup();
    if (!group || group->GetMembersCount() > MAXGROUPSIZE)
        return;

    AiObjectContext* context = botAI->GetAiObjectContext();
    float nearest = -1.0f;
    for (ObjectGuid const& guid : context->GetValue<GuidVector>("group members")->Get())
    {
        Unit* member = botAI->GetUnit(guid);
        if (!member || member == bot || !bot->IsInMap(member))
            continue;

        float const distance = bot->GetExactDist2d(member);
        if (nearest < 0.0f || distance < nearest)
            nearest = distance;
    }

    Unit const* current = context->GetValue<Unit*>("current target")->Get();
    LOG_TRACE("playerbots.krystallus",
              "krystallus-spread-trigger app_ms={} instance={} bot={} engine={} combat={} boss_found={} "
              "boss_combat={} boss_victim_self={} own_threatened={} current_guid={} current_entry={} "
              "slam_aura={} slow_aura={} mgen={} nearest={:.2f} active={}",
              getMSTime(), bot->GetInstanceId(), bot->GetName(), uint32(botAI->GetState()), bot->IsInCombat(),
              boss != nullptr, boss && boss->IsInCombat(), boss && boss->GetVictim() == bot,
              bot->GetThreatMgr().GetThreatenedByMeList().size(), current ? current->GetGUID().GetCounter() : 0,
              current ? current->GetEntry() : 0, bot->HasAura(SPELL_GROUND_SLAM), bot->HasAura(DEBUFF_GROUND_SLAM),
              uint32(bot->GetMotionMaster()->GetCurrentMovementGeneratorType()), nearest, active);
}
}  // namespace

bool KrystallusGroundSlamTrigger::IsActive()
{
    Unit* boss = AI_VALUE2(Unit*, "find target", "krystallus");

    // Check both of these... the spell is applied first, debuff later.
    // Neither is active for the full duration so we need to trigger off both
    bool const active =
        boss &&
        (bot->HasAura(SPELL_GROUND_SLAM) || bot->HasAura(DEBUFF_GROUND_SLAM) ||
         (boss->IsInCombat() && boss->GetVictim() != bot && (PlayerbotAI::IsRanged(bot) || PlayerbotAI::IsHeal(bot))));
    if (bot->getClass() == CLASS_SHAMAN && bot->GetMapId() == MAP_HALLS_OF_STONE &&
        sLog->ShouldLog("playerbots.krystallus", LOG_LEVEL_TRACE) && PlayerbotAI::IsRangedDps(bot) &&
        !PlayerbotAI::IsHeal(bot))
        TraceKrystallusSpreadTrigger(botAI, boss, active);

    return active;
}

std::vector<NextAction> KrystallusGroundSlamTrigger::getHandlers()
{
    bool const slammed = bot->HasAura(SPELL_GROUND_SLAM) || bot->HasAura(DEBUFF_GROUND_SLAM);
    if (slammed)
        return {NextAction("shatter spread", ACTION_RAID + 5)};

    // A ranged DPS shaman between targets can use the preparation tick before routine totems.
    if (bot->getClass() == CLASS_SHAMAN && PlayerbotAI::IsRangedDps(bot) && !PlayerbotAI::IsHeal(bot) &&
        !AI_VALUE(Unit*, "current target"))
        return {NextAction("shatter spread", ACTION_RAID - 4)};

    return {NextAction("shatter spread", ACTION_NORMAL + 1)};
}

bool KrystallusHealerReachTankTrigger::IsActive()
{
    if (bot->GetMapId() != MAP_HALLS_OF_STONE || !bot->IsAlive() || !bot->IsInCombat() || !PlayerbotAI::IsHeal(bot) ||
        bot->HasAura(SPELL_GROUND_SLAM) || bot->HasAura(DEBUFF_GROUND_SLAM))
        return false;

    Unit* boss = AI_VALUE2(Unit*, "find target", "krystallus");
    Unit* tank = AI_VALUE(Unit*, "main tank");
    if (!boss || !boss->IsInCombat() || !tank || tank == bot || !tank->IsAlive() || !bot->IsInMap(tank))
        return false;

    return !bot->IsWithinCombatRange(tank, botAI->GetRange("heal")) || !bot->IsWithinLOSInMap(tank);
}

bool SjonnirLightningRingTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "sjonnir the ironshaper");
    if (!boss) { return false; }

    return boss->HasUnitState(UNIT_STATE_CASTING) && boss->FindCurrentSpellBySpellId(SPELL_LIGHTNING_RING);
}

Unit* FindTribunalLosReacquireTarget(PlayerbotAI* botAI)
{
    Player* bot = botAI->GetBot();
    Group* group = bot->GetGroup();
    if (!PlayerbotAI::IsTank(bot) || !bot->IsInCombat() || !group ||
        botAI->HasStrategy("stay", botAI->GetState()) ||
        !botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get().empty() ||
        botAI->GetAiObjectContext()->GetValue<Unit*>("current target")->Get())
    {
        return nullptr;
    }

    Unit* result = nullptr;
    for (ObjectGuid const guid : botAI->GetAiObjectContext()->GetValue<GuidVector>("possible targets no los")->Get())
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsAlive() || unit->GetMapId() != bot->GetMapId() ||
            (unit->GetEntry() != 27983 && unit->GetEntry() != 27984 && unit->GetEntry() != 27985))
        {
            continue;
        }

        Player* victim = unit->GetVictim() ? unit->GetVictim()->ToPlayer() : nullptr;
        if (!victim || !victim->IsAlive() || victim->GetGroup() != group)
            continue;

        bool nearHealer = false;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (member && member->IsAlive() && member->GetMapId() == bot->GetMapId() &&
                PlayerbotAI::IsHeal(member) && unit->GetExactDist(member) <= botAI->GetRange("heal"))
            {
                nearHealer = true;
                break;
            }
        }
        if (nearHealer && (!result || bot->GetExactDist(unit) < bot->GetExactDist(result)))
            result = unit;
    }

    return result;
}

Unit* FindTribunalRangedLosRegainTarget(PlayerbotAI* botAI)
{
    Player* bot = botAI->GetBot();
    Group* group = bot->GetGroup();
    AiObjectContext* context = botAI->GetAiObjectContext();
    if (bot->GetMapId() != 599 || !bot->IsAlive() || !bot->IsInCombat() || !group ||
        !PlayerbotAI::IsRanged(bot) || PlayerbotAI::IsHeal(bot) || PlayerbotAI::IsTank(bot) ||
        botAI->HasStrategy("stay", botAI->GetState()) || bot->IsNonMeleeSpellCast(false) ||
        !context->GetValue<GuidVector>("attackers")->Get().empty() || context->GetValue<Unit*>("current target")->Get())
    {
        return nullptr;
    }

    Unit* result = nullptr;
    for (ObjectGuid const guid : context->GetValue<GuidVector>("possible targets no los")->Get())
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsAlive() || unit->GetMapId() != bot->GetMapId() ||
            (unit->GetEntry() != 27983 && unit->GetEntry() != 27984 && unit->GetEntry() != 27985) ||
            bot->GetExactDist(unit) > 40.0f || bot->IsWithinLOSInMap(unit))
        {
            continue;
        }

        Player* victim = unit->GetVictim() ? unit->GetVictim()->ToPlayer() : nullptr;
        if (!victim || !victim->IsAlive() || victim->GetGroup() != group)
            continue;

        if (!result || bot->GetExactDist(unit) < bot->GetExactDist(result))
            result = unit;
    }

    return result;
}

bool TribunalRangedLosRegainTrigger::IsActive() { return FindTribunalRangedLosRegainTarget(botAI) != nullptr; }

bool TribunalLosReacquireTrigger::IsActive() { return FindTribunalLosReacquireTarget(botAI) != nullptr; }

bool TribunalHealerReachTankTrigger::IsActive()
{
    if (bot->GetMapId() != 599 || botAI->GetState() != BOT_STATE_NON_COMBAT || !bot->IsAlive() || !bot->IsInCombat() ||
        !PlayerbotAI::IsHeal(bot) || !bot->GetGroup())
        return false;

    Unit* tank = AI_VALUE(Unit*, "main tank");
    if (!tank || tank == bot || !tank->IsAlive() || !bot->IsInMap(tank) ||
        tank->GetHealthPct() > sPlayerbotAIConfig.LowHealth || AI_VALUE(Unit*, "party member to heal no los") != tank)
        return false;

    if (bot->IsWithinCombatRange(tank, botAI->GetRange("heal")) && bot->IsWithinLOSInMap(tank))
        return false;

    for (Unit const* attacker : tank->getAttackers())
    {
        uint32 const entry = attacker->GetEntry();
        if (attacker->IsAlive() && attacker->GetVictim() == tank &&
            (entry == 27983 || entry == 27984 || entry == 27985))
            return true;
    }
    return false;
}

bool TribunalRangedIdleProbeTrigger::IsActive()
{
    if (bot->GetMapId() != 599 || !bot->IsAlive() || !bot->IsInCombat() || !PlayerbotAI::IsRanged(bot) ||
        PlayerbotAI::IsHeal(bot) || PlayerbotAI::IsTank(bot))
    {
        return false;
    }

    uint32 const now = getMSTime();
    if (lastLogMs && getMSTimeDiff(lastLogMs, now) < 1000)
        return false;
    lastLogMs = now;

    AiObjectContext* context = botAI->GetAiObjectContext();
    GuidVector const attackers = context->GetValue<GuidVector>("attackers")->Get();
    Unit* current = context->GetValue<Unit*>("current target")->Get();

    uint32 adds = 0;
    uint32 addsLos = 0;
    float nearest = -1.0f;
    bool nearestLos = false;
    for (ObjectGuid const guid : context->GetValue<GuidVector>("possible targets no los")->Get())
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsAlive() ||
            (unit->GetEntry() != 27983 && unit->GetEntry() != 27984 && unit->GetEntry() != 27985))
        {
            continue;
        }

        bool const los = bot->IsWithinLOSInMap(unit);
        float const dist = bot->GetExactDist(unit);
        ++adds;
        addsLos += los ? 1 : 0;
        if (nearest < 0.0f || dist < nearest)
        {
            nearest = dist;
            nearestLos = los;
        }
    }

    Spell* spell = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    if (!spell)
        spell = bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL);

    LOG_INFO("playerbots", "tribunal-ranged-probe app_ms={} bot={} attackers={} adds={} adds_los={} "
        "nearest={:.1f} nearest_los={} current={} current_dist={:.1f} current_los={} victim={} casting={} "
        "moving={} mgen={} pos={:.1f},{:.1f},{:.1f}",
        now, bot->GetName(), attackers.size(), adds, addsLos, nearest, nearestLos,
        current ? current->GetEntry() : 0, current ? bot->GetExactDist(current) : -1.0f,
        current ? bot->IsWithinLOSInMap(current) : false, bot->GetVictim() ? bot->GetVictim()->GetEntry() : 0,
        spell ? spell->m_spellInfo->Id : 0, bot->isMoving(),
        uint32(bot->GetMotionMaster()->GetCurrentMovementGeneratorType()),
        bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    return false;
}

bool TribunalSearingGazeTrigger::IsActive()
{
    // The trigger is summoned at the selected player's location and lasts 10s.
    // Only activate inside the observed hit radius; the action then moves clear.
    return bot->IsInCombat() && bot->FindNearestCreature(NPC_SEARING_GAZE_TRIGGER, 5.0f);
}
