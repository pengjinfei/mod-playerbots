/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "PoSStrategy.h"
#include "PoSMultipliers.h"
#include "PoSTriggers.h"
#include "Playerbots.h"

void WotlkDungeonPoSStrategy::AppendTargetExclusions(GuidSet& exclusions, TargetValueExclusionType type)
{
    TrashCcPullStrategy::AppendTargetExclusions(exclusions, type);
    Player* bot = botAI->GetBot();
    if (type != TargetValueExclusionType::TankTarget || !PlayerbotAI::IsTank(bot))
        return;

    // One that has turned to a member as well: "tank assist" took the tank 30 yd to it with all four Warriors on its
    // back, 69 of the 76 walks of 3 s or more in 75 upper ambushes, and hit from behind they did 72% more. With such a
    // walk after Divine Protection 12 of 35 ambushes left the tank under 15%, both wipes among them, without 2 of 40
    // (heroic-unified-2026-12-16 fix27). Righteous Defense brings it back from where the tank stands.
    std::list<Creature*> casters;
    bot->GetCreatureListWithEntryInGrid(casters, NPC_WRATHBONE_COLDWRAITH, 45.0f);
    for (Creature* caster : casters)
    {
        if (!caster->IsAlive() || !caster->IsInCombat())
            continue;

        // Do not chase a held caster, or turn to hit it in melee with three Warriors behind us (g1 r4).
        bool const chasing = !bot->IsWithinMeleeRange(caster);
        Position facing = bot->GetPosition();
        facing.SetOrientation(bot->GetAngle(caster));
        uint32 warriors = 0;
        for (Unit* attacker : bot->getAttackers())
        {
            if (attacker->GetEntry() != NPC_FALLEN_WARRIOR || !attacker->IsSummon() ||
                !bot->IsWithinMeleeRange(attacker) || (!chasing && facing.HasInArc(float(M_PI), attacker)))
                continue;
            if (++warriors >= 3)
            {
                exclusions.insert(caster->GetGUID());
                break;
            }
        }
    }
}

void WotlkDungeonPoSStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    TrashCcPullStrategy::InitTriggers(triggers);
    triggers.push_back(new TriggerNode("ick and krick",
        { NextAction("ick and krick", ACTION_RAID + 5) }));

    triggers.push_back(new TriggerNode("garfrost permafrost",
        { NextAction("garfrost hide behind rock", ACTION_RAID + 1) }));

    // Between the critical (30) and medium (20) heals.
    triggers.push_back(new TriggerNode("glacial strike",
        { NextAction("glacial strike", ACTION_MEDIUM_HEAL + 5) }));

    // Above the general avoid aoe (90), which steps out of one patch into the next.
    triggers.push_back(new TriggerNode("rimefang icy blast",
        { NextAction("rimefang icy blast", ACTION_EMERGENCY + 1) }));

    // Above the boss and focus actions: one interrupt saves a 15k Shadow Bolt.
    triggers.push_back(new TriggerNode("necrolyte cast",
        { NextAction("interrupt necrolyte", ACTION_RAID + 7) }));

    triggers.push_back(new TriggerNode("krick toxic waste",
        { NextAction("krick toxic waste", ACTION_EMERGENCY + 1) }));

    triggers.push_back(new TriggerNode("collapsing icicle",
        { NextAction("collapsing icicle", ACTION_EMERGENCY + 1) }));

    triggers.push_back(new TriggerNode("hoarfrost",
        { NextAction("hoarfrost", ACTION_EMERGENCY + 2) }));

    // Above the heals and Pain Suppression on the tank: the burst is a one-shot.
    // Not "deep freeze": a mage resolved that to its own frost spell action, so it never Ice Blocked (pos_walk r7).
    triggers.push_back(new TriggerNode("garfrost deep freeze",
        { NextAction("garfrost deep freeze", ACTION_EMERGENCY + 3) }));

    triggers.push_back(new TriggerNode("freezing circle",
        { NextAction("freezing circle", ACTION_RAID + 6) }));

    // Same weight as AN's Krik'thir watchers priority: above dps assist, below the dodges.
    triggers.push_back(new TriggerNode("coldwraith first",
        { NextAction("attack coldwraith", ACTION_RAID + 4) }));

    triggers.push_back(new TriggerNode("overlords brand",
        { NextAction("stop for overlords brand", ACTION_RAID + 8) }));

    triggers.push_back(new TriggerNode("pos tank defensive",
        { NextAction("divine protection", ACTION_EMERGENCY + 2) }));

    triggers.push_back(new TriggerNode("tyrannus",
        { NextAction("tyrannus", ACTION_RAID + 5) }));
}

void WotlkDungeonPoSStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new IckAndKrickMultiplier(botAI));
    multipliers.push_back(new ColdwraithMultiplier(botAI));
    multipliers.push_back(new TyrannusMultiplier(botAI));
    multipliers.push_back(new OverlordsBrandMultiplier(botAI));
}
