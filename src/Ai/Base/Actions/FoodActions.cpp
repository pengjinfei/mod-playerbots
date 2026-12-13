/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "FoodActions.h"
#include "Event.h"
#include "PathGenerator.h"
#include "Playerbots.h"
#include <algorithm>

namespace
{
constexpr uint32 BG_WS_SPELL_WARSONG_FLAG = 23333;
constexpr uint32 BG_WS_SPELL_SILVERWING_FLAG = 23335;
constexpr uint32 BG_EY_NETHERSTORM_FLAG_SPELL = 34976;

// Graccu's Mince Meat Fruitcake: 5% health and mana per second for 20s. Mana regen is continuous,
// but health regen is applied in 2s lumps of 10%, timed by the server's update loop, not the aura.
constexpr uint32 SPELL_GRACCUS_MINCE_MEAT_FRUITCAKE = 25990;
constexpr uint32 RECOVERY_MAX_MS = 20 * IN_MILLISECONDS;
constexpr uint32 REGEN_TICK_MS = 2 * IN_MILLISECONDS;

bool IsFullMana(Player* bot)
{
    return bot->GetPower(POWER_MANA) >= bot->GetMaxPower(POWER_MANA);
}

// Rounded up since partial ticks provide no regen value.
uint32 RecoveryTicks(uint32 current, uint32 max)
{
    if (!max || current >= max)
        return 0;

    uint32 const missing = max - current;
    uint32 const ticksPerPool = RECOVERY_MAX_MS / REGEN_TICK_MS;
    return (missing * ticksPerPool + max - 1) / max;
}

// Larger gap of the two pools, plus a tick because the next health regen tick can be up to 2s away.
// Capped at the aura's max duration, so the bot never sits longer than a player could.
uint32 FoodCheatRecoveryDurationMs(Player* bot)
{
    uint32 ticks = RecoveryTicks(bot->GetHealth(), bot->GetMaxHealth());

    if (uint32 const maxMana = bot->GetMaxPower(POWER_MANA))
        ticks = std::max(ticks, RecoveryTicks(bot->GetPower(POWER_MANA), maxMana));

    return std::min((ticks + 1) * REGEN_TICK_MS, RECOVERY_MAX_MS);
}

uint32 StartFoodCheatRecovery(Player* bot)
{
    bot->ClearUnitState(UNIT_STATE_CHASE);
    bot->ClearUnitState(UNIT_STATE_FOLLOW);

    if (bot->isMoving())
        bot->StopMoving();

    bot->SetStandState(UNIT_STAND_STATE_SIT);
    bot->CastStop();

    uint32 const durationMs = FoodCheatRecoveryDurationMs(bot);
    bot->AddAura(SPELL_GRACCUS_MINCE_MEAT_FRUITCAKE, bot);
    return durationMs;
}

bool IsDisallowedFoodState(Player* bot)
{
    if (bot->HasUnitState(UNIT_STATE_LOST_CONTROL))
        return true;

    if (bot->getClass() == CLASS_DRUID)
    {
        ShapeshiftForm form = bot->GetShapeshiftForm();
        return form == FORM_TRAVEL || form == FORM_AQUA || form == FORM_FLIGHT || form == FORM_FLIGHT_EPIC ||
               form == FORM_BEAR || form == FORM_DIREBEAR || form == FORM_CAT;
    }

    return bot->getClass() == CLASS_PRIEST && bot->GetShapeshiftForm() == FORM_SPIRITOFREDEMPTION;
}
} // end anonymous namespace

