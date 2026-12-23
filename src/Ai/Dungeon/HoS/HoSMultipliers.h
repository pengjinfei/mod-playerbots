/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HOSMULTIPLIERS_H
#define PLAYERBOTS_HOSMULTIPLIERS_H

#include "Multiplier.h"

class KrystallusMultiplier : public Multiplier
{
public:
    KrystallusMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "krystallus") {}
    float GetValue(Action* action) override;
};

class TribunalMultiplier : public Multiplier
{
public:
    TribunalMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "tribunal of ages") {}
    float GetValue(Action* action) override;
};

class MaidenMultiplier : public Multiplier
{
public:
    MaidenMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "maiden of grief") {}
    float GetValue(Action* action) override;
};

class TheurgistMultiplier : public Multiplier
{
public:
    TheurgistMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "dark rune theurgist") {}
    float GetValue(Action* action) override;
};

class SjonnirMultiplier : public Multiplier
{
public:
    SjonnirMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "sjonnir the ironshaper") {}
    float GetValue(Action* action) override;
};

#endif
