/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_TOCMULTIPLIERS_H
#define PLAYERBOTS_TOCMULTIPLIERS_H

#include "Multiplier.h"

// While Paletress's Reflective Shield is up and her Memory is alive, nothing may attack or cast at her.
class PaletressShieldMultiplier : public Multiplier
{
public:
    PaletressShieldMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "paletress shield") {}
    float GetValue(Action* action) override;

private:
    bool _memoryCalled = false;  // her shield has been seen this fight: the 25% stun is behind the group
};

// Heroism/Bloodlust only for Paletress's Memory or the Black Knight.
class ToCHeroismMultiplier : public Multiplier
{
public:
    ToCHeroismMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "toc heroism") {}
    float GetValue(Action* action) override;
};

class ToCJoustMultiplier : public Multiplier
{
public:
    ToCJoustMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "toc joust") {}
    float GetValue(Action* action) override;

private:
    bool SpareMountNearby();

    uint32 mountCheckAt = 0;
    bool spareMount = false;
};

#endif
