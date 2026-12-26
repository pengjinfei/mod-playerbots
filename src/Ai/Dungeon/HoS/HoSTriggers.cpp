/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoSTriggers.h"

#include <algorithm>
#include <cmath>
#include <list>

#include "AiObjectContext.h"
#include "AreaDefines.h"
#include "Cell.h"
#include "CellImpl.h"
#include "Creature.h"
#include "DynamicObject.h"
#include "EnemyHealerTargetValue.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "HoSActions.h"
#include "MoveSpline.h"
#include "Playerbots.h"
#include "Spell.h"
#include "SpellMgr.h"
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

bool IsShatterPending(Player const* bot, Unit const* boss)
{
    // Ice Block can prevent petrification, but Shatter still explodes on the mage.
    Creature const* krystallus = boss ? boss->ToCreature() : nullptr;
    if (!krystallus || !krystallus->IsInCombat())
        return false;

    Spell const* cast = krystallus->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    return bot->HasAura(SPELL_GROUND_SLAM) || bot->HasAura(DEBUFF_GROUND_SLAM) ||
           krystallus->HasReactState(REACT_PASSIVE) ||
           (cast && (cast->GetSpellInfo()->Id == SPELL_KRYSTALLUS_SHATTER_N ||
                     cast->GetSpellInfo()->Id == SPELL_KRYSTALLUS_SHATTER_H));
}

bool KrystallusGroundSlamTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "krystallus");
    bool const active =
        boss && (IsShatterPending(bot, boss) || (boss->IsInCombat() && boss->GetVictim() != bot &&
                                                 (PlayerbotAI::IsRanged(bot) || PlayerbotAI::IsHeal(bot))));
    if (bot->getClass() == CLASS_SHAMAN && bot->GetMapId() == MAP_HALLS_OF_STONE &&
        sLog->ShouldLog("playerbots.krystallus", LOG_LEVEL_TRACE) && PlayerbotAI::IsRangedDps(bot) &&
        !PlayerbotAI::IsHeal(bot))
        TraceKrystallusSpreadTrigger(botAI, boss, active);

    return active;
}

std::vector<NextAction> KrystallusGroundSlamTrigger::getHandlers()
{
    if (IsShatterPending(bot, FindThreatTarget(bot, "krystallus")))
        return {NextAction("shatter spread", ACTION_RAID + 5)};

    // A ranged DPS shaman between targets can use the preparation tick before routine totems.
    if (bot->getClass() == CLASS_SHAMAN && PlayerbotAI::IsRangedDps(bot) && !PlayerbotAI::IsHeal(bot) &&
        !AI_VALUE(Unit*, "current target"))
        return {NextAction("shatter spread", ACTION_RAID - 4)};

    return {NextAction("shatter spread", ACTION_NORMAL + 1)};
}

bool KrystallusReachHealerTrigger::IsActive()
{
    if (bot->GetMapId() != MAP_HALLS_OF_STONE || !bot->IsAlive() || !bot->IsInCombat() || PlayerbotAI::IsHeal(bot) ||
        PlayerbotAI::IsTank(bot) || bot->GetHealthPct() >= 60.0f)
        return false;
    Unit* boss = FindThreatTarget(bot, "krystallus");
    if (!boss || !boss->IsInCombat() || IsShatterPending(bot, boss))
        return false;
    Unit* healer = KrystallusReachHealerAction::FindHealer(botAI);
    return healer && (!bot->IsWithinCombatRange(healer, botAI->GetRange("heal")) || !bot->IsWithinLOSInMap(healer));
}

bool KrystallusHealerReachTankTrigger::IsActive()
{
    if (bot->GetMapId() != MAP_HALLS_OF_STONE || !bot->IsAlive() || !bot->IsInCombat() || !PlayerbotAI::IsHeal(bot))
        return false;

    Unit* boss = FindThreatTarget(bot, "krystallus");
    Unit* tank = AI_VALUE(Unit*, "main tank");
    if (!boss || !boss->IsInCombat() || IsShatterPending(bot, boss) || !tank || tank == bot || !tank->IsAlive() ||
        !bot->IsInMap(tank))
        return false;

    return !bot->IsWithinCombatRange(tank, botAI->GetRange("heal")) || !bot->IsWithinLOSInMap(tank);
}

