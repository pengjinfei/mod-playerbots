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
#include "Group.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "PositionValue.h"
#include "PullActions.h"
#include "PullStrategy.h"
#include "RtiTargetValue.h"
#include "Spell.h"

bool PullStartTrigger::IsActive()
{
    PullStrategy const* strategy = PullStrategy::Get(botAI);
    return strategy && strategy->IsPullPendingToStart();
}

// Back at the pull position: the same reach ReturnToPullPosition stops at. The "follow" range is 0 unless set, so a
// tank 1.5-3 yd from the spot neither walked back nor counted as there, and waited out the 15 s cap while the drake of
// the pack it pulled killed the mage (Utgarde Keep, uk-run-2026-12-13 b3 realm 4).
static float PullPositionReach(PlayerbotAI* botAI)
{
    return std::max(botAI->GetRange("follow"), sPlayerbotAIConfig.FollowDistance);
}

// A mob standing or casting out of reach of its own spells is between casts, not fighting from its spot: it walks up
// once the cast is over (SmartAI casters chase a victim beyond the spell's range or out of sight). A heroic Twilight
// Worshipper threw one instant Fireball and stood 5 s, 45 yd off and a floor below the hold; the pull ended at 3 s, the
// tank went down to its pack and took the fight into two more, the dps left at the hold (Ahn'kahet, 19 of 152 runs
// went down, all 69 such ends at 40 yd or more; heroic-unified-2026-12-16 lj1 realm 8, tank dead after 188 s). Of 24
// ends beyond 40 yd in 64 runs of all dungeons 21 mobs then came, 2 were Chaotic Rifts, which cannot move.
static bool CanFightFromItsSpot(Player* bot, Unit* target)
{
    return bot->GetDistance(target) <= 40.0f || target->HasUnitFlag(UNIT_FLAG_DISABLE_MOVE);
}

// Beyond 40 yd a cast still counts when the spell itself reaches that far: a Bound Water Elemental chain-casts its
// 45 yd Water Bolt from 42 yd and never walks up (Ahn'kahet, heroic-unified-2026-12-16 lh1 realm 5, 20 s on its spot).
static bool CastReaches(Player* bot, Unit* target)
{
    for (CurrentSpellTypes type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
        if (Spell const* spell = target->GetCurrentSpell(type))
            if (bot->GetDistance(target) <= target->GetSpellMaxRangeForTarget(bot, spell->GetSpellInfo()))
                return true;

    return false;
}

// A group scan in a trigger, as an exception: group size bounds it, and it runs only while a pull is on.
static bool MobInMeleeOfTeammate(Player* bot)
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == bot || !member->IsAlive() || !member->IsInMap(bot) || PlayerbotAI::IsTank(member))
            continue;

        for (Unit* attacker : member->getAttackers())
            if (attacker->IsCreature() && attacker->IsAlive() && attacker->IsWithinMeleeRange(member) &&
                !TrashCcIncapacitated(attacker, bot))
                return true;
    }

    return false;
}

