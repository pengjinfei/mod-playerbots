/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_POSMULTIPLIERS_H
#define PLAYERBOTS_POSMULTIPLIERS_H

#include "Multiplier.h"

class IckAndKrickMultiplier : public Multiplier
{
public:
    IckAndKrickMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "ick and krick") {}
    float GetValue(Action* action) override;
};

// "coldwraith first" alone flapped: dps assist took the target back every other tick (pos_cwfirst realm 3, 60
// switches per bot, Coldwraiths barely hit). As AN's KrikthirMultiplier does for the watchers.
class ColdwraithMultiplier : public Multiplier
{
public:
    ColdwraithMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "coldwraith") {}
    float GetValue(Action* action) override;
};

// During Tyrannus the friendly general summons a Fallen Warrior every 3 s (up to 3) to fight the freed slaves
// (pit_of_saron.cpp EVENT_GENERAL_SUMMON_FALLEN_WARRIOR). Dps assist and area attacks pulled them onto the group:
// 13 of them in one 108 s fight, 4 of 8 runs wiped at Tyrannus (pos_noaw). Damage dealers stay on Tyrannus.
class TyrannusMultiplier : public Multiplier
{
public:
    TyrannusMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "tyrannus focus") {}
    float GetValue(Action* action) override;
};

// Branded damage dealers stop: no attack, no damage spell (see SPELL_OVERLORDS_BRAND). Tank and healer carry on.
class OverlordsBrandMultiplier : public Multiplier
{
public:
    OverlordsBrandMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "overlords brand") {}
    float GetValue(Action* action) override;
};

#endif
