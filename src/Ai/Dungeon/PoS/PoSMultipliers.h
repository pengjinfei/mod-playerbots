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

#endif
