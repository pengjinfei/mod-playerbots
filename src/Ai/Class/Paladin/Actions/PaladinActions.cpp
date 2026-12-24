/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "PaladinActions.h"

#include <algorithm>
#include <optional>
#include <string_view>

#include "AiFactory.h"
#include "Creature.h"
#include "Event.h"
#include "GenericBuffUtils.h"
#include "Log.h"
#include "MoveSpline.h"
#include "PaladinHelper.h"
#include "Pet.h"
#include "Playerbots.h"
#include "RtiTargetValue.h"
#include "ServerFacade.h"
#include "SharedDefines.h"
#include "Spell.h"
#include "SpellMgr.h"
#include "Strategy.h"
#include "TargetValue.h"
#include "Timer.h"

bool CastConsecrationAction::isUseful()
{
    if (!CastSpellAction::isUseful())
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(AI_VALUE2(uint32, "spell id", spell));
    if (!spellInfo)
        return false;
    float const radius = spellInfo->Effects[EFFECT_0].CalcRadius(bot);
    if (radius <= 0.0f)
        return false;

    Unit* currentTarget = AI_VALUE(Unit*, "current target");
    auto const canHit = [this, radius, currentTarget](Unit* enemy)
    {
        return enemy && enemy->IsAlive() && bot->IsInMap(enemy) && bot->InSamePhase(enemy) &&
               (enemy == currentTarget || enemy->IsInCombat()) && bot->GetExactDist(enemy) <= radius &&
               bot->IsValidAttackTarget(enemy) && bot->IsWithinLOSInMap(enemy) && CanStartAttack(enemy);
    };
    auto const finish = [this, radius, currentTarget](Unit const* enemy)
    {
        if (ai::paladin::IsTribunalTauntTraceEnabled(bot))
            LOG_TRACE("playerbots.tribunaltaunt",
                      "tribunal-consecration-range app_ms={} instance={} paladin={} useful={} radius={:.3f} "
                      "enemy={} current={} target_value=\"{}\"",
                      getMSTime(), bot->GetInstanceId(), bot->GetGUID().ToString(), enemy != nullptr, radius,
                      enemy ? enemy->GetGUID().ToString() : "none",
                      currentTarget ? currentTarget->GetGUID().ToString() : "none", GetTargetName());
        return enemy != nullptr;
    };

    if (canHit(currentTarget))
        return finish(currentTarget);
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
        if (Unit* enemy = botAI->GetUnit(guid); canHit(enemy))
            return finish(enemy);
    return finish(nullptr);
}

CastHolyShieldAction::CastHolyShieldAction(PlayerbotAI* botAI)
    : CastBuffSpellAction(botAI, "holy shield", false, ai::paladin::HOLY_SHIELD_REFRESH_MS)
{
}

bool CastSealSpellAction::isUseful()
{
    return AI_VALUE2(bool, "combat", "self target");
}

Value<Unit*>* CastTurnUndeadAction::GetTargetValue()
{
    return context->GetValue<Unit*>("cc target", getName());
}

Unit* CastHandOfFreedomOnPartyAction::GetTarget()
{
    bool const selfImpaired = botAI->IsMovementImpaired(bot);
    bool const hasSelfHand =
        selfImpaired && ai::paladin::HasAnyPaladinHandFromCaster(bot, bot);

    if (!bot->GetGroup())
    {
        if (selfImpaired && !hasSelfHand)
            return bot;

        return nullptr;
    }

    if (selfImpaired && !hasSelfHand)
        return bot;

    return CastBuffSpellAction::GetTarget();
}

Value<Unit*>* CastHandOfFreedomOnPartyAction::GetTargetValue()
{
    return context->GetValue<Unit*>("party member snared target");
}

bool CastHandOfFreedomOnPartyAction::isUseful()
{
    Unit* target = GetTarget();
    if (!target)
        return false;

    return CastBuffSpellAction::isUseful() &&
           !ai::paladin::HasAnyPaladinHandFromCaster(target, bot);
}