std::vector<HoSMaiden::Storm> HoSMaiden::Storms(Player* bot)
{
    constexpr uint32 SPELL_STORM_OF_GRIEF = 50752;
    constexpr uint32 SPELL_STORM_OF_GRIEF_H = 59772;
    constexpr float SCAN = 30.0f;
    std::list<WorldObject*> objects;
    Acore::AllWorldObjectsInRange check(bot, SCAN);
    Acore::WorldObjectListSearcher<Acore::AllWorldObjectsInRange> searcher(bot, objects, check,
                                                                          GRID_MAP_TYPE_MASK_DYNAMICOBJECT);
    Cell::VisitObjects(bot, searcher, SCAN);
    std::vector<Storm> storms;
    for (WorldObject* object : objects)
        if (DynamicObject* storm = object->ToDynObject())
            if (storm->GetSpellId() == SPELL_STORM_OF_GRIEF || storm->GetSpellId() == SPELL_STORM_OF_GRIEF_H)
                storms.push_back(
                    {storm->GetPositionX(), storm->GetPositionY(), storm->GetRadius(), storm->GetDuration()});
    return storms;
}

bool HoSMaiden::InStorm(std::vector<Storm> const& storms, float x, float y, float margin)
{
    for (Storm const& storm : storms)
        if (std::hypot(x - storm.x, y - storm.y) < storm.r + margin)
            return true;
    return false;
}

bool HoSMaiden::StormForShock(PlayerbotAI* botAI, Player* bot, float& x, float& y)
{
    constexpr float INSIDE = 2.0f;        // this far in from its edge
    constexpr int32 AHEAD_MS = 1000;      // there this long before the shock: one tick of the storm
    constexpr int32 LASTS_MS = 2000;      // and the storm still ticks after it
    if (bot->GetMapId() != MAP_HALLS_OF_STONE || !PlayerbotAI::IsTank(bot))
        return false;
    Unit* maiden = botAI->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    if (!maiden || !maiden->IsAlive() ||
        (maiden->GetEntry() != NPC_MAIDEN_OF_GRIEF && maiden->GetEntry() != NPC_MAIDEN_OF_GRIEF_H))
        return false;
    Spell* cast = maiden->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    if (!cast || (cast->GetSpellInfo()->Id != SPELL_SHOCK_OF_SORROW_N &&
                  cast->GetSpellInfo()->Id != SPELL_SHOCK_OF_SORROW_H))
        return false;
    int32 const left = cast->GetCastTimeRemaining();
    float best = -1.0f;
    for (Storm const& storm : Storms(bot))
    {
        float const away = std::hypot(bot->GetPositionX() - storm.x, bot->GetPositionY() - storm.y);
        float const walk = std::max(0.0f, away - (storm.r - INSIDE));
        if (storm.left < left + LASTS_MS || (best >= 0.0f && walk >= best))
            continue;
        best = walk;
        float const keep = away > 0.0f ? (away - walk) / away : 0.0f;
        x = storm.x + (bot->GetPositionX() - storm.x) * keep;
        y = storm.y + (bot->GetPositionY() - storm.y) * keep;
    }
    return best >= 0.0f && left <= int32(best / bot->GetSpeed(MOVE_RUN) * 1000.0f) + AHEAD_MS;
}

Unit* HoSMaiden::MeleeMaiden(PlayerbotAI* botAI, Player* bot)
{
    if (bot->GetMapId() != MAP_HALLS_OF_STONE || PlayerbotAI::IsTank(bot) || !PlayerbotAI::IsMelee(bot))
        return nullptr;
    Unit* target = botAI->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    if (!target || !target->IsAlive() ||
        (target->GetEntry() != NPC_MAIDEN_OF_GRIEF && target->GetEntry() != NPC_MAIDEN_OF_GRIEF_H))
        return nullptr;
    return target;
}

