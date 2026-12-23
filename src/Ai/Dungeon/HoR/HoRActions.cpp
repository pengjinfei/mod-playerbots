/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoRActions.h"
#include "EncounterHelpers.h"
#include "HoRTriggers.h"
#include "MgTShared.h"
#include "Playerbots.h"

bool HoREscapeKeepUpAction::Execute(Event /*event*/)
{
    HoREscape const escape = GetHoREscape(bot);
    if (!escape.leader)
        return false;

    float x, y, z;
    GetHoREscapeSpot(bot, escape.leader, x, y, z);
    if (!sPlayerbotAIConfig.LogInGroupOnly)
        LOG_DEBUG("playerbots", "hor-escape bot={} leaderDist={:.1f} lkBehind={:.1f}", bot->GetName(),
                  bot->GetExactDist2d(escape.leader),
                  (bot->GetPositionX() - escape.lichKing->GetPositionX()) +
                      (bot->GetPositionY() - escape.lichKing->GetPositionY()));
    return MoveTo(bot->GetMapId(), x, y, escape.leader->GetPositionZ(), false, false, false, true,
                  MovementPriority::MOVEMENT_COMBAT);
}

bool HoREscapeFormationAction::Execute(Event /*event*/)
{
    HoREscape const escape = GetHoREscape(bot);
    float x, y, z;
    if (!escape.leader || !GetHoREscapeSpot(bot, escape.leader, x, y, z))
        return false;
    bot->UpdateAllowedPositionZ(x, y, z);
    if (!sPlayerbotAIConfig.LogInGroupOnly)
        LOG_DEBUG("playerbots", "hor-escape-formation bot={} dist={:.1f} leaderDist={:.1f}", bot->GetName(),
                  bot->GetExactDist2d(x, y), bot->GetExactDist2d(escape.leader));
    return MoveTo(bot->GetMapId(), x, y, z, false, false, false, true, MovementPriority::MOVEMENT_COMBAT);
}

bool HoRInterruptVolleyAction::Execute(Event /*event*/)
{
    Creature* doctor = GetHoRVolleyCaster(bot);
    // Urgency 0: dedicated interrupts only (kick, wind shear, counterspell), no stuns.
    return doctor && !MagistersTerrace::CastInterrupt(botAI, doctor, 0).empty();
}

bool HoRRangedToTankAction::Execute(Event /*event*/)
{
    Player* tank = GetHoRMeleedRangedTank(bot);
    if (!tank)
        return false;
    float const angle = tank->GetAngle(bot);
    float x = tank->GetPositionX() + HOR_TO_TANK_SPOT * std::cos(angle);
    float y = tank->GetPositionY() + HOR_TO_TANK_SPOT * std::sin(angle);
    float z = tank->GetPositionZ();
    tank->GetMap()->CheckCollisionAndGetValidCoords(tank, tank->GetPositionX(), tank->GetPositionY(),
                                                   tank->GetPositionZ(), x, y, z);
    bot->UpdateAllowedPositionZ(x, y, z);
    // Standing to cast while it hits is what killed them: drop the cast and go.
    if (bot->IsNonMeleeSpellCast(false))
        bot->InterruptNonMeleeSpells(false);
    if (!sPlayerbotAIConfig.LogInGroupOnly)
        LOG_DEBUG("playerbots", "hor-ranged-to-tank bot={} dist={:.1f}", bot->GetName(), bot->GetExactDist2d(tank));
    return MoveTo(bot->GetMapId(), x, y, z, false, false, false, true, MovementPriority::MOVEMENT_FORCED);
}

bool HoRMarkCasterAction::Execute(Event /*event*/)
{
    Creature* caster = GetHoRCasterToMark(bot);
    if (!caster || !EncounterHelpers::MarkTargetWithIcon(bot, caster, 7))
        return false;
    if (!sPlayerbotAIConfig.LogInGroupOnly)
        LOG_DEBUG("playerbots", "hor-mark-caster bot={} entry={} guid={} hp={:.0f}", bot->GetName(),
                  caster->GetEntry(), caster->GetGUID().GetCounter(), caster->GetHealthPct());
    return true;
}

