/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "AKActions.h"
#include "AKTriggers.h"
#include "MgTShared.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"

#include <algorithm>
#include <cmath>

bool AttackNadoxGuardianAction::Execute(Event /*event*/)
{
    Unit* target = FindThreatTarget(bot, "ahn'kahar guardian");
    if (!target || AI_VALUE(Unit*, "current target") == target)
    {
        return false;
    }
    return Attack(target);
}

bool AttackJedogaVolunteerAction::Execute(Event /*event*/)
{
    Unit* target = nullptr;
    GuidVector targets = AI_VALUE(GuidVector, "possible targets no los");

    for (auto i = targets.begin(); i != targets.end(); ++i)
    {
        Unit* unit = botAI->GetUnit(*i);
        if (unit && unit->GetEntry() == NPC_TWILIGHT_VOLUNTEER)
        {
            target = unit;
            break;
        }
    }

    if (!target || AI_VALUE(Unit*, "current target") == target)
    {
        return false;
    }
    return Attack(target);
}

// The casters first, as players kill them: Jedoga herself hits far less than ten of them casting Fireball.
bool AttackTaldaramEmbracingAction::Execute(Event /*event*/)
{
    Unit* taldaram = TaldaramEmbracing(bot);
    if (!taldaram)
        return false;
    // Out of sight walk to him, without him as the target: that is dropped the next tick and leaves the fight. The
    // others 43 yd off round his platform, the priest was drained to death (hfull871 realm 7). The last yards straight,
    // the platform is a game object the navmesh does not have.
    if (!bot->IsWithinLOSInMap(taldaram))
    {
        float const x = taldaram->GetPositionX(), y = taldaram->GetPositionY(), z = taldaram->GetPositionZ();
        if (MoveTo(taldaram->GetMapId(), x, y, z, false, false, false, false, MovementPriority::MOVEMENT_COMBAT))
            return true;
        if (!botAI->CanMove() || !bot->movespline->Finalized() || bot->GetDistance(taldaram) > TALDARAM_STEP_RANGE)
            return false;
        bot->GetMotionMaster()->MovePoint(0, x, y, z, FORCED_MOVEMENT_NONE, 0.0f, 0.0f, false, true);
        return true;
    }
    // Casters stop here; what is left of the way is the reach action's, which gives way to a cast.
    if (bot->isMoving() && PlayerbotAI::IsRanged(bot))
    {
        bot->GetMotionMaster()->Clear();
        bot->StopMoving();
        AI_VALUE(LastMovement&, "last movement").clear();
    }
    // Him as the target whether or not the attack starts this tick: refused as already fought, the trigger fired 28
    // times for one bot and none switched (run 2068).
    context->GetValue<Unit*>("current target")->Set(taldaram);
    Attack(taldaram);
    return true;
}

bool AttackJedogaWorshipperAction::Execute(Event /*event*/)
{
    Unit* worshipper = NearestJedogaWorshipper(bot);
    if (!worshipper || AI_VALUE(Unit*, "current target") == worshipper)
        return false;
    return Attack(worshipper);
}

// Out of the flame spheres' way, as players do: to the side none of them walks to, until they are gone.
bool AvoidFlameSphereAction::Execute(Event /*event*/)
{
    float x, y, z;
    if (!FlameSphereSafePoint(bot, x, y, z))
        return false;
    // A straight step on Taldaram's platform: it is a game object the navmesh does not have, and every path search
    // to the safe side failed there (run 1977).
    Creature* taldaram = bot->FindNearestCreature(NPC_TALDARAM_OK, TALDARAM_SPHERE_SIGHT);
    Unit* victim = taldaram ? taldaram->GetVictim() : nullptr;
    LOG_DEBUG("playerbots", "flame-sphere bot={} from=({:.1f},{:.1f}) to=({:.1f},{:.1f}) victim={} los={}",
              bot->GetName(), bot->GetPositionX(), bot->GetPositionY(), x, y, victim ? victim->GetName() : "-",
              bot->IsWithinLOS(x, y, z + 2.0f));
    bot->GetMotionMaster()->MovePoint(0, x, y, z, FORCED_MOVEMENT_NONE, 0.0f, 0.0f, false, true);
    // In place of the walk it cut off. Left on record, that one held off the next for its 5 s: a mage called back out
    // of a follow by a sphere had 40 follows refused and stood 43 yd off the group when Taldaram came to drain it.
    float const delay = std::min(IN_MILLISECONDS * MoveDelay(bot->GetExactDist2d(x, y)),
                                 static_cast<float>(sPlayerbotAIConfig.MaxWaitForMove));
    RecordLastMovement(bot->GetMapId(), x, y, z, delay, MovementPriority::MOVEMENT_NORMAL);
    return true;
}