bool HoSMaiden::MeleeSpotOutOfStorm(Player* bot, Unit* maiden, std::vector<Storm> const& storms, float& x, float& y,
                                    float& z)
{
    constexpr float STORM_MARGIN = 1.5f;
    float const reach = maiden->GetCombatReach() + 1.0f;
    float best = -1.0f;
    for (int k = 0; k < 16; ++k)
    {
        float const angle = float(k) * float(M_PI) / 8.0f;
        float const px = maiden->GetPositionX() + reach * std::cos(angle);
        float const py = maiden->GetPositionY() + reach * std::sin(angle);
        if (InStorm(storms, px, py, STORM_MARGIN))
            continue;
        float const pz = bot->GetMap()->GetHeight(bot->GetPhaseMask(), px, py, bot->GetPositionZ() + 3.0f, true, 6.0f);
        if (pz <= INVALID_HEIGHT || std::fabs(pz - bot->GetPositionZ()) > 4.0f)
            continue;
        float const move = bot->GetExactDist2d(px, py);
        if (best < 0.0f || move < best)
        {
            best = move;
            x = px;
            y = py;
            z = pz;
        }
    }
    return best >= 0.0f;
}

struct ForkedLightning
{
    Unit* caster;
    int32 left;
};

// Forked Lightnings being cast at someone else than the bot: the caster keeps turning to its victim, who cannot step out.
// Not the spell's target: a cone needs none, so the core has removed it (Spell::InitExplicitTargets).
static std::vector<ForkedLightning> ForkedLightnings(Player* bot)
{
    std::vector<ForkedLightning> casts;
    PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
    if (!botAI)
        return casts;
    for (ObjectGuid const& guid : botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get())
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsAlive() || unit->GetEntry() != HoSTheurgist::NPC_DARK_RUNE_THEURGIST)
            continue;
        Spell* cast = unit->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (!cast || (cast->GetSpellInfo()->Id != 59152 && cast->GetSpellInfo()->Id != 53167))
            continue;
        if (unit->GetVictim() != bot)
            casts.push_back({ unit, cast->GetCastTimeRemaining() });
    }
    return casts;
}

int32 HoSTheurgist::ConeCastLeft(Player* bot, float x, float y, float marginDeg, float marginYards)
{
    // Within the caster's boundary radius (2 yd at least) the core hits all round (IsWithinBoundaryRadius).
    constexpr float ALL_ROUND = 2.5f;
    int32 left = -1;
    for (ForkedLightning const& cast : ForkedLightnings(bot))
    {
        float const distance = cast.caster->GetExactDist2d(x, y);
        if (distance > 30.0f + marginYards || (left >= 0 && cast.left >= left))
            continue;
        // Its facing: none of 523 hits was more than 30 degrees off it (axis.py, round 69).
        float const off = std::fabs(std::remainder(
            cast.caster->GetAngle(x, y) - cast.caster->GetOrientation(), 2.0f * float(M_PI)));
        if (distance <= ALL_ROUND || off <= (27.0f + marginDeg) * float(M_PI) / 180.0f)
            left = cast.left;
    }
    return left;
}

bool HoSTheurgist::Casting(Player* bot) { return !ForkedLightnings(bot).empty(); }

bool TheurgistConeTrigger::IsActive()
{
    // Not the tank: the cone is aimed at it.
    return bot->GetMapId() == MAP_HALLS_OF_STONE && bot->IsAlive() && !PlayerbotAI::IsTank(bot) &&
           HoSTheurgist::ConeCastLeft(bot, bot->GetPositionX(), bot->GetPositionY(), 3.0f, 2.0f) >= 0;
}

