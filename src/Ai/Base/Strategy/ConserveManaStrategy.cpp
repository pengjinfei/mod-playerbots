/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "ConserveManaStrategy.h"
#include "GenericSpellActions.h"
#include "PartyMemberToHeal.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"

// float ConserveManaMultiplier::GetValue(Action* action)
// {
//     if (!action)
//         return 1.0f;

//     uint8 health = AI_VALUE2(uint8, "health", "self target");
//     uint8 targetHealth = AI_VALUE2(uint8, "health", "current target");
//     uint8 mana = AI_VALUE2(uint8, "mana", "self target");
//     bool hasMana = AI_VALUE2(bool, "has mana", "self target");
//     bool mediumMana = hasMana && mana < sPlayerbotAIConfig.MediumMana;

//     if (health < sPlayerbotAIConfig.LowHealth)
//         return 1.0f;

//     Unit* target = AI_VALUE(Unit*, "current target");
//     if (action->GetTarget() != target)
//         return 1.0f;

//     CastSpellAction* spellAction = dynamic_cast<CastSpellAction*>(action);
//     if (!spellAction)
//         return 1.0f;

//     std::string const spell = spellAction->getName();
//     uint32 spellId = AI_VALUE2(uint32, "spell id", spell);
//     SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
//     if (!spellInfo || spellInfo->PowerType != POWER_MANA)
//         return 1.0f;

//     if (mediumMana && dynamic_cast<CastBuffSpellAction*>(action))
//         return 0.0f;

//     if (target && ((int)target->GetLevel() - (int)bot->GetLevel()) >= 0)
//         return 1.0f;

//     return 1.0f;
// }

// void ConserveManaStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
// {
//     multipliers.push_back(new ConserveManaMultiplier(botAI));
// }

float HealerAutoSaveManaMultiplier::GetValue(Action* action)
{
    uint8 mana = bot->GetPowerPct(Powers::POWER_MANA);
    if (mana > sPlayerbotAIConfig.SaveManaThreshold)
        return 1.0f;
    CastHealingSpellAction* healingAction = dynamic_cast<CastHealingSpellAction*>(action);

    if (!healingAction)
        return 1.0f;

    Unit* target = healingAction->GetTarget();
    if (!target)
        return 1.0f;
    bool isTank = target->ToPlayer() ? PlayerbotAI::IsTank(target->ToPlayer()) : false;
    uint8 health = EffectiveHealthPct(target);
    HealingManaEfficiency manaEfficiency = healingAction->manaEfficiency;
    uint8 estAmount = healingAction->estAmount;
    uint8 lossAmount = 100 - health;
    if (isTank)
    {
        estAmount /= 1.5;  // tanks have more health
        if (health >= sPlayerbotAIConfig.MediumHealth &&
            (lossAmount < estAmount || manaEfficiency <= HealingManaEfficiency::MEDIUM))
            return 0.0f;
        if (health >= sPlayerbotAIConfig.LowHealth &&
            (lossAmount < estAmount || manaEfficiency <= HealingManaEfficiency::LOW))
            return 0.0f;
    }
    else
    {
        if (health >= sPlayerbotAIConfig.MediumHealth &&
            (lossAmount < estAmount || manaEfficiency <= HealingManaEfficiency::MEDIUM))
            return 0.0f;
        // Below low health any heal goes, as for a tank: without this floor Flash Heal never went to a non-tank under
        // the mana threshold, and at 55% mana the priest shielded others while a marked mage at 14% effective health
        // died to the next Death's Bite (Trial of the Champion toc-1208e realm 1; realm 4 the priest itself; Pit of
        // Saron pos_painsup realm 4, the priest at 54% mana idle in Icy Blast down to 35% and dying).
        if (health >= sPlayerbotAIConfig.LowHealth &&
            (lossAmount < estAmount || manaEfficiency <= HealingManaEfficiency::LOW))
            return 0.0f;
    }
    return 1.0f;
}

void HealerAutoSaveManaStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new HealerAutoSaveManaMultiplier(botAI));
}
