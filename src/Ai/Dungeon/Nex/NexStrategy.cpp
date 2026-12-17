/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "NexStrategy.h"
#include "NexMultipliers.h"
#include "NexTriggers.h"
#include "RtiTargetValue.h"

WotlkDungeonNexStrategy::WotlkDungeonNexStrategy(PlayerbotAI* ai) : TrashCcPullStrategy(ai)
{
    // 守卫组里的治疗小怪，控制优先分给它们（普通/英雄 entry）。
    TrashCcRegisterHealerEntries({ NPC_CRYSTALLINE_TENDER, NPC_CRYSTALLINE_TENDER_HEROIC,
                                   NPC_MAGE_HUNTER_INITIATE, NPC_MAGE_HUNTER_INITIATE_HEROIC,
                                   NPC_HORDE_CLERIC, NPC_HORDE_CLERIC_HEROIC,
                                   NPC_ALLIANCE_CLERIC, NPC_ALLIANCE_CLERIC_HEROIC,
                                   // Not a healer, but killed first for the same reason: a Chaotic Rift keeps
                                   // summoning Mana-Wraiths into the pack until it dies (no crowd control lands on it).
                                   NPC_CHAOTIC_RIFT, NPC_CHAOTIC_RIFT_HEROIC });
}

void WotlkDungeonNexStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    // Horde Commander (Alliance N)/Commander Kolurg (Alliance H)
    // or
    // Alliance Commander (Horde N)/Commander Stoutbeard (Horde H)
    triggers.push_back(new TriggerNode("faction commander whirlwind",
        { NextAction("move from whirlwind", ACTION_MOVE + 5) }));

    // Frightening Shout can send the tank and melee into separate packs.
    triggers.push_back(new TriggerNode("nexus commander tremor",
        { NextAction("approach commander for tremor", ACTION_HIGH + 6), NextAction("tremor totem", ACTION_HIGH + 5) }));

    // Grand Magus Telestra
    triggers.push_back(new TriggerNode("telestra firebomb",
        { NextAction("firebomb spread", ACTION_MOVE + 5) }));
    triggers.push_back(new TriggerNode("telestra split phase",
        { NextAction("telestra split target", ACTION_RAID + 1) }));

    // Anomalus
    triggers.push_back(new TriggerNode("chaotic rift",
        { NextAction("chaotic rift target", ACTION_RAID + 1) }));

    // Ormorok the Tree-Shaper
    // Tank trigger to stack inside boss. Can also add return action to prevent boss repositioning
    // if it becomes too much of a problem. He usually dies before he's up against a wall though
    triggers.push_back(new TriggerNode("ormorok spikes",
        { NextAction("dodge spikes", ACTION_MOVE + 5) }));
    // Non-tank trigger to stack. Avoiding the spikes at range is.. harder than it seems.
    triggers.push_back(new TriggerNode("ormorok stack",
        { NextAction("dodge spikes", ACTION_MOVE + 5) }));

    // 前置守卫组的清怪控制链：共享实现在 TrashCcPullStrategy（MarkRtiStrategy.h），这里只是挂上。
    TrashCcPullStrategy::InitTriggers(triggers);

    triggers.push_back(new TriggerNode("intense cold",
        { NextAction("intense cold jump", ACTION_MOVE + 5) }));
    // Flank dragon positioning
    triggers.push_back(new TriggerNode("keristrasza positioning",
        { NextAction("rear flank", ACTION_MOVE + 4) }));
}

void WotlkDungeonNexStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new FactionCommanderMultiplier(botAI));
    multipliers.push_back(new TelestraMultiplier(botAI));
    multipliers.push_back(new AnomalusMultiplier(botAI));
    multipliers.push_back(new OrmorokMultiplier(botAI));
    multipliers.push_back(new NexusNoKnockbackMultiplier(botAI));
}