bool MaidenTankShockTrigger::IsActive()
{
    float x, y;
    return HoSMaiden::StormForShock(botAI, bot, x, y);
}

bool MaidenMeleeInStormTrigger::IsActive()
{
    if (!HoSMaiden::MeleeMaiden(botAI, bot))
        return false;
    return HoSMaiden::InStorm(HoSMaiden::Storms(bot), bot->GetPositionX(), bot->GetPositionY(), 0.5f);
}

bool MaidenSelfHealTrigger::IsActive()
{
    // Shock of Sorrow stuns the whole group for 10 s and breaks on damage; Pillar of Woe frees whoever it lands on,
    // and she turns on that one. A shaman she was on kept casting Lightning Bolts from 60% to dead while the
    // priest stood stunned (h11 realm 8): a player heals himself when his healer cannot.
    // A rogue opens Evasion as soon as she turns on him: one swing and a Storm of Grief tick took it from 58% to 8%
    // and the Evasion came too late (h15 realm 7).
    bool const rogue = bot->getClass() == CLASS_ROGUE;
    if (bot->GetMapId() != MAP_HALLS_OF_STONE || (bot->getClass() != CLASS_SHAMAN && !rogue) || !bot->IsAlive() ||
        PlayerbotAI::IsHeal(bot) || PlayerbotAI::IsTank(bot) || (!rogue && bot->GetHealthPct() >= 50.0f))
        return false;
    bool hit = false;
    for (Unit* attacker : bot->getAttackers())
        if (attacker->GetVictim() == bot &&
            (attacker->GetEntry() == NPC_MAIDEN_OF_GRIEF || attacker->GetEntry() == NPC_MAIDEN_OF_GRIEF_H))
            hit = true;
    if (!hit)
        return false;
    Unit* healer = KrystallusReachHealerAction::FindHealer(botAI);
    return !healer || healer->HasAura(SPELL_SHOCK_OF_SORROW_N) || healer->HasAura(SPELL_SHOCK_OF_SORROW_H);
}

bool SjonnirShieldedMelee(PlayerbotAI* botAI)
{
    // Players stop hitting him until it is purged; the rogue kept swinging and died to it three times in 24 runs
    // (h7, h10 realm 8, h12 realm 6: 19-26k of it in two seconds).
    Player* bot = botAI->GetBot();
    if (bot->GetMapId() != MAP_HALLS_OF_STONE || !bot->IsAlive() || PlayerbotAI::IsTank(bot) ||
        !PlayerbotAI::IsMelee(bot))
        return false;
    Unit* boss = FindThreatTarget(bot, "sjonnir the ironshaper");
    return boss && (boss->HasAura(SPELL_LIGHTNING_SHIELD_N) || boss->HasAura(SPELL_LIGHTNING_SHIELD_H));
}

bool SjonnirLightningShieldTrigger::IsActive()
{
    return SjonnirShieldedMelee(botAI) && bot->GetVictim();
}

bool IsSjonnirCastingRing(Unit const* boss)
{
    // Both channels trigger the same damage spell, including the shorter ring below 20% health.
    Spell const* channel = boss->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
    if (!channel)
        return false;

    uint32 const pulse = channel->GetSpellInfo()->Effects[EFFECT_0].TriggerSpell;
    return pulse == SPELL_LIGHTNING_RING_DAMAGE_N || pulse == SPELL_LIGHTNING_RING_DAMAGE_H;
}

bool SjonnirLightningRingTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "sjonnir the ironshaper");
    if (!boss) { return false; }

    return IsSjonnirCastingRing(boss);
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

bool TribunalRangedLosRegainTrigger::IsActive()
{
    // Walking to 8 yd of the tank (priority 64) beat stepping out of the Cleaves (26): a mage went back in between
    // two step-outs and died to one (h17 realm 4).
    // At its spot the room is in sight (an add out of sight in 21% of probes there, 44% elsewhere, h18-h22): what is
    // not is up the stairs, where nobody goes.
    float x, y;
    HoSTribunal::TribunalSpot(bot, x, y);
    return bot->GetExactDist2d(x, y) > HoSTribunal::RANGED_STEP_UP &&
           FindTribunalRangedLosRegainTarget(botAI) != nullptr &&
           HoSTribunal::CleavingAdds(bot, HoSTribunal::CLEAVE_EXPOSURE + 4.0f, true).empty();
}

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

