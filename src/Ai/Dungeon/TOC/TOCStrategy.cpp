/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "TOCStrategy.h"
#include "TOCMultipliers.h"

void WotlkDungeonToCStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode("toc lance",
        { NextAction("toc lance", ACTION_RAID + 5) }));
    triggers.push_back(new TriggerNode("toc ue lance",
        { NextAction("toc ue lance", ACTION_RAID + 2) }));
    triggers.push_back(new TriggerNode("toc mount near",
        { NextAction("toc mount", ACTION_RAID + 4) }));
    triggers.push_back(new TriggerNode("toc mounted",
        { NextAction("toc mounted", ACTION_RAID + 6) }));
    triggers.push_back(new TriggerNode("toc eadric",
        { NextAction("toc eadric", ACTION_RAID + 3) }));
    triggers.push_back(new TriggerNode("toc paletress shield",
        { NextAction("toc paletress shield", ACTION_RAID + 2), NextAction("heroism", ACTION_RAID + 3),
          NextAction("bloodlust", ACTION_RAID + 3) }));
    triggers.push_back(new TriggerNode("toc memory tremor totem",
        { NextAction("toc memory tremor totem", ACTION_RAID + 4) }));
    triggers.push_back(new TriggerNode("toc paletress range",
        { NextAction("toc paletress range", ACTION_RAID + 1) }));
    triggers.push_back(new TriggerNode("toc champion spread",
        { NextAction("toc champion spread", ACTION_RAID + 1) }));
    triggers.push_back(new TriggerNode("toc bladestorm",
        { NextAction("toc avoid bladestorm", ACTION_RAID + 7) }));
    // Memory phase: the melee bleeding from Old Wounds (1.8k/s) died at 68-85% to two spells in the same second (Smite
    // 6k + Smite or Shadows of the Past 6k), three rogues in toc-1208q/r. Cloak resists those spells for 5 s.
    triggers.push_back(new TriggerNode("toc memory low", {NextAction("cloak of shadows", ACTION_EMERGENCY + 6)}));
    // Marked For Death: each Death's Bite (every 2-4 s) on the marked is 11-12k of a 16-18k ranged player. Heal through
    // it was not enough: 9 of 97 marked windows in toc-1208b..g ended in death, 5 of them the mage's. Ice Block lasts
    // the whole 10 s mark, Cloak of Shadows resists the bites for 5, Pain Suppression takes 40% off for 8.
    triggers.push_back(new TriggerNode("toc marked",
        { NextAction("ice block", ACTION_EMERGENCY + 6), NextAction("cloak of shadows", ACTION_EMERGENCY + 6) }));
    triggers.push_back(new TriggerNode("toc black knight ghost",
        { NextAction("heroism", ACTION_RAID + 3), NextAction("bloodlust", ACTION_RAID + 3) }));
    triggers.push_back(new TriggerNode("toc marked hurt", {NextAction("toc marked self heal", ACTION_EMERGENCY + 5)}));
    triggers.push_back(new TriggerNode("toc party member marked",
        { NextAction("toc protect marked", ACTION_EMERGENCY + 6),
          NextAction("toc sacrifice marked", ACTION_EMERGENCY + 6),
          NextAction("toc divine sacrifice marked", ACTION_EMERGENCY + 5) }));

}

void WotlkDungeonToCStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new ToCJoustMultiplier(botAI));
    multipliers.push_back(new PaletressShieldMultiplier(botAI));
    multipliers.push_back(new ToCHeroismMultiplier(botAI));
}