// With its target out of reach the tank still has the global cooldown for what stands at its feet: two protectors just
// taunted off the priest went unhit for 3.5 s while the tank walked to a golem on the mage, his next heal took them
// back and they killed him (Halls of Stone, lpass771 realm 8). The one it holds by the least threat first.
Unit* CastHammerOfTheRighteousAction::GetTarget()
{
    Unit* target = CastMeleeSpellAction::GetTarget();
    if (!target || bot->IsWithinMeleeRange(target))
        return target;

    // The crowd control multiplier lets a spell's own target through, so a controlled add is skipped here.
    GuidSet const exclusions = GatherStrategyTargetExclusions(botAI, TargetValueExclusionType::TankTarget);
    Unit* weakest = nullptr;
    float least = 0.0f;
    for (ObjectGuid const guid : AI_VALUE(GuidVector, "attackers"))
    {
        Unit* add = botAI->GetUnit(guid);
        if (!add || !add->IsAlive() || add->GetVictim() != bot || !add->CanHaveThreatList() ||
            !bot->IsWithinMeleeRange(add) || exclusions.contains(guid) || TrashCcIncapacitated(add, bot))
            continue;
        float const threat = add->GetThreatMgr().GetThreat(bot);
        if (!weakest || threat < least)
        {
            weakest = add;
            least = threat;
        }
    }
    return weakest ? weakest : target;
}

bool CastHammerOfTheRighteousAction::Execute(Event event)
{
    Unit* target = GetTarget();
    bool const cast = CastMeleeSpellAction::Execute(event);
    if (cast && target && target != CastMeleeSpellAction::GetTarget())
        LOG_DEBUG("playerbots", "paladin-hammer-held bot={} add={} entry={}", bot->GetName(),
                  target->GetGUID().GetCounter(), target->GetEntry());
    return cast;
}

Unit* CastRighteousDefenseAction::GetTarget()
{
    Unit* current_target = AI_VALUE(Unit*, "current target");
    if (!current_target)
        return nullptr;

    return current_target->GetVictim();
}

namespace
{
    // 正义防御 31789 的施法距离
    constexpr float RIGHTEOUS_DEFENSE_RANGE = 30.0f;
    constexpr uint32 NPC_TRIBUNAL_PROTECTOR = 27983;
    constexpr uint32 SPELL_RIGHTEOUS_DEFENSE = 31789;
    constexpr uint32 SPELL_RIGHTEOUS_DEFENSE_EFFECT = 31790;
    constexpr uint32 SPELL_HAND_OF_RECKONING = 62124;
    constexpr uint32 TRIBUNAL_PICKUP_LOOKAHEAD_MS = 500;
    // Edge to edge: a runner covers it in under a second, less than two decisions of the tank.
    constexpr float RUNNING_PAST_REACH = 5.0f;
    constexpr uint32 RUNNING_PAST_COUNT = 2;

    std::optional<Position> PositionAfter(Unit const* unit, int32 windowMs)
    {
        Movement::MoveSpline const& spline = *unit->movespline;
        if (unit->GetTransGUID())
            return std::nullopt;
        if (spline.Finalized())
            return unit->isMoving() ? std::nullopt : std::optional{unit->GetPosition()};
        if (!spline.Initialized() || spline.onTransport || spline.isCyclic() || spline.isFalling() ||
            unit->HasUnitState(UNIT_STATE_NOT_MOVE))
            return std::nullopt;

        Movement::MoveSpline projected = spline;
        projected.updateState(std::min(windowMs, spline.timeElapsed()));
        Movement::Location const point = projected.ComputePosition();
        return Position(point.x, point.y, point.z);
    }

    bool CanTauntApproachingProtector(Player* bot, Unit* guard, Unit* victim, int32 windowMs)
    {
        if (guard->GetEntry() != NPC_TRIBUNAL_PROTECTOR || !guard->isAttackReady() ||
            !guard->HasUnitState(UNIT_STATE_CHASE_MOVE) || guard->movespline->Finalized() ||
            ServerFacade::instance().GetChaseTarget(guard) != victim || !guard->IsInMap(victim) ||
            !guard->InSamePhase(victim) || guard->HasAura(SPELL_RIGHTEOUS_DEFENSE_EFFECT) ||
            guard->HasAura(SPELL_HAND_OF_RECKONING))
            return false;

        auto const guardNext = PositionAfter(guard, windowMs);
        auto const victimNext = PositionAfter(victim, windowMs);
        if (!guardNext || !victimNext)
            return false;

        // shortcut: project the active paths for one decision without predicting replans or movement leeway.
        float const nextDistance = guardNext->GetExactDist(*victimNext);
        if (nextDistance >= guard->GetMeleeRange(victim) || nextDistance >= guard->GetExactDist(victim))
            return false;

        auto const& attackers = victim->getAttackers();
        return attackers.contains(guard) && bot->IsValidAttackTarget(guard) &&
               std::count_if(attackers.begin(), attackers.end(),
                             [bot](Unit const* attacker) { return bot->IsValidAttackTarget(attacker); }) <= 3;
    }

