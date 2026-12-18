/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_UPMULTIPLIERS_H
#define PLAYERBOTS_UPMULTIPLIERS_H

#include "Multiplier.h"

class SkadiMultiplier : public Multiplier
{
public:
    SkadiMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "skadi the ruthless") {}
    float GetValue(Action* action) override;
};

class SvalaMultiplier : public Multiplier
{
public:
    SvalaMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "svala sorrowgrave") {}
    float GetValue(Action* action) override;
};

class YmironMultiplier : public Multiplier
{
public:
    YmironMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "king ymiron") {}
    float GetValue(Action* action) override;
};

// The class keeps one earth totem (Strength of Earth) and sets it again over any other: not over the Tremor Totem
// while a Berserker is fought.
class BerserkerTremorMultiplier : public Multiplier
{
public:
    BerserkerTremorMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "ymirjar berserker tremor") {}
    float GetValue(Action* action) override;
};

#endif
