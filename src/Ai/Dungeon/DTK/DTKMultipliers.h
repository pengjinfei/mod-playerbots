/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_DTKMULTIPLIERS_H
#define PLAYERBOTS_DTKMULTIPLIERS_H

#include "Multiplier.h"

class NovosMultiplier : public Multiplier
{
public:
    NovosMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "novos the summoner") {}
    float GetValue(Action* action) override;
};

// The shaman's other earth totems and Call of the Elements would put Strength of Earth back over the Tremor Totem.
class DredTremorTotemMultiplier : public Multiplier
{
public:
    DredTremorTotemMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "dred tremor totem") {}
    float GetValue(Action* action) override;
};

class TharonjaMultiplier : public Multiplier
{
public:
    TharonjaMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "the prophet tharon'ja") {}
    float GetValue(Action* action) override;
};

#endif
