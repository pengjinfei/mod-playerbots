/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_UPACTIONS_H
#define PLAYERBOTS_UPACTIONS_H

#include "AttackAction.h"
#include "MovementActions.h"

class AvoidFreezingCloudAction : public MovementAction
{
public:
    AvoidFreezingCloudAction(PlayerbotAI* botAI) : MovementAction(botAI, "avoid freezing cloud") {}
    bool Execute(Event event) override;
};

class AvoidSkadiWhirlwindAction : public MovementAction
{
public:
    AvoidSkadiWhirlwindAction(PlayerbotAI* botAI) : MovementAction(botAI, "avoid skadi whirlwind") {}
    bool Execute(Event event) override;
};

// Bane reflects every hit on King Ymiron as shadow damage to the whole group. The generic "drop target" only clears
// the target value, leaves melee auto-attack swinging and is itself an AttackAction that the Bane multiplier blocks.
// Cross to the half of the corridor Grauf's breath pass does not cover.
class SkadiBreathSideAction : public MovementAction
{
public:
    SkadiBreathSideAction(PlayerbotAI* ai) : MovementAction(ai, "skadi breath side") {}
    bool Execute(Event event) override;
};

class SkadiHarpoonPickupAction : public MovementAction
{
public:
    SkadiHarpoonPickupAction(PlayerbotAI* ai) : MovementAction(ai, "skadi harpoon pickup") {}
    bool Execute(Event event) override;
};

// Carry the harpoon to the nearest Harpoon Launcher and use it on the launcher while Grauf hovers at the east end.
class SkadiHarpoonLaunchAction : public MovementAction
{
public:
    SkadiHarpoonLaunchAction(PlayerbotAI* ai) : MovementAction(ai, "skadi harpoon launch") {}
    bool Execute(Event event) override;
};

class SkadiHoldBackAction : public MovementAction
{
public:
    SkadiHoldBackAction(PlayerbotAI* ai) : MovementAction(ai, "skadi hold back") {}
    bool Execute(Event event) override;
};

class SvalaChannelerStopAction : public Action
{
public:
    SvalaChannelerStopAction(PlayerbotAI* ai) : Action(ai, "svala channeler stop") {}
    bool Execute(Event event) override;
};

class SvalaRitualHealSpotAction : public MovementAction
{
public:
    SvalaRitualHealSpotAction(PlayerbotAI* ai) : MovementAction(ai, "svala ritual heal spot") {}
    bool Execute(Event event) override;
};

class SkadiTankPullNextAction : public AttackAction
{
public:
    SkadiTankPullNextAction(PlayerbotAI* ai) : AttackAction(ai, "skadi tank pull next") {}
    bool Execute(Event event) override;
};

class SkadiTankLandedAction : public AttackAction
{
public:
    SkadiTankLandedAction(PlayerbotAI* ai) : AttackAction(ai, "skadi tank landed") {}
    bool Execute(Event event) override;
};

class YmironBaneStepOutAction : public MovementAction
{
public:
    YmironBaneStepOutAction(PlayerbotAI* ai) : MovementAction(ai, "ymiron bane step out") {}
    bool Execute(Event event) override;
};

class YmironBaneStopAttackAction : public Action
{
public:
    YmironBaneStopAttackAction(PlayerbotAI* ai) : Action(ai, "ymiron bane stop attack") {}
    bool Execute(Event event) override;
    bool isUseful() override;
};

// The paladin's two answers to a wolf fixated on the priest or the mage (see FixatingWolf): the stun first.
class WolfFixateStunAction : public Action
{
public:
    WolfFixateStunAction(PlayerbotAI* ai) : Action(ai, "wolf fixate stun") {}
    bool Execute(Event event) override;
    bool isUseful() override;
};

// Hand of Protection, five minutes of cooldown, is the priest's alone: the mage has Ice Block.
class WolfFixateProtectAction : public Action
{
public:
    WolfFixateProtectAction(PlayerbotAI* ai) : Action(ai, "wolf fixate protect") {}
    bool Execute(Event event) override;
    bool isUseful() override;
};

#endif