bool HoSTribunal::InTribunalFight(Player* bot)
{
    constexpr uint32 TRIBUNAL_BOSS_INDEX = 2;
    InstanceScript const* instance = bot->GetInstanceScript();
    return bot->GetMapId() == MAP_HALLS_OF_STONE && bot->IsAlive() && bot->IsInCombat() && instance &&
           instance->GetBossState(TRIBUNAL_BOSS_INDEX) == IN_PROGRESS;
}

void HoSTribunal::TribunalSpot(Player* bot, float& x, float& y)
{
    float const dx = WAVE_SPAWN_X - ROOM_HOLD_X;
    float const dy = WAVE_SPAWN_Y - ROOM_HOLD_Y;
    float const length = std::hypot(dx, dy);
    bool const tank = PlayerbotAI::IsTank(bot);
    float const along = tank ? TANK_SPOT_ALONG : RANGED_SPOT_ALONG;
    x = ROOM_HOLD_X + along * dx / length;
    y = ROOM_HOLD_Y + along * dy / length;
    if (!tank)
    {
        float const angle = float(bot->GetGUID().GetCounter() % 5) * 2.0f * float(M_PI) / 5.0f;
        x += 4.0f * std::cos(angle);
        y += 4.0f * std::sin(angle);
    }
}

bool TribunalTankAnchorTrigger::IsActive()
{
    if (!PlayerbotAI::IsTank(bot) || !HoSTribunal::InTribunalFight(bot))
        return false;
    // Between waves, nothing on it, the tank waits at the stair's foot for the next.
    if (bot->getAttackers().empty())
    {
        float x, y;
        HoSTribunal::TribunalSpot(bot, x, y);
        return bot->GetExactDist2d(x, y) > HoSTribunal::TANK_SPOT_SLACK;
    }
    if (bot->GetExactDist2d(HoSTribunal::ROOM_HOLD_X, HoSTribunal::ROOM_HOLD_Y) <= HoSTribunal::TANK_LEASH)
        return false;
    // Only what follows: a stormcaller stays at its casting range and would have the tank walk to and fro.
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target || !target->IsAlive() || target->GetVictim() != bot)
        return false;
    uint32 const entry = target->GetEntry();
    return entry == 27983 || entry == HoSTribunal::NPC_CUSTODIAN;
}

bool TribunalRangedAnchorTrigger::IsActive()
{
    if (PlayerbotAI::IsTank(bot) || !HoSTribunal::InTribunalFight(bot))
        return false;
    if (!PlayerbotAI::IsMelee(bot))
    {
        float x, y;
        HoSTribunal::TribunalSpot(bot, x, y);
        // Not back while it shoots a stormcaller at the stair's top.
        Unit* target = AI_VALUE(Unit*, "current target");
        bool const steppedUp = !PlayerbotAI::IsHeal(bot) &&
                               HoSTribunal::StormcallerUpStairs(target, HoSTribunal::STAIRS_FOOT) &&
                               !HoSTribunal::StormcallerUpStairs(target, HoSTribunal::STAIRS_FOOT_RANGED);
        return bot->GetExactDist2d(x, y) >
               (steppedUp ? HoSTribunal::RANGED_STEP_UP : HoSTribunal::RANGED_SPOT_LEASH);
    }
    if (bot->GetExactDist2d(HoSTribunal::ROOM_HOLD_X, HoSTribunal::ROOM_HOLD_Y) <= HoSTribunal::RANGED_LEASH)
        return false;
    // A melee damage dealer comes back down when what it was on is a stormcaller up the stairs: the rogue stood 15 s
    // up there on one and a custodian of the next wave killed it, the tank 35 yd off (h18 realm 5).
    Unit* target = AI_VALUE(Unit*, "current target");
    return HoSTribunal::StormcallerUpStairs(target, HoSTribunal::StairsFootForDps(botAI, target));
}