    // Beside the tank on its way to a teammate, whatever else is on that teammate: the taunt takes three at random.
    bool IsRunningPast(Player* bot, Unit* attacker, Unit* victim)
    {
        if (!attacker->HasUnitState(UNIT_STATE_CHASE_MOVE) ||
            ServerFacade::instance().GetChaseTarget(attacker) != victim ||
            bot->GetDistance(attacker) > RUNNING_PAST_REACH || !bot->IsWithinLOSInMap(attacker))
            return false;

        return victim->getAttackers().contains(attacker) && bot->IsValidAttackTarget(attacker);
    }

    class RighteousDefenseProbe : public Spell
    {
    public:
        using Spell::Spell;

        SpellCastResult Check(Unit* victim)
        {
            SpellCastTargets targets;
            targets.SetUnitTarget(victim);
            InitExplicitTargets(targets);
            if (m_targets.GetUnitTarget() != victim)
                return SPELL_FAILED_BAD_TARGETS;

            // Run the real validation without prepare(), which schedules and may execute the cast.
            LoadScripts();
            m_powerCost = GetSpellInfo()->CalcPowerCost(GetCaster(), GetSpellSchoolMask(), this);
            return CheckCast(true);
        }
    };

    void TraceRighteousDefensePrehit(Player* bot, Creature* guard, Unit* victim, uint32 traceTime)
    {
        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(SPELL_RIGHTEOUS_DEFENSE);
        if (!spellInfo || bot->m_spellModTakingSpell)
            return;

        auto const& attackers = victim->getAttackers();
        auto const canTaunt = [bot](Unit const* attacker) { return bot->IsValidAttackTarget(attacker); };
        RighteousDefenseProbe probe(bot, spellInfo, TRIGGERED_NONE);
        SpellCastResult const result = probe.Check(victim);
        LOG_TRACE("playerbots.tribunaltaunt",
                  "tribunal-rd-prehit app_ms={} instance={} tank={} guard={} victim={} "
                  "center_dist={:.3f} melee_limit={:.3f} swing_ms={} strict_result={} known={} "
                  "lost_control={} channeling={} cd_ms={} gcd_ms={} effect_candidate={} effect_pool={}",
                  traceTime, bot->GetInstanceId(), bot->GetGUID().GetCounter(), guard->GetGUID().GetCounter(),
                  victim->GetGUID().GetCounter(), guard->GetExactDist(victim),
                  guard->GetMeleeRange(victim) + guard->GetLeewayBonusRange(victim), guard->getAttackTimer(BASE_ATTACK),
                  static_cast<uint32>(result), bot->HasSpell(SPELL_RIGHTEOUS_DEFENSE),
                  bot->HasUnitState(UNIT_STATE_LOST_CONTROL), bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL) != nullptr,
                  bot->GetSpellHistory()->GetRemainingCooldown(SPELL_RIGHTEOUS_DEFENSE),
                  (spellInfo ? bot->GetSpellHistory()->GetRemainingGlobalCooldown(spellInfo) : 0),
                  attackers.contains(guard) && canTaunt(guard),
                  std::count_if(attackers.begin(), attackers.end(), canTaunt));
    }
}

bool ai::paladin::IsTribunalTauntTraceEnabled(Player* bot)
{
    return bot->GetMapId() == 599 && bot->IsInCombat() &&
           sLog->ShouldLog("playerbots.tribunaltaunt", LOG_LEVEL_TRACE) && PlayerbotAI::IsTank(bot);
}

void ai::paladin::TraceTribunalTauntCast(Player* bot, Unit* target, uint32 spellId, bool possible, uint32 traceTime)
{
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
    LOG_TRACE("playerbots.tribunaltaunt",
              "tribunal-taunt-cast app_ms={} instance={} tank={} spell={} target={} possible={} "
              "cd_ms={} gcd_ms={} hor_cd_ms={} hor_gcd_ms={}",
              traceTime, bot->GetInstanceId(), bot->GetGUID().GetCounter(), spellId,
              target ? target->GetGUID().GetCounter() : 0, possible, bot->GetSpellHistory()->GetRemainingCooldown(spellId),
              spellInfo ? bot->GetSpellHistory()->GetRemainingGlobalCooldown(spellInfo) : 0,
              bot->GetSpellHistory()->GetRemainingCooldown(SPELL_HAND_OF_RECKONING),
              bot->GetSpellHistory()->GetRemainingGlobalCooldown(sSpellMgr->GetSpellInfo(SPELL_HAND_OF_RECKONING)));
}

bool CastHandOfReckoningAction::isUseful()
{
    Unit* target = GetTarget();
    return target && (target->GetVictim() != bot || botAI->IsThreatSlipping(target)) && CastSpellAction::isUseful();
}

