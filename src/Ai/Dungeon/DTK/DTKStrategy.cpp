/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "DTKStrategy.h"
#include "DTKMultipliers.h"

void WotlkDungeonDTKStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    TrashCcPullStrategy::InitTriggers(triggers);

    // Trollgore
    triggers.push_back(new TriggerNode("corpse explode",
        { NextAction("corpse explode spread", ACTION_MOVE + 5) }));

    // Novos the Summoner
    triggers.push_back(new TriggerNode("arcane field",
        { NextAction("avoid arcane field", ACTION_MOVE + 5) }));
    triggers.push_back(new TriggerNode("arcane field",
        { NextAction("novos positioning", ACTION_MOVE + 4) }));
    triggers.push_back(new TriggerNode("arcane field",
        { NextAction("novos target priority", ACTION_NORMAL + 1) }));

    // King Dred
    triggers.push_back(new TriggerNode("dred tremor totem",
        { NextAction("dred tremor totem", ACTION_HIGH + 5) }));
    // Grievous Bite bleeds until the target is at full health, in and out of combat: heal it up to full.
    triggers.push_back(new TriggerNode("grievous bite",
        { NextAction("grievous bite reach", ACTION_RAID + 2), NextAction("grievous bite heal", ACTION_RAID + 1) }));

    //The Prophet Tharon'ja
    triggers.push_back(new TriggerNode("gift of tharon'ja",
        { NextAction("touch of life", ACTION_NORMAL + 5) }));
    triggers.push_back(new TriggerNode("gift of tharon'ja",
        { NextAction("bone armor", ACTION_NORMAL + 4) }));
    // Run ranged chars (who would normally stand at range) into melee, to dps in skeleton form
    triggers.push_back(new TriggerNode("tharon'ja out of melee",
        { NextAction("reach melee", ACTION_NORMAL + 3) }));
    // The skeleton Taunt is registered as "tharonja taunt"; plain "taunt" is the warrior's, so a paladin tank never
    // taunted after Tharon'ja's threat reset and he turned on the Slaying Strike users (0 skeleton Taunts in 9 fights,
    // 2 deaths in the skeleton phase; dtk-run-2026-12-13). Above Touch of Life and Bone Armor: the stun before the
    // gift wipes his threat list, the DoTs ticking through it hand him to a DPS, and he swings at it as the stun ends.
    // Below them the tank armoured itself first and taunted 5.6 s after the gift on average, up to 22 s (67 runs).
    triggers.push_back(new TriggerNode("gift of tharon'ja",
        { NextAction("tharonja taunt", ACTION_NORMAL + 6) }));
    triggers.push_back(new TriggerNode("gift of tharon'ja",
        { NextAction("slaying strike", ACTION_NORMAL + 2) }));
}

void WotlkDungeonDTKStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new NovosMultiplier(botAI));
    multipliers.push_back(new TharonjaMultiplier(botAI));
    multipliers.push_back(new DredTremorTotemMultiplier(botAI));
}
