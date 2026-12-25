/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "PaladinPullStrategy.h"
#include "DungeonRouteMgr.h"
#include "PlayerbotAI.h"
#include "PositionValue.h"
#include "Playerbots.h"
#include "RtiTargetValue.h"
#include "World.h"

#include <algorithm>

// Two mobs of one pack the route has brought whole to a hold point out of its sight (stay=1). Pulled with a taunt because
// a pack mate stood 10.9 yd off, that mate stayed behind by the next pack: the tank waited a minute for it, walked to it
// and woke that pack too (Ahn'kahet pack 1721, heroic-unified lpass912, the runs where the worshipper has a large model).
static bool SameHeldPack(Player* bot, Creature const* first, Creature const* second)
{
    DungeonRoute const* route = first ? DungeonRouteMgr::instance().Get(bot->GetMapId()) : nullptr;
    if (!route)
        return false;
    for (DungeonRouteItem const& item : route->items)
        if (item.stay && std::ranges::count(item.spawnIds, first->GetSpawnId()) &&
            std::ranges::count(item.spawnIds, second->GetSpawnId()))
            return true;
    return false;
}

std::string PaladinPullStrategy::GetPullActionName() const
{
    Unit* target = GetTarget();
    if (!target ||
        (!botAI->HasStrategy("prot", BOT_STATE_COMBAT) && !botAI->HasStrategy("prot", BOT_STATE_NON_COMBAT)))
    {
        return PullStrategy::GetPullActionName();
    }

    // The shield bounces, and crowd-control protection holds it while a crowd-control mark stands within 45 yd:
    // the pull then never went out and the tank walked into the pack (Ahn'kahet pack 1182, realm 8 run 2463).
    bool markedNear = false;
    for (uint8 icon : { TRASH_CC_ICON_TRIANGLE, TRASH_CC_ICON_MOON, TRASH_CC_ICON_SQUARE, TRASH_CC_ICON_CROSS })
        if (Unit* marked = TrashCcIconUnit(botAI, icon))
        {
            // The pull can precede this target's control. A bouncing shield may hit the rest of the pack.
            if (marked == target && icon != TRASH_CC_ICON_CROSS &&
                botAI->HasStrategy("dungeon run", BOT_STATE_NON_COMBAT) &&
                botAI->CanCastSpell("hand of reckoning", target))
                return "hand of reckoning";
            markedNear = markedNear ||
                         (marked != target && marked->IsAlive() && botAI->GetBot()->GetDistance(marked) <= 45.0f);
        }
    if (!markedNear && botAI->CanCastSpell("avenger's shield", target))
    {
        // Nor with a bystander in reach of the first bounce, while Hand of Reckoning can open instead: the shield jumps
        // 7.5 yd plus both combat reaches (ranged damage class, Spell::SearchChainTargets), a pull calls for help 10 yd
        // between the centres. A Forgotten One patrol (reach 3) turning 11.7 yd from the one pulled came with it in 17
        // of 127 Ahn'kahet runs, each time by the jump, and both deaths there were among those 17
        // (heroic-unified-2026-12-16 fix23).
        // shortcut: only the first hop is checked, the shield hops on from each mob it hits; model the chain if a
        // bystander is again pulled through a pack mate.
        bool bystander = false;
        if (botAI->CanCastSpell("hand of reckoning", target))
        {
            // A swimmer needs its full speed to reach the shore. The shield's 10 s daze left the cobra
            // below the bank, out of sight in 71 of 76 pulls (Gundrak, hx2 realm 1).
            Player* bot = botAI->GetBot();
            if (target->IsInWater() && !bot->IsInWater() && bot->GetMap()->IsNonRaidDungeon() &&
                botAI->HasStrategy("pull back", BOT_STATE_COMBAT) &&
                (botAI->HasStrategy("dungeon run", BOT_STATE_NON_COMBAT) ||
                 botAI->HasStrategy("dungeon run", BOT_STATE_COMBAT)))
            {
                PositionInfo point = botAI->GetAiObjectContext()->GetValue<PositionMap&>("position")->Get()["pull"];
                if (point.isSet() && point.mapId == bot->GetMapId())
                {
                    float const back = bot->GetDistance(point.x, point.y, point.z);
                    if (back > sPlayerbotAIConfig.FollowDistance && back <= PULL_BACK_MAX_DISTANCE)
                        return "hand of reckoning";
                }
            }

            float const assistance = sWorld->getFloatConfig(CONFIG_CREATURE_FAMILY_ASSISTANCE_RADIUS);
            Creature* const pulled = target->ToCreature();
            for (ObjectGuid const& guid :
                 botAI->GetAiObjectContext()->GetValue<GuidVector>("possible targets no los")->Get())
            {
                Creature* other = botAI->GetCreature(guid);
                if (!other || other == target || !other->IsAlive() || other->IsInCombat() || other->IsTotem() ||
                    !target->IsWithinDist(other, 7.5f) || target->GetExactDist(other) <= assistance ||
                    (pulled && pulled->GetFormation() && pulled->GetFormation() == other->GetFormation()) ||
                    SameHeldPack(botAI->GetBot(), pulled, other))
                    continue;
                bystander = true;
                break;
            }
        }
        if (!bystander)
            return "avenger's shield";
    }

    if (botAI->CanCastSpell("hand of reckoning", target))
        return "hand of reckoning";

    return PullStrategy::GetPullActionName();
}

std::string PaladinPullStrategy::GetPreActionName() const
{
    if (botAI->HasStrategy("prot", BOT_STATE_COMBAT) || botAI->HasStrategy("prot", BOT_STATE_NON_COMBAT))
        return "";

    return PullStrategy::GetPreActionName();
}