bool PullEndTrigger::IsActive()
{
    PullStrategy* strategy = PullStrategy::Get(botAI);

    if (!strategy || !strategy->HasPullStarted())
        return false;

    Unit* target = strategy->GetTarget();
    // Each end logged with its rule: which one ends a pull cannot be told from the action list (uk-run-2026-12-13).
    auto const end = [&](char const* reason)
    {
        LOG_DEBUG("playerbots", "pull end bot={} target={} reason={} engaged_ms={} dist={:.1f}", bot->GetName(),
                  target ? target->GetName() : "none", reason, strategy->GetEngagedForMs(),
                  target ? bot->GetDistance(target) : 0.0f);
        return true;
    };

    if (!target || !target->IsInWorld() || !target->IsAlive())
        return end("gone");

    if (target->IsInCombat())
        strategy->NoteEngaged();

    // Fighting someone else, the pull is over: the tank on top of a Portal Keeper that hit the priest held every other
    // action until the 15 s cap, while the keeper and its adds killed her (Violet Hold, home-mbp vh_tankfirst2 realm 1).
    // No victim yet counts only after the grace: on the tick the hit lands the mob is in combat before it has picked
    // anyone; later a mob with none (passive, between victims) still ends the pull as before.
    Unit* const victim = target->GetVictim();
    if (target->IsInCombat() && victim != bot && (victim || !strategy->IsJustEngaged()))
        return end(victim ? "other-victim" : "no-victim");

    // Any mob on a teammate, not only the one pulled: the pull multiplier zeroed Righteous Defense for 4.6 s while a
    // golem of the pulled pack beat on the shaman, who died (Gundrak, heroic-unified-2026-12-16 v8 realm 2; the same
    // lock in 15 of 72 such episodes). Only once the shot is out, or a pull asked for while someone is being hit would
    // end on the tick it began, every time.
    if (target->IsInCombat() && MobInMeleeOfTeammate(bot))
        return end("teammate-hit");

    // Walked off while I was on my way to it: ReachPull does not set out after such a patrol, but one asked for as it
    // stood at the turn of its walk sent the tank 67 yd after it, past a pack never pulled, which then came on the
    // mage from behind (Nexus pack 1640, heroic-unified-2026-12-16 hfull791 realm 3; hfull761 realm 3 the same).
    // A player who gave the order sees the patrol leave and decides for himself.
    if (strategy->WalkedOff(!botAI->HasGameClientMaster() && PullApproachUnderWay(botAI) &&
                            bot->GetExactDist(target) > strategy->GetRange() && PullTargetWalksOff(bot, target)))
        return end("walked-off");

    time_t const secondsSincePullStarted = time(nullptr) - strategy->GetPullStartTime();
    if (secondsSincePullStarted >= PullStrategy::GetMaxPullTime())
        return end("cap");

    // It fights me from where it stands and I am back where the pull ends: it is not coming, the pull is over. A Ymirjar
    // Deathbringer casts from its spot; waiting for it to walk up held the tank 12 s, melee and judgements off, going
    // back and forth while the two Ymirjar already on it went over to the healer and the shaman, who died (Pit of
    // Saron first ambush, pos_drk2 realm 2).
    // Not before it has had time to take its first step: the Utgarde Keep Forge Master pulled from 28 yd ended the pull
    // on the tick the shield landed, and the tank walked round the whole forge ring to meet it, into two more packs
    // (uk-run-2026-12-13 b2 realms 1 and 8).
    if (target->IsInCombat() && !target->isMoving() && !strategy->IsJustEngaged() &&
        CanFightFromItsSpot(bot, target) && botAI->HasStrategy("pull back", BOT_STATE_COMBAT))
    {
        PositionInfo pullPosition = AI_VALUE(PositionMap&, "position")["pull"];
        if (pullPosition.isSet() && pullPosition.mapId == bot->GetMapId() &&
            bot->GetDistance(pullPosition.x, pullPosition.y, pullPosition.z) <= PullPositionReach(botAI))
            return end("not-coming");
    }

    float distanceToPullTarget = bot->GetDistance(target);
    // Casting counts only in a fight: Mage-Lord Urom channels Evocation on his platforms until engaged, and the pull ended
    // the tick it began, 20 yd off, every time for 90 s (oc_urom_smoke).
    bool const castsFromItsSpot = target->IsInCombat() && target->IsNonMeleeSpellCast(false, false, true) &&
                                  (CanFightFromItsSpot(bot, target) || CastReaches(bot, target));
    if (distanceToPullTarget > ATTACK_DISTANCE && !castsFromItsSpot &&
        (!PlayerbotAI::IsRanged(bot) || distanceToPullTarget > botAI->GetRange("spell")))
        return false;

    if (!botAI->HasStrategy("pull back", BOT_STATE_COMBAT))
        return end("reached");

    PositionInfo pullPosition = AI_VALUE(PositionMap&, "position")["pull"];
    if (!pullPosition.isSet() || pullPosition.mapId != bot->GetMapId())
        return end("reached");

    // Once it fights, beyond PULL_BACK_MAX_DISTANCE there is no return to it (ReturnToPullPositionTrigger): waiting for it
    // held the pull to the cap - the Violet Hold balcony portals are 87 yd from the node behind. Not before: next to big
    // Zuramat the pull ended before the shield went out and he was never pulled (vh_pullend realms 2, 4, 5).
    float const distance = bot->GetDistance(pullPosition.x, pullPosition.y, pullPosition.z);
    if (distance <= PullPositionReach(botAI) || (distance > PULL_BACK_MAX_DISTANCE && target->IsInCombat()))
        return end("reached");
    return false;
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