// Straight out of an area cast's reach, or along the wall when a wall is in the way. Moving off the Forgotten One's
// target instead (its victim, the tank) left the priest 3 yd inside two crashes aimed at her (ak-run-2026-12-13 a1
// realm4: 8.9k + 10.5k, dead); the rogue stood 3 yd off Jedoga through her Cyclone Strike, 21.7k (a1 realm5, dead).
bool AkDodgeAreaCastAction::Execute(Event /*event*/)
{
    Position centre;
    float clear;
    if (!AkAreaCastToDodge(bot, botAI, centre, clear))
        return false;
    float const away = bot->GetExactDist2d(centre.GetPositionX(), centre.GetPositionY()) > 0.1f
                           ? centre.GetAbsoluteAngle(bot->GetPositionX(), bot->GetPositionY())
                           : bot->GetOrientation();
    for (float const turn : {0.0f, float(M_PI) / 4, -float(M_PI) / 4, float(M_PI) / 2, -float(M_PI) / 2})
    {
        float x = centre.GetPositionX() + std::cos(away + turn) * (clear + 1.0f);
        float y = centre.GetPositionY() + std::sin(away + turn) * (clear + 1.0f);
        float z = bot->GetPositionZ();
        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                            bot->GetPositionZ(), x, y, z) ||
            centre.GetExactDist2d(x, y) < clear)
            continue;
        LOG_DEBUG("playerbots", "ak-dodge bot={} from=({:.1f},{:.1f}) centre=({:.1f},{:.1f}) to=({:.1f},{:.1f})",
                  bot->GetName(), bot->GetPositionX(), bot->GetPositionY(), centre.GetPositionX(),
                  centre.GetPositionY(), x, y);
        return MoveTo(bot->GetMapId(), x, y, z, false, false, false, false, MovementPriority::MOVEMENT_FORCED);
    }
    return false;
}

bool TwilightBackToHoldAction::Execute(Event /*event*/)
{
    LOG_DEBUG("playerbots", "ak-darkcaster-standoff bot={} from=({:.1f},{:.1f}) back to the hold", bot->GetName(),
              bot->GetPositionX(), bot->GetPositionY());
    return MoveTo(bot->GetMapId(), TWILIGHT_HOLD_X, TWILIGHT_HOLD_Y, TWILIGHT_HOLD_Z, false, false, false, false,
                  MovementPriority::MOVEMENT_COMBAT);
}

bool AvoidShadowCrashAction::Execute(Event /*event*/)
{
    // Dodging the crashes themselves is "ak dodge area cast". Ranged members passively spread, to avoid AoE overlap.
    if (!FindThreatTarget(bot, "forgotten one")) { return false; }

    float radius = 10.0f;
    float targetDist = radius + 2.0f;

    if (PlayerbotAI::IsMelee(bot)) { return false; }

    // Off the Forgotten Ones first. Shadow Nova is 10 yd round the caster, Psychic Scream 8 yd, and the ranged members
    // wait where the tank brings the pull: 134 novas and 39 fears on them in 44 runs; feared, the priest ran back
    // under a crash she had stepped out of (heroic-unified lh0 realm 3, dead).
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
    {
        Unit* unit = botAI->GetUnit(guid);
        if (unit && unit->GetEntry() == NPC_FORGOTTEN_ONE && unit->IsAlive() && bot->GetExactDist2d(unit) < 13.0f &&
            MoveAway(unit, 14.0f - bot->GetExactDist2d(unit)))
            return true;
    }

    GuidVector members = AI_VALUE(GuidVector, "group members");
    for (auto& member : members)
    {
        Unit* unit = botAI->GetUnit(member);
        if (!unit || bot->GetGUID() == member)
        {
            continue;
        }
        float currentDist = bot->GetExactDist2d(botAI->GetUnit(member));
        if (currentDist < radius)
        {
            return MoveAway(botAI->GetUnit(member), targetDist - currentDist);
        }
    }
    return false;
}

// Kick, Counterspell, Wind Shear, and stuns too: the tank stands on it with Hammer of Justice long before the 6 s
// are up.
bool InterruptFlingerBlastAction::Execute(Event /*event*/)
{
    Unit* flinger = CastingSpellFlinger(bot);
    return flinger &&
           !MagistersTerrace::CastInterrupt(botAI, flinger, MagistersTerrace::CONTROL_INTERRUPT_URGENCY).empty();
}