bool CastHandOfReckoningAction::isPossible()
{
    bool const possible = CastSpellAction::isPossible();
    if (ai::paladin::IsTribunalTauntTraceEnabled(bot))
        if (Unit* target = GetTarget(); target && target->GetEntry() == NPC_TRIBUNAL_PROTECTOR)
            ai::paladin::TraceTribunalTauntCast(bot, target, SPELL_HAND_OF_RECKONING, possible, getMSTime());

    return possible;
}

Unit* ai::paladin::SelectMeleeAggroedPartyMember(PlayerbotAI* botAI, uint32 traceTime)
{
    Player* bot = botAI->GetBot();
    if (!bot || !bot->IsInCombat())
        return nullptr;

    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;

    AiObjectContext* context = botAI->GetAiObjectContext();
    Unit* currentTarget = AI_VALUE(Unit*, "current target");

    std::unordered_map<Unit*, uint32> pressure;
    int32 earlyWindowMs = 0;
    bool runningPast = false;

    auto const reject = [&](Unit* attacker, Unit* victim) -> char const*
    {
        if (!attacker || !attacker->IsAlive())
            return "unavailable";

        // 当前目标掉仇恨由 "lose aggro" → 制裁之手 那条路管，这里不重复占冷却
        // Only while Hand of Reckoning can answer: on its 8 s cooldown nobody took a Deep Crawler, the tank's own
        // target, off the mage for 5 s while Righteous Defense went to the full-health shaman (Ahn'kahet,
        // heroic-unified r1 realm 6, mage dead at 182 s).
        if (attacker == currentTarget && !runningPast &&
            !bot->GetSpellHistory()->HasCooldown(SPELL_HAND_OF_RECKONING))
            return "current_target";

        if (!victim || victim == bot || !victim->IsAlive())
            return "no_living_teammate";

        Player* member = victim->ToPlayer();
        if (!member || !group->IsMember(member->GetGUID()))
            return "outside_group";

        // 另一个坦克挨打是分工，不是需要救的队友：天启四骑士副坦每 8 秒嘲讽里文戴尔，主坦防骑约 1 秒后
        // 就对副坦放正义防御把他拽回来（run 1730 连续 5 次），全团因此一起吃两个前排的印记。
        if (PlayerbotAI::IsTank(member))
            return "other_tank";

        if (!attacker->IsWithinMeleeRange(victim) && !(runningPast && IsRunningPast(bot, attacker, victim)) &&
            (!earlyWindowMs || !CanTauntApproachingProtector(bot, attacker, victim, earlyWindowMs)))
            return "outside_melee";

        if (!bot->IsWithinDistInMap(member, RIGHTEOUS_DEFENSE_RANGE))
            return "teammate_range";
        if (!bot->IsWithinLOSInMap(member))
            return "teammate_los";

        return nullptr;
    };

    GuidVector const attackers = AI_VALUE(GuidVector, "attackers");
    GuidVector candidates = attackers;
    // A new Tribunal protector wave picks a teammate before it reaches the tank's attackers list: three of them took
    // the shaman's 16k in two swings while listed as not attacking, Righteous Defense ready (run 2514).
    if (bot->GetMapId() == 599 && PlayerbotAI::IsTank(bot))
    {
        std::list<Creature*> guards;
        bot->GetCreatureListWithEntryInGrid(guards, NPC_TRIBUNAL_PROTECTOR, RIGHTEOUS_DEFENSE_RANGE + 10.0f);
        for (Creature* guard : guards)
            if (guard->IsAlive() && guard->IsInCombat() &&
                std::find(candidates.begin(), candidates.end(), guard->GetGUID()) == candidates.end())
                candidates.push_back(guard->GetGUID());
    }
    auto const countPressure = [&]
    {
        for (ObjectGuid const& guid : candidates)
        {
            Unit* attacker = botAI->GetUnit(guid);
            Unit* victim = attacker ? attacker->GetVictim() : nullptr;
            if (!reject(attacker, victim))
                ++pressure[victim];
        }
    };
    countPressure();
    // Nobody is being hit yet, but a pack is running past the tank at a teammate: taken as it passes, as a player does.
    // Waiting for the first hit let Tribunal's protectors charge from beside the paladin onto the priest, both taunts
    // ready (hcamp61 realm 3, the priest dead 5 s later); in 146 such moments of 42 runs 81 went on to hurt someone.
    if (pressure.empty() && PlayerbotAI::IsTank(bot))
    {
        runningPast = true;
        countPressure();
        std::erase_if(pressure, [](auto const& entry) { return entry.second < RUNNING_PAST_COUNT; });
        runningPast = !pressure.empty();
    }
    if (pressure.empty() && !candidates.empty() && bot->GetMapId() == 599 && PlayerbotAI::IsTank(bot))
    {
        earlyWindowMs = static_cast<int32>(std::min(botAI->GetReactDelay(), TRIBUNAL_PICKUP_LOOKAHEAD_MS));
        if (earlyWindowMs)
            countPressure();
    }

    Unit* best = nullptr;
    uint32 bestCount = 0;
    for (auto const& itr : pressure)
    {
        Unit* member = itr.first;
        uint32 count = itr.second;
        if (count > bestCount || (count == bestCount && best && member->GetHealthPct() < best->GetHealthPct()))
        {
            best = member;
            bestCount = count;
        }
    }

    if (traceTime)
    {
        std::list<Creature*> guards;
        bot->GetCreatureListWithEntryInGrid(guards, NPC_TRIBUNAL_PROTECTOR, sPlayerbotAIConfig.SightDistance);
        for (Creature* guard : guards)
        {
            Unit* victim = guard->GetVictim();
            if (!guard->IsAlive() || !victim || !group->IsMember(victim->GetGUID()))
                continue;

            bool const listed = std::find(attackers.begin(), attackers.end(), guard->GetGUID()) != attackers.end();
            char const* reason = reject(guard, victim);
            bool const early = !reason && !guard->IsWithinMeleeRange(victim);
            auto const votes = pressure.find(victim);
            LOG_TRACE("playerbots.tribunaltaunt",
                      "tribunal-taunt-candidate app_ms={} instance={} tank={} guard={} victim={} current={} "
                      "listed={} gate={} pressure={} hp_pct={:.1f} chosen={} chosen_pressure={} chosen_hp_pct={:.1f} "
                      "guard_dist={:.2f} guard_los={} victim_dist={:.2f} victim_los={} rd_aura={} hor_aura={} early={} running_past={}",
                      traceTime, bot->GetInstanceId(), bot->GetGUID().GetCounter(), guard->GetGUID().GetCounter(),
                      victim->GetGUID().GetCounter(), currentTarget ? currentTarget->GetGUID().GetCounter() : 0, listed,
                      reason ? reason : "eligible", votes == pressure.end() ? 0 : votes->second, victim->GetHealthPct(),
                      best ? best->GetGUID().GetCounter() : 0, bestCount, best ? best->GetHealthPct() : 0.0f,
                      bot->GetDistance(guard), bot->IsWithinLOSInMap(guard), bot->GetDistance(victim),
                      bot->IsWithinLOSInMap(victim), guard->HasAura(SPELL_RIGHTEOUS_DEFENSE_EFFECT, bot->GetGUID()),
                      guard->HasAura(SPELL_HAND_OF_RECKONING, bot->GetGUID()), early, runningPast);
            if (early || (reason && std::string_view(reason) == "outside_melee"))
                TraceRighteousDefensePrehit(bot, guard, victim, traceTime);
        }
    }

    return best;
}