namespace
{
bool NeedsPickup(PlayerbotAI* botAI, Unit* add)
{
    constexpr uint32 NPC_PROTECTOR = 27983;
    constexpr float PICKUP_RANGE = 12.0f;
    Player* tank = botAI->GetBot();
    return add && add->GetEntry() == NPC_PROTECTOR && add->IsAlive() && add->IsInCombat() && tank->IsInMap(add) &&
           tank->GetExactDist2d(add) <= PICKUP_RANGE &&
           (add->IsFullHealth() || add->GetVictim() != tank || botAI->IsThreatSlipping(add));
}
}  // namespace

float HoSTribunal::StairsFootForTank(PlayerbotAI* botAI)
{
    Player* tank = botAI->GetBot();
    if (tank->GetHealthPct() <= 50.0f)
        return STAIRS_FOOT;

    uint32 held = 0;
    if (InTribunalFight(tank))
        for (ObjectGuid const& guid : botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get())
        {
            Unit* add = botAI->GetUnit(guid);
            if (NeedsPickup(botAI, add))
                return STAIRS_FOOT;
            // Nor with two protectors on it: it goes up after the stormcaller, the anchor turns it back once a protector
            // is its target again, and they turn with it onto the rogue at their backs (three Cleaves in 50 ms, hos
            // wfull801). On the move with them the rogue takes 2.4 a 100 s, standing 0.9 (55 runs).
            if (add && add->GetEntry() == 27983 && add->IsAlive() && add->GetVictim() == tank && ++held >= 2)
                return STAIRS_FOOT;
        }

    return STAIRS_FOOT_TANK;
}

float HoSTribunal::StairsFootForDps(PlayerbotAI* botAI, Unit const* target)
{
    constexpr float WITH_TANK = 15.0f;
    constexpr float WITH_TANK_KEEP = 20.0f;  // once on it: the tank's own spot is 14-20 yd from the stair's top
    Player* bot = botAI->GetBot();
    if (PlayerbotAI::IsHeal(bot))
        return STAIRS_FOOT;
    if (!PlayerbotAI::IsMelee(bot))
        return STAIRS_FOOT_RANGED;
    Unit* tank = botAI->GetAiObjectContext()->GetValue<Unit*>("main tank")->Get();
    if (!target || !tank || !tank->IsAlive())
        return STAIRS_FOOT;
    float const withTank = bot->GetExactDist2d(target) <= 8.0f ? WITH_TANK_KEEP : WITH_TANK;
    return tank->GetExactDist2d(target) <= withTank ? STAIRS_FOOT_TANK : STAIRS_FOOT;
}

bool TribunalSwitchToProtectorTrigger::IsActive()
{
    // Normal tank assist waits for aggro on the caster. A new melee wave cannot wait for that.
    return PlayerbotAI::IsTank(bot) && HoSTribunal::InTribunalFight(bot) &&
           HoSTribunal::StormcallerUpStairs(AI_VALUE(Unit*, "current target"), HoSTribunal::STAIRS_FOOT) &&
           NeedsPickup(botAI, AI_VALUE(Unit*, "tank target"));
}

bool HoSTribunal::StormcallerUpStairs(Unit const* target, float foot)
{
    return target && target->GetEntry() == 27984 && target->IsAlive() &&
           target->GetExactDist2d(ROOM_HOLD_X, ROOM_HOLD_Y) > foot;
}

