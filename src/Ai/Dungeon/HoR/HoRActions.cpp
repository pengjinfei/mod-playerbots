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
    Creature* abomination = GetHoRAbominationFacing(bot);
    if (!abomination)
        return false;
    // Melee to the nearest abomination's back outside every Cleave jump; otherwise (ranged and healers always)
    // straight away from its victim, out of the jump.
    bool melee = !PlayerbotAI::IsRanged(bot) && !PlayerbotAI::IsHeal(bot);
    Creature* backOf = nullptr;
    if (melee)
    {
        std::list<Creature*> abominations;
        bot->GetCreatureListWithEntryInGrid(abominations, NPC_LUMBERING_ABOMINATION, 15.0f);
        float best = 0.0f;
        for (Creature* candidate : abominations)
        {
            if (!candidate->IsAlive() || !candidate->IsInCombat())
                continue;
            float const behind = Position::NormalizeOrientation(candidate->GetOrientation() + float(M_PI));
            float const contact = candidate->GetCombatReach() + bot->GetCombatReach();
            Position const spot(candidate->GetPositionX() + contact * std::cos(behind),
                                candidate->GetPositionY() + contact * std::sin(behind), candidate->GetPositionZ());
            if (HoRInCleaveJump(bot, spot, candidate))
                continue;
            if (!backOf || bot->GetExactDist2d(spot) < best)
            {
                backOf = candidate;
                best = bot->GetExactDist2d(spot);
            }
        }
        melee = backOf != nullptr;
    }
    WorldObject const* from = melee ? static_cast<WorldObject const*>(backOf) : abomination->GetVictim();
    if (!from)
        return false;
    float const back = melee ? Position::NormalizeOrientation(backOf->GetOrientation() + float(M_PI))
                             : from->GetAngle(bot);
    float const reach = melee ? backOf->GetCombatReach() + bot->GetCombatReach() : HOR_CLEAVE_JUMP_STEP;
    float x = from->GetPositionX() + reach * std::cos(back);
    float y = from->GetPositionY() + reach * std::sin(back);
    // Clip along the way it is walked: round the abomination for melee, from where they stand otherwise.
    WorldObject* origin = melee ? static_cast<WorldObject*>(backOf) : bot;
    float z = origin->GetPositionZ();
    origin->GetMap()->CheckCollisionAndGetValidCoords(origin, origin->GetPositionX(), origin->GetPositionY(),
                                                     origin->GetPositionZ(), x, y, z);
    bot->UpdateAllowedPositionZ(x, y, z);
    // Clipped onto the bot's own spot: no move would help, let the rotation run.
    if (bot->GetExactDist2d(x, y) < 1.0f)
        return false;
    // Never out of the escape formation's leash: this forced step blocks the formation's combat move back, and
    // repeated as the abomination followed the tank it walked the priest 20 yd off into the next summons
    // (hor v219 realm 6).
    HoREscape const escape = GetHoREscape(bot);
    float sx, sy, sz;
    if (!melee && escape.leader && GetHoREscapeSpot(bot, escape.leader, sx, sy, sz) &&
        std::hypot(x - sx, y - sy) > HOR_ESCAPE_FIGHT_LEAVE)
        return false;
    if (!sPlayerbotAIConfig.LogInGroupOnly)
        LOG_DEBUG("playerbots", "hor-abomination-behind bot={} dist={:.1f} victim={}", bot->GetName(),
                  bot->GetExactDist2d(x, y), abomination->GetVictim() ? abomination->GetVictim()->GetName() : "-");
    // Forced, as a dodge: a combat move waits out the previous one.
    return MoveTo(bot->GetMapId(), x, y, z, false, false, false, true, MovementPriority::MOVEMENT_FORCED);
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
