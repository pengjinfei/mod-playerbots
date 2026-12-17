/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HOLMULTIPLIERS_H
#define PLAYERBOTS_HOLMULTIPLIERS_H

#include "Multiplier.h"

class BjarngrimMultiplier : public Multiplier
{
public:
    BjarngrimMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "general bjarngrim") {}
    float GetValue(Action* action) override;
};

class VolkhanMultiplier : public Multiplier
{
public:
    VolkhanMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "volkhan") {}
    float GetValue(Action* action) override;
};

class IonarMultiplier : public Multiplier
{
public:
    IonarMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "ionar") {}
    float GetValue(Action* action) override;
};

// The shaman's other earth totems and Call of the Elements would put Strength of Earth back over the Tremor Totem.
class SiegebreakerTremorTotemMultiplier : public Multiplier
{
public:
    SiegebreakerTremorTotemMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "siegebreaker tremor totem") {}
    float GetValue(Action* action) override;
};

class HoLMeleeApproachMultiplier : public Multiplier
{
public:
    HoLMeleeApproachMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "hol melee approach") {}
    float GetValue(Action* action) override;
};

class HoLThreatMultiplier : public Multiplier
{
public:
    HoLThreatMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "hol opening threat") {}
    float GetValue(Action* action) override;
};

class LokenMultiplier : public Multiplier
{
public:
    LokenMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "loken") {}
    float GetValue(Action* action) override;
};

#endif
