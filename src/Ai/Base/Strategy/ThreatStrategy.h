/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_THREATSTRATEGY_H
#define PLAYERBOTS_THREATSTRATEGY_H

#include "ObjectGuid.h"
#include "Strategy.h"

#include <unordered_map>

class PlayerbotAI;

class ThreatMultiplier : public Multiplier
{
public:
    ThreatMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "threat") {}

    float GetValue(Action* action) override;
};

// Damage dealers hold their AoE and their DoTs spread over attackers for the first seconds of each attacker, as players
// wait for the tank to build threat before opening up. A mage's Flamestrike 3.6 s into a pull and its Living Bomb on a
// Fallen Warrior the tank had not touched yet, 1.5 s in, each turned the Warriors on it; the second took Pain
// Suppression off the tank, which died in the next burst and the group wiped (Pit of Saron pos_fw r4, pos_reach r7).
// Kept per bot here: "combat start time" is only kept up with the "wait for attack" strategy.
class OpeningThreatMultiplier : public Multiplier
{
public:
    OpeningThreatMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "opening threat") {}

    float GetValue(Action* action) override;

private:
    std::unordered_map<ObjectGuid, uint32> firstSeen;  // attacker -> when this bot first weighed such a spell with it there
    uint32 combatStart = 0;
};

// A damage dealer in a five-man holds the hit that would turn the enemy from the tank on it, and stops hitting an enemy
// that has turned on it while the tank stands at it and is taking it back. The core changes victims at 110% of the
// tank's threat in melee range and at 130% outside it. An elemental shaman 5 yd from the Black Knight began a Lightning
// Bolt at 82% of the tank's threat, with another in the air, and was dead 7 seconds later (lpass1041 realm 3).
class ThreatCeilingMultiplier : public Multiplier
{
public:
    ThreatCeilingMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "threat ceiling") {}

    float GetValue(Action* action) override;

private:
    float ExpectedThreat(Unit* target, SpellInfo const* info) const;
};

class ThreatStrategy : public Strategy
{
public:
    ThreatStrategy(PlayerbotAI* botAI) : Strategy(botAI) {}

    void InitMultipliers(std::vector<Multiplier*>& multipliers) override;
    std::string const getName() override { return "threat"; }
};

class FocusMultiplier : public Multiplier
{
public:
    FocusMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "focus") {}

    float GetValue(Action* action) override;
};

class FocusStrategy : public Strategy
{
public:
    FocusStrategy(PlayerbotAI* botAI) : Strategy(botAI) {}

    void InitMultipliers(std::vector<Multiplier*>& multipliers) override;
    std::string const getName() override { return "focus"; }
};

#endif