Unit* CastRighteousDefenseOnPartyAction::GetTarget()
{
    return ai::paladin::SelectMeleeAggroedPartyMember(botAI);
}

bool CastRighteousDefenseOnPartyAction::isUseful()
{
    return GetTarget() && CastSpellAction::isUseful();
}

bool CastDivineSacrificeAction::isUseful()
{
    return GetTarget() && (GetTarget() != nullptr) && CastSpellAction::isUseful() &&
           !botAI->HasAura("divine guardian", GetTarget(), false, false, -1, true);
}

bool CastCancelDivineSacrificeAction::Execute(Event /*event*/)
{
    botAI->RemoveAura("divine sacrifice");
    return true;
}

bool CastCancelDivineSacrificeAction::isUseful()
{
    return botAI->HasAura("divine sacrifice", GetTarget(), false, true, -1, true);
}

// Creatures skip a target immune to their damage, so a tank's bubble hands everything it holds to the next on the threat
// list: on heroic Pit of Saron each of the four second-ambush deaths in 80 runs came within 15 s of the tank's Divine
// Shield, the Fallen Warriors leaving him all at once for a 17k-health caster (pos_tland2 r2, pos_forced r3, pos_brand
// r7, pos_icyesc r5). A tank with someone alive beside him takes the alternative, Divine Protection.
bool CastDivineShieldAction::isPossible()
{
    if (botAI->IsTank(bot))
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->GetSource();
                if (member && member != bot && member->IsAlive() && member->IsInWorld() && member->GetMap() == bot->GetMap())
                    return false;
            }
    return CastBuffSpellAction::isPossible();
}
