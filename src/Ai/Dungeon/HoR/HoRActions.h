/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HORACTIONS_H
#define PLAYERBOTS_HORACTIONS_H

#include "MovementActions.h"

class HoREscapeKeepUpAction : public MovementAction
{
public:
    HoREscapeKeepUpAction(PlayerbotAI* ai) : MovementAction(ai, "hor escape keep up") {}
    bool Execute(Event event) override;
};

class HoREscapeFormationAction : public MovementAction
{
public:
    HoREscapeFormationAction(PlayerbotAI* ai) : MovementAction(ai, "hor escape formation") {}
    bool Execute(Event event) override;
};

// Interrupt a witch doctor's volley whatever the bot is attacking: the class interrupts only watch the current target,
// which during the escape is mostly an abomination or a ghoul (hor g219c: 27-69 volleys landed a run, ~10 interrupts).
class HoRInterruptVolleyAction : public Action
{
public:
    HoRInterruptVolleyAction(PlayerbotAI* ai) : Action(ai, "hor interrupt volley") {}
    bool Execute(Event event) override;
};

// Step to the back of the abomination facing the bot, in melee contact with it; ranged and healers step out of reach.
class HoRRangedToTankAction : public MovementAction
{
public:
    HoRRangedToTankAction(PlayerbotAI* ai) : MovementAction(ai, "hor ranged to tank") {}
    bool Execute(Event event) override;
};

class HoRMarkCasterAction : public Action
{
public:
    HoRMarkCasterAction(PlayerbotAI* ai) : Action(ai, "hor mark caster") {}
    bool Execute(Event event) override;
};

class HoRAbominationBehindAction : public MovementAction
{
public:
    HoRAbominationBehindAction(PlayerbotAI* ai) : MovementAction(ai, "hor abomination behind") {}
    bool Execute(Event event) override;

private:
    bool MeleeToBack();
};

class HoRTankGatherAction : public MovementAction
{
public:
    HoRTankGatherAction(PlayerbotAI* ai) : MovementAction(ai, "hor tank gather") {}
    bool Execute(Event event) override;
};

class HoRWaveStackAction : public MovementAction
{
public:
    HoRWaveStackAction(PlayerbotAI* ai) : MovementAction(ai, "hor wave stack") {}
    bool Execute(Event event) override;
};

#endif