// Sit down beside the tank, not wherever the fight left the bot: a mage that had blinked 17 yd away from the group sat
// to drink 50 yd from the tank as it walked on up a ramp, and the next pack's skirmisher found him there alone
// (Azjol-Nerub, an_slip2 realm 5). The leader already waits for a drinker (low mana, sitting); this makes it wait next
// to it. Off the tank's navmesh, or with no whole path, the bot sits where it is.
static bool WalkToTankFirst(PlayerbotAI* botAI, Player* bot)
{
    static constexpr float NEAR_TANK = 25.0f;
    if (!bot->GetGroup() || PlayerbotAI::IsTank(bot))
        return false;
    Unit* tank = botAI->GetAiObjectContext()->GetValue<Unit*>("main tank")->Get();
    if (!tank || tank == bot || !tank->IsAlive() || !tank->IsInWorld() || tank->GetMapId() != bot->GetMapId() ||
        bot->GetDistance(tank) <= NEAR_TANK)
        return false;
    if (bot->isMoving() && bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE)
    {
        botAI->CallRest();
        return true;  // on its way
    }
    PathGenerator path(bot);
    path.CalculatePath(tank->GetPositionX(), tank->GetPositionY(), tank->GetPositionZ());
    if (!(path.GetPathType() & PATHFIND_NORMAL) || (path.GetPathType() & (PATHFIND_INCOMPLETE | PATHFIND_NOPATH)))
        return false;
    LOG_DEBUG("playerbots", "food bot={} walks to {} {:.0f} yd off before sitting down", bot->GetName(),
              tank->GetName(), bot->GetDistance(tank));
    bot->GetMotionMaster()->MovePoint(0, tank->GetPositionX(), tank->GetPositionY(), tank->GetPositionZ());
    botAI->CallRest();  // says so to the party once, and the leader stops for it
    return true;
}

bool DrinkAction::Execute(Event event)
{
    if (IsDisallowedFoodState(bot))
        return false;

    if (WalkToTankFirst(botAI, bot))
        return true;

    if (botAI->HasCheat(BotCheatMask::food))
    {
        SetDuration(StartFoodCheatRecovery(bot));
        return true;
    }

    return UseItemAction::Execute(event);
}

// Not inside a damaging ground effect: sitting holds the bot there till it gets up, and a shaman drank 15 s in the acid
// cloud Hadronox left behind and died (Azjol-Nerub an_merge realm 6). "avoid aoe" takes it out first.
static bool InDamagingArea(PlayerbotAI* botAI)
{
    return botAI->GetAiObjectContext()->GetValue<Aura*>("area debuff")->Get() != nullptr;
}

bool DrinkAction::isUseful()
{
    if (!bot->GetMaxPower(POWER_MANA)) // no mana pool to refill
        return false;

    if (InDamagingArea(botAI))
        return false;

    return !IsFullMana(bot) || (botAI->HasCheat(BotCheatMask::food) && !bot->IsFullHealth());
}

bool DrinkAction::isPossible()
{
    // Not while the group is jumped: the AI stands a sitting bot up for it, which ends the drink at once, and the next
    // tick opened another (18 teas in 24 s, the tank's whole stock, hol_kite realm 1).
    if (bot->IsInCombat() || bot->IsMounted() || IsDisallowedFoodState(bot) || botAI->IsGroupJumped())
        return false;

    if (bot->HasAura(BG_WS_SPELL_WARSONG_FLAG) || bot->HasAura(BG_WS_SPELL_SILVERWING_FLAG) ||
        bot->HasAura(BG_EY_NETHERSTORM_FLAG_SPELL))
    {
        return false;
    }

    return botAI->HasCheat(BotCheatMask::food) || UseItemAction::isPossible();
}

bool EatAction::Execute(Event event)
{
    if (IsDisallowedFoodState(bot))
        return false;

    if (WalkToTankFirst(botAI, bot))
        return true;

    if (botAI->HasCheat(BotCheatMask::food))
    {
        SetDuration(StartFoodCheatRecovery(bot));
        return true;
    }

    return UseItemAction::Execute(event);
}

bool EatAction::isUseful()
{
    if (InDamagingArea(botAI))
        return false;

    return !bot->IsFullHealth() || (botAI->HasCheat(BotCheatMask::food) && !IsFullMana(bot));
}

bool EatAction::isPossible()
{
    // Not while the group is jumped: the AI stands a sitting bot up for it, which ends the drink at once, and the next
    // tick opened another (18 teas in 24 s, the tank's whole stock, hol_kite realm 1).
    if (bot->IsInCombat() || bot->IsMounted() || IsDisallowedFoodState(bot) || botAI->IsGroupJumped())
        return false;

    if (bot->HasAura(BG_WS_SPELL_WARSONG_FLAG) || bot->HasAura(BG_WS_SPELL_SILVERWING_FLAG) ||
        bot->HasAura(BG_EY_NETHERSTORM_FLAG_SPELL))
    {
        return false;
    }

    return botAI->HasCheat(BotCheatMask::food) || UseItemAction::isPossible();
}
