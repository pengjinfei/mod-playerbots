/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ANMULTIPLIERS_H
#define PLAYERBOTS_ANMULTIPLIERS_H

#include "Multiplier.h"

class KrikthirMultiplier : public Multiplier
{
public:
    KrikthirMultiplier(PlayerbotAI* botAI) : Multiplier(botAI, "krik'thir the gatewatcher") {}
    float GetValue(Action* action) override;
};

// Anub'arak: a fire mage at ilvl 187 (~13k mana) is out of mana by 90-120 s because it spreads Living Bomb
// over every add (19 casts / 255 s, ~720 each) and channels Blizzard (~2,400 each) / Flamestrike (~980)
// on the 7.5x-damage adds. The adds are tank-held and low on health; single-target casts are cheaper per
// kill. Zero those three actions while Anub'arak is the encounter (run 461 mana curves, 2026-09-13).
class AnubarakMageManaMultiplier : public Multiplier
{
    public:
        AnubarakMageManaMultiplier(PlayerbotAI* ai) : Multiplier(ai, "anub'arak mage mana") {}

    public:
        float GetValue(Action* action) override;
};

// 把英勇/嗜血按在最后冲刺之前不许放：共享层的 BoostTrigger 不看阶段，39 场里 17 场落在第二次潜地附近，
// 那 40 秒 boss 不可选中，急速全打在小怪身上。归零后由 AnubarakHeroismTrigger 在第三次出土后放。
class AnubarakHeroismMultiplier : public Multiplier
{
    public:
        AnubarakHeroismMultiplier(PlayerbotAI* ai) : Multiplier(ai, "anub'arak heroism") {}

    public:
        float GetValue(Action* action) override;
};

// Hadronox walks up to the upper platform and webs the tunnel doors shut once there; hit on the way, she turns on the
// group, never webs them and heals on the adds that keep coming (xd_an realm 1: a Living Bomb, Fan of Knives and
// Consecration on door adds beside her path). No splash while she walks: the script keeps her passive until then.
class HadronoxWalkMultiplier : public Multiplier
{
public:
    HadronoxWalkMultiplier(PlayerbotAI* ai) : Multiplier(ai, "hadronox walk") {}
    float GetValue(Action* action) override;
};

// Watcher Narjil's Blinding Webs disorients everyone within 30 yd, the tank too. Creatures pass over a confused victim
// (ThreatReference::ShouldBeSuppressed) and stay on their top threat only when every victim is, so the one bot that
// broke out with Every Man for Himself became the only target: two mobs left the webbed tank for the mage, dead in 2 s
// (an_merge realm 7). Not while this bot and the main tank are both webbed.
class BlindingWebsMultiplier : public Multiplier
{
public:
    BlindingWebsMultiplier(PlayerbotAI* ai) : Multiplier(ai, "blinding webs") {}
    float GetValue(Action* action) override;
};

#endif
