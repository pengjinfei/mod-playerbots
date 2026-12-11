/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HORMULTIPLIERS_H
#define PLAYERBOTS_HORMULTIPLIERS_H

#include "Multiplier.h"

// Falric's and Marwyn's waves: hold Heroism/Bloodlust for the boss instead of the first wave of spirits.
class HoRHoldHeroismForBossMultiplier : public Multiplier
{
public:
    HoRHoldHeroismForBossMultiplier(PlayerbotAI* ai) : Multiplier(ai, "hor hold heroism for boss") {}

    float GetValue(Action* action) override;
};

// Escape walls: the tank does not walk onto ranged or healers to reach a target there; abominations follow him and
// their Cleave jumps 10 yd round him (hor w219b realm 5: reach melee and tank assist took him onto the mage, wipe).
class HoRTankKeepOffRangedMultiplier : public Multiplier
{
public:
    HoRTankKeepOffRangedMultiplier(PlayerbotAI* ai) : Multiplier(ai, "hor tank keep off ranged") {}

    float GetValue(Action* action) override;
};

// Escape walls: melee do not reach a target standing where another abomination's Cleave jumps; going for it took the
// rogue in and out of their fronts every second until it killed him (hor w219 realm 3, y219 realm 1).
class HoRMeleeKeepOutOfCleaveMultiplier : public Multiplier
{
public:
    HoRMeleeKeepOutOfCleaveMultiplier(PlayerbotAI* ai) : Multiplier(ai, "hor melee keep out of cleave") {}

    float GetValue(Action* action) override;
};

// Waves and escape: no area spell while any add in reach is not held by the tank (its threat on us 80% of his, or he
// has none yet), as players wait for the tank before area damage. A mage's Blizzard on a wall's fresh summons took all
// four off the tank at once and killed her in a second (hor af219b realm 3); a mage was the adds' top threat 350-430
// add-seconds a batch, a shaman about 160 (hor ae219-af219b). In the waves her Blizzard put two footmen on her, 19k in
// one second (hor ag219 realm 7). Single-target damage holds the same way on its target, the skull excepted (kill it
// first) and interrupts: a shaman's 5.4k on a fresh abomination the tank had 1.9k on brought it to him (hor ah219
// realm 5). The shared "threat" strategy does this, but these bots run without it.
constexpr float HOR_AREA_THREAT_ROOM = 10000.0f;  // a Blizzard channel or a Flamestrike on one add, ilvl 219

class HoRHoldThreatForTankMultiplier : public Multiplier
{
public:
    HoRHoldThreatForTankMultiplier(PlayerbotAI* ai) : Multiplier(ai, "hor hold threat for tank") {}

    float GetValue(Action* action) override;
};

#endif