bool HoRAbominationBehindAction::Execute(Event /*event*/)
{
    if (!PlayerbotAI::IsTank(bot) && !PlayerbotAI::IsRanged(bot) && !PlayerbotAI::IsHeal(bot))
    {
        HoREscape const escape = GetHoREscape(bot);
        // Where the keep-up would not fetch it back from at once.
        std::vector<Cleave> const cleaves = GetHoRCleaves(bot);
        return escape.leader && MeleeToBack(cleaves, [&](Position const& spot)
        {
            for (Cleave const& cleave : cleaves)
                if (spot.GetExactDist2d(&cleave.stance) < HOR_SPRAY_ALL_ROUND)
                    return false;
            return escape.leader->GetExactDist2d(&spot) <= HOR_ESCAPE_MELEE_LEASH - 1.0f &&
                   (spot.GetPositionX() - escape.lichKing->GetPositionX()) +
                           (spot.GetPositionY() - escape.lichKing->GetPositionY()) <= HOR_ESCAPE_ZAP_BEHIND - 8.0f;
        });
    }

    // Ranged and healers: straight away from its victim, out of the jump.
    Creature* abomination = GetHoRAbominationFacing(bot);
    if (!abomination)
        return false;
    Unit* victim = abomination->GetVictim();
    float const back = victim->GetAngle(bot);
    float x = victim->GetPositionX() + HOR_CLEAVE_JUMP_STEP * std::cos(back);
    float y = victim->GetPositionY() + HOR_CLEAVE_JUMP_STEP * std::sin(back);
    float z = bot->GetPositionZ();
    bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                   bot->GetPositionZ(), x, y, z);
    bot->UpdateAllowedPositionZ(x, y, z);
    // Clipped onto the bot's own spot: no move would help, let the rotation run.
    if (bot->GetExactDist2d(x, y) < 1.0f)
        return false;
    // Never out of the escape formation's leash: this forced step blocks the formation's combat move back, and
    // repeated as the abomination followed the tank it walked the priest 20 yd off into the next summons
    // (hor v219 realm 6).
    HoREscape const escape = GetHoREscape(bot);
    float sx, sy, sz;
    if (escape.leader && GetHoREscapeSpot(bot, escape.leader, sx, sy, sz) &&
        std::hypot(x - sx, y - sy) > HOR_ESCAPE_FIGHT_LEAVE)
        return false;
    if (!sPlayerbotAIConfig.LogInGroupOnly)
        LOG_DEBUG("playerbots", "hor-abomination-behind bot={} dist={:.1f} victim={}", bot->GetName(),
                  bot->GetExactDist2d(x, y), victim->GetName());
    // Forced, as a dodge: a combat move waits out the previous one.
    return MoveTo(bot->GetMapId(), x, y, z, false, false, false, true, MovementPriority::MOVEMENT_FORCED);
}

bool HoRTankGatherAction::Execute(Event /*event*/)
{
    HoREscape const escape = GetHoREscape(bot);
    Group* group = bot->GetGroup();
    if (!escape.leader || !group || IsWaitingForLastMove(MovementPriority::MOVEMENT_FORCED))
        return false;

    std::vector<Creature*> const abominations = GetHoRAbominationsOn(bot);
    // Fewest others in the fronts turned on him there, then the narrowest arc.
    std::pair<uint32, float> best;
    Position to;
    bool found = false;
    for (uint32 i = 0; i < 12; ++i)
    {
        float const angle = i * float(M_PI) / 6.0f;
        float x = bot->GetPositionX() + HOR_GATHER_STEP * std::cos(angle);
        float y = bot->GetPositionY() + HOR_GATHER_STEP * std::sin(angle);
        float z = bot->GetPositionZ();
        Position spot(x, y, z);
        float const arc = GetStandingArc(spot, abominations);
        if (arc > GATHERED_ARC || escape.leader->GetExactDist2d(x, y) > HOR_ESCAPE_LEASH - 1.0f ||
            (x - escape.lichKing->GetPositionX()) + (y - escape.lichKing->GetPositionY()) >
                HOR_ESCAPE_ZAP_BEHIND - 8.0f)
            continue;
        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                            bot->GetPositionZ(), x, y, z) ||
            spot.GetExactDist2d(x, y) > 1.0f)
            continue;
        spot.Relocate(x, y, z);

        std::vector<Position> stances;
        for (Creature* abomination : abominations)
        {
            float const facing = abomination->GetAngle(&spot);
            float const contact = abomination->GetCombatReach() + bot->GetCombatReach();
            stances.emplace_back(x - contact * std::cos(facing), y - contact * std::sin(facing), z, facing);
        }
        uint32 hit = 0;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->GetSource(); member && member != bot && member->IsAlive() &&
                member->IsInMap(bot) && spot.GetExactDist2d(member) < CLEAVE_JUMP_REACH &&
                std::any_of(stances.begin(), stances.end(),
                            [&](Position const& stance) { return stance.HasInArc(float(M_PI), member); }))
                ++hit;
        std::pair<uint32, float> const cost{ hit, arc };
        if (!found || cost < best)
        {
            found = true;
            best = cost;
            to = spot;
        }
    }
    float const arc = GetStandingArc(*bot, abominations);
    bool const moved = found && MoveTo(bot->GetMapId(), to.GetPositionX(), to.GetPositionY(), to.GetPositionZ(), false,
                                       false, false, true, MovementPriority::MOVEMENT_FORCED);
    if (!sPlayerbotAIConfig.LogInGroupOnly)
        LOG_DEBUG("playerbots", "hor-tank-gather bot={} arc={:.2f} to={:.2f} hit={} found={} moved={}",
                  bot->GetName(), arc, best.second, best.first, found, moved);
    return moved;
}

bool HoRWaveStackAction::Execute(Event /*event*/)
{
    float x, y;
    GetHoRWaveStackSpot(bot, x, y);
    float z = bot->GetPositionZ();
    bot->UpdateAllowedPositionZ(x, y, z);
    if (!sPlayerbotAIConfig.LogInGroupOnly)
        LOG_DEBUG("playerbots", "hor-wave-stack bot={} dist={:.1f}", bot->GetName(),
                  bot->GetExactDist2d(HOR_WAVE_STACK_X, HOR_WAVE_STACK_Y));
    return MoveTo(bot->GetMapId(), x, y, z, false, false, false, false, MovementPriority::MOVEMENT_COMBAT);
}
