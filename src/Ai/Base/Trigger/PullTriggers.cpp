/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

/*
 * Ported from the CMaNGOS playerbots project (https://github.com/cmangos/playerbots), GPL v2,
 * with modifications for AzerothCore.
 * Original authors:
 *   David Parra Ausina (davidonete/Flekz) <davidparraausina@gmail.com> - original author
 *   Sebastiaan Keek (mostlikely4r) <sebastiaan.keek@gmail.com>
 *   Cyberium <cyberium@users.noreply.github.com>
 */

#include "PullTriggers.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "PositionValue.h"
#include "PullStrategy.h"

bool PullStartTrigger::IsActive()
{
    PullStrategy const* strategy = PullStrategy::Get(botAI);
    return strategy && strategy->IsPullPendingToStart();
}

bool PullEndTrigger::IsActive()
{
    PullStrategy const* strategy = PullStrategy::Get(botAI);

    if (!strategy || !strategy->HasPullStarted())
        return false;

    Unit* target = strategy->GetTarget();
    if (!target || !target->IsInWorld() || !target->IsAlive())
        return true;

    // Fighting someone else, the pull is over: the tank on top of a Portal Keeper that hit the priest held every other
    // action until the 15 s cap, while the keeper and its adds killed her (Violet Hold, home-mbp vh_tankfirst2 realm 1).
    if (target->IsInCombat() && target->GetVictim() != bot)
        return true;

    time_t const secondsSincePullStarted = time(nullptr) - strategy->GetPullStartTime();
    if (secondsSincePullStarted >= PullStrategy::GetMaxPullTime())
        return true;

    // It fights me from where it stands and I am back where the pull ends: it is not coming, the pull is over. A Ymirjar
    // Deathbringer casts from its spot; waiting for it to walk up held the tank 12 s, melee and judgements off, going
    // back and forth while the two Ymirjar already on it went over to the healer and the shaman, who died (Pit of
    // Saron first ambush, pos_drk2 realm 2).
    if (target->IsInCombat() && !target->isMoving() && botAI->HasStrategy("pull back", BOT_STATE_COMBAT))
    {
        PositionInfo pullPosition = AI_VALUE(PositionMap&, "position")["pull"];
        if (pullPosition.isSet() && pullPosition.mapId == bot->GetMapId() &&
            bot->GetDistance(pullPosition.x, pullPosition.y, pullPosition.z) <= botAI->GetRange("follow"))
            return true;
    }

    float distanceToPullTarget = bot->GetDistance(target);
    // Casting counts only in a fight: Mage-Lord Urom channels Evocation on his platforms until engaged, and the pull ended
    // the tick it began, 20 yd off, every time for 90 s (oc_urom_smoke).
    if (distanceToPullTarget > ATTACK_DISTANCE &&
        !(target->IsInCombat() && target->IsNonMeleeSpellCast(false, false, true)) &&
        (!PlayerbotAI::IsRanged(bot) || distanceToPullTarget > botAI->GetRange("spell")))
        return false;

    if (!botAI->HasStrategy("pull back", BOT_STATE_COMBAT))
        return true;

    PositionInfo pullPosition = AI_VALUE(PositionMap&, "position")["pull"];
    if (!pullPosition.isSet() || pullPosition.mapId != bot->GetMapId())
        return true;

    // Once it fights, beyond PULL_BACK_MAX_DISTANCE there is no return to it (ReturnToPullPositionTrigger): waiting for it
    // held the pull to the cap - the Violet Hold balcony portals are 87 yd from the node behind. Not before: next to big
    // Zuramat the pull ended before the shield went out and he was never pulled (vh_pullend realms 2, 4, 5).
    float const distance = bot->GetDistance(pullPosition.x, pullPosition.y, pullPosition.z);
    return distance <= botAI->GetRange("follow") || (distance > PULL_BACK_MAX_DISTANCE && target->IsInCombat());
}

bool ReturnToPullPositionTrigger::IsActive()
{
    PullStrategy const* strategy = PullStrategy::Get(botAI);

    Unit* target = strategy ? strategy->GetTarget() : nullptr;
    if (!strategy || !strategy->HasPullStarted() || !target || !target->IsInCombat() ||
        !botAI->HasStrategy("pull back", BOT_STATE_COMBAT))
        return false;

    PositionInfo pullPosition = AI_VALUE(PositionMap&, "position")["pull"];
    if (!pullPosition.isSet() || pullPosition.mapId != bot->GetMapId())
        return false;
    float const distance = bot->GetDistance(pullPosition.x, pullPosition.y, pullPosition.z);
    // A pull back is a few steps from where the pull was cast. A pull position far away is from a pull long over whose
    // target never left combat: the tank on Volkhan's ring ran 340 yd back to the entrance, through the side packs
    // there, and the group followed it to a wipe (Halls of Lightning, my-mac run 100154).
    return distance > sPlayerbotAIConfig.FollowDistance && distance <= PULL_BACK_MAX_DISTANCE;
}
