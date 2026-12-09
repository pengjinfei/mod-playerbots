/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "CoSActions.h"
#include "CoSTriggers.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"

bool EpochStackAction::isUseful()
{
    // Minimum hunter range is 5, but values too close to this seem to cause issues..
    // Hunter bots will try and melee in between ranged attacks, or just melee entirely at 5 as they are in range.
    // 7.5 or 8.0 solves this for this boss.
    // Unfortunately at this range the boss will charge. So I guess just don't stack as a hunter..
    return !(bot->getClass() == CLASS_HUNTER) && AI_VALUE2(float, "distance", "current target") > 5.0f;
}
bool EpochStackAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "chrono-lord epoch");
    if (!boss) { return false; }

    float maxMovement = 10.0f;
    return Move(bot->GetAngle(boss), fmin(bot->GetExactDist2d(boss), maxMovement));
}
