/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "DungeonRunStrategy.h"

#include "Group.h"
#include "ObjectAccessor.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "PullStrategy.h"
#include "RtiTargetValue.h"

#include <algorithm>

void DungeonRunStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode("dungeon run", { NextAction("dungeon run advance", ACTION_MOVE) }));
    triggers.push_back(
        new TriggerNode("dungeon run group held", { NextAction("dungeon run release group", ACTION_EMERGENCY) }));
}

// The pull is the tank's until the pack has reached it. Released at the first hit, the party opened fire from where the
// tank had shot while the tank walked 20-48 yd back alone: the rest of the pack, with no threat on anyone, stopped on
// whoever cast first. 29 of the 72 times a mob stayed on a member far from the tank in heroic-unified-2026-12-16, and a
// shaman killed 27 yd from the tank (Gundrak, v8 realm 2). A member with a loose mob on it, or a target already on a
// member, is not held. In combat alone does not count: Polymorph and Hex put their caster in combat before the pull.
static bool PullHoldsFire(Player* bot, Unit* target)
{
    for (Unit* attacker : bot->getAttackers())
        if (attacker->IsAlive() && !TrashCcIncapacitated(attacker, bot))
            return false;

    Group* group = bot->GetGroup();
    Player* leader = ObjectAccessor::GetPlayer(*bot, group->GetLeaderGUID());
    PlayerbotAI* leaderAI = leader && leader != bot && leader->GetGroup() == group ? GET_PLAYERBOT_AI(leader) : nullptr;
    if (!leaderAI || !leader->IsAlive() || (!leaderAI->HasStrategy("dungeon run", BOT_STATE_NON_COMBAT) &&
                                            !leaderAI->HasStrategy("dungeon run", BOT_STATE_COMBAT)))
        return false;

    PullStrategy const* pull = PullStrategy::Get(leaderAI);
    // Bounded by the clock as the pull itself is, should the leader stop ticking; and only once the shot is out: a
    // patrol on the tank as it walks up is not what it pulled.
    Unit* const pulled = pull ? pull->GetTarget() : nullptr;
    if (!pulled || !pulled->IsInCombat() || !pull->HasPullStarted() ||
        time(nullptr) - pull->GetPullStartTime() >= PullStrategy::GetMaxPullTime())
        return false;

    Unit* const victim = target->GetVictim();
    return !victim || victim == leader;
}

bool DungeonRunStrategy::CanAssistTarget(PlayerbotAI* botAI, Unit* target)
{
    if (!botAI || !target)
        return true;

    Player* bot = botAI->GetBot();
    if (!bot || !bot->IsInWorld() || !bot->GetGroup() || PlayerbotAI::IsTank(bot))
        return true;

    if (target->IsInCombat())
        return !PullHoldsFire(bot, target);
    Group* group = bot->GetGroup();
    Player* leader = ObjectAccessor::GetPlayer(*bot, group->GetLeaderGUID());
    if (!leader || leader->GetGroup() != group)
        return true;

    PlayerbotAI* leaderAI = GET_PLAYERBOT_AI(leader);
    if (!leaderAI || (!leaderAI->HasStrategy("dungeon run", BOT_STATE_NON_COMBAT) &&
                      !leaderAI->HasStrategy("dungeon run", BOT_STATE_COMBAT)))
        return true;

    // Polymorph puts the caster in combat before the tank pulls. The mage then opened the rest of
    // the pack with Scorch (Gundrak, wx2 realm 2). Keep the opener with the tank through pre-pull CC.
    // Once it fights, even passive targets such as Jedoga's volunteers must still be attacked.
    if (!TrashCcGroupInCombat(bot))
        return false;
    if (!leader->IsAlive() || leader->IsInCombat() || !target->IsCreature() || !TrashCcPullInProgress(leaderAI))
        return true;

    // A previous pack's icon may still be up. Only hold fire on the leader's actual pre-pull pack.
    Unit* pull = leaderAI->GetUnit(leaderAI->GetAiObjectContext()->GetValue<ObjectGuid>("pull target")->Get());
    if (!pull || !pull->IsAlive())
        return true;
    std::vector<Creature*> const pack = TrashCcCollectPack(leaderAI, leader, pull);
    return std::find(pack.begin(), pack.end(), target->ToCreature()) == pack.end();
}