std::vector<Creature*> HoSTribunal::CleavingAdds(Player* bot, float range, bool onOthers)
{
    std::vector<Creature*> adds;
    for (uint32 entry : { 27983u, NPC_CUSTODIAN })
    {
        std::list<Creature*> found;
        bot->GetCreatureListWithEntryInGrid(found, entry, range);
        for (Creature* add : found)
            if (add->IsAlive() && add->IsInCombat() && (!onOthers || (add->GetVictim() && add->GetVictim() != bot)))
                adds.push_back(add);
    }
    return adds;
}

bool HoSTribunal::InCleaveChain(Creature const* add, float x, float y, float jump)
{
    Unit const* victim = add->GetVictim();
    if (add->GetEntry() != 27983 || !victim || victim->GetExactDist2d(x, y) > jump)
        return false;
    Position const at(x, y, add->GetPositionZ());
    return add->HasInArc(float(M_PI), &at);
}

bool TribunalRangedCleaveTrigger::IsActive()
{
    // Once the tank has taken a protector off them they stood on in its Cleave's front (88-107k a batch on the mage
    // and the shaman with the protector on the tank, h8-h11; the priest died to it in h13 realm 6).
    // A hurt healer heals first: stepping out at 36% the priest never cast and was chased down by the tank and the
    // protectors it held (h17 realm 4, the wipe's first death).
    if (PlayerbotAI::IsHeal(bot) && bot->GetHealthPct() < 60.0f)
        return false;
    if (PlayerbotAI::IsTank(bot) || PlayerbotAI::IsMelee(bot) || !HoSTribunal::InTribunalFight(bot))
        return false;
    for (Creature* add : HoSTribunal::CleavingAdds(bot, 25.0f, true))
        if (add->GetEntry() == 27983
                ? HoSTribunal::InCleaveChain(add, bot->GetPositionX(), bot->GetPositionY(),
                                             HoSTribunal::CLEAVE_JUMP_EXPOSED)
                : bot->GetExactDist2d(add) < HoSTribunal::CLEAVE_EXPOSURE)
            return true;
    return false;
}

bool HoSTribunal::DarkMatterLanding(Player* bot, G3D::Vector3& landing)
{
    constexpr uint32 TRIBUNAL_BOSS_INDEX = 2;
    InstanceScript const* instance = bot->GetInstanceScript();
    if (bot->GetMapId() != MAP_HALLS_OF_STONE || !instance ||
        instance->GetBossState(TRIBUNAL_BOSS_INDEX) != IN_PROGRESS)
        return false;
    Creature* orb = bot->FindNearestCreature(NPC_DARK_MATTER_TARGET, 80.0f);
    if (!orb || !orb->HasAura(SPELL_DARK_MATTER_VISUAL))
        return false;
    landing = orb->movespline->Finalized()
                  ? G3D::Vector3(orb->GetPositionX(), orb->GetPositionY(), orb->GetPositionZ())
                  : orb->movespline->FinalDestination();
    return true;
}

bool TribunalDarkMatterTrigger::IsActive()
{
    G3D::Vector3 landing;
    return HoSTribunal::DarkMatterLanding(bot, landing) &&
           bot->GetExactDist2d(landing.x, landing.y) <
               (PlayerbotAI::IsTank(bot) ? HoSTribunal::DARK_MATTER_TANK_CLEAR : HoSTribunal::DARK_MATTER_DANGER);
}

std::vector<Cleave> HoSTribunal::TribunalCleaves(Player* bot)
{
    return InTribunalFight(bot) ? GetCleaves(bot, { 27983 }) : std::vector<Cleave>();
}

bool HoSTribunal::LooseWave(PlayerbotAI* botAI)
{
    Player* bot = botAI->GetBot();
    Unit* tank = botAI->GetAiObjectContext()->GetValue<Unit*>("main tank")->Get();
    if (!tank || tank == bot || !tank->IsAlive() || !InTribunalFight(bot))
        return false;
    for (uint32 entry : { 27983u, NPC_CUSTODIAN })
    {
        std::list<Creature*> adds;
        tank->GetCreatureListWithEntryInGrid(adds, entry, LOCAL_SCAN_RANGE);
        for (Creature* add : adds)
            if (add->IsAlive() && add->IsInCombat() && add->GetThreatMgr().GetThreat(tank) < LOOSE_THREAT)
                return true;
    }
    return false;
}

bool TribunalLooseWaveChannelTrigger::IsActive()
{
    Spell* channel = bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
    return channel && channel->GetSpellInfo()->HasEffect(SPELL_EFFECT_PERSISTENT_AREA_AURA) &&
           HoSTribunal::LooseWave(botAI);
}

bool TribunalMeleeFrontTrigger::IsActive()
{
    return !PlayerbotAI::IsTank(bot) && PlayerbotAI::IsMelee(bot) && !PlayerbotAI::IsHeal(bot) &&
           MeleeMustReposition(bot, AI_VALUE(Unit*, "current target"), HoSTribunal::TribunalCleaves(bot));
}

Unit* HoSTribunal::StormcallerToInterrupt(PlayerbotAI* botAI, Player* bot, std::string& spell)
{
    if (bot->GetMapId() != MAP_HALLS_OF_STONE || PlayerbotAI::IsTank(bot))
        return nullptr;
    switch (bot->getClass())
    {
        case CLASS_SHAMAN: spell = "wind shear"; break;
        case CLASS_MAGE: spell = "counterspell"; break;
        case CLASS_ROGUE: spell = "kick"; break;
        default: return nullptr;
    }
    for (ObjectGuid const& guid : botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get())
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || unit->GetEntry() != 27984 || !unit->IsAlive())
            continue;
        Spell const* cast = unit->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (!cast || !IsBeingCast(cast) ||
            (cast->GetSpellInfo()->Id != 59863 && cast->GetSpellInfo()->Id != 12167))
            continue;
        // Bolts on the tank are what it is there for.
        Player* victim = cast->m_targets.GetUnitTarget() ? cast->m_targets.GetUnitTarget()->ToPlayer() : nullptr;
        if (!victim || PlayerbotAI::IsTank(victim))
            continue;
        // In its reach only: a rogue on the far side of the room tried to kick 1913 times a batch and failed (h34).
        SpellInfo const* interrupt = sSpellMgr->GetSpellInfo(
            botAI->GetAiObjectContext()->GetValue<uint32>("spell id", spell)->Get());
        if (!interrupt || !bot->IsWithinCombatRange(unit, interrupt->GetMaxRange(false, bot)))
            continue;
        if (bot->IsWithinLOSInMap(unit) && botAI->CanCastSpell(spell, unit))
            return unit;
    }
    return nullptr;
}

bool TribunalInterruptStormcallerTrigger::IsActive()
{
    std::string spell;
    return HoSTribunal::StormcallerToInterrupt(botAI, bot, spell) != nullptr;
}

bool HoSConstruct::InShortCircuit(PlayerbotAI* botAI, float x, float y, float clear)
{
    for (ObjectGuid const& guid : botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get())
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || unit->GetEntry() != 27971 || !unit->IsAlive())
            continue;
        Spell const* cast = unit->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (cast && (cast->GetSpellInfo()->Id == 61513 || cast->GetSpellInfo()->Id == 51832) &&
            unit->GetExactDist2d(x, y) < clear)
            return true;
    }
    return false;
}

bool ConstructShortCircuitTrigger::IsActive()
{
    return bot->GetMapId() == MAP_HALLS_OF_STONE && bot->IsAlive() && !PlayerbotAI::IsTank(bot) &&
           HoSConstruct::InShortCircuit(botAI, bot->GetPositionX(), bot->GetPositionY(), 11.0f);
}

bool TribunalSearingGazeTrigger::IsActive()
{
    // The trigger is summoned at the selected player's location and lasts 10s.
    // Only activate inside the observed hit radius; the action then moves clear.
    return bot->IsInCombat() && bot->FindNearestCreature(NPC_SEARING_GAZE_TRIGGER, 5.0f);
}
