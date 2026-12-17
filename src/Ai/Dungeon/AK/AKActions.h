/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_AKACTIONS_H
#define PLAYERBOTS_AKACTIONS_H

#include "AttackAction.h"
#include "MovementActions.h"

class AttackNadoxGuardianAction : public AttackAction
{
public:
    AttackNadoxGuardianAction(PlayerbotAI* botAI) : AttackAction(botAI, "attack nadox guardian") {}
    bool Execute(Event event) override;
};

class AttackJedogaVolunteerAction : public AttackAction
{
public:
    AttackJedogaVolunteerAction(PlayerbotAI* botAI) : AttackAction(botAI, "attack jedoga volunteer") {}
    bool Execute(Event event) override;
};

class AttackTaldaramEmbracingAction : public AttackAction
{
public:
    AttackTaldaramEmbracingAction(PlayerbotAI* ai) : AttackAction(ai, "attack taldaram embracing") {}
    bool Execute(Event event) override;
};

class AttackJedogaWorshipperAction : public AttackAction
{
public:
    AttackJedogaWorshipperAction(PlayerbotAI* ai) : AttackAction(ai, "attack jedoga worshipper") {}
    bool Execute(Event event) override;
};

class AvoidFlameSphereAction : public MovementAction
{
public:
    AvoidFlameSphereAction(PlayerbotAI* ai) : MovementAction(ai, "avoid flame sphere") {}
    bool Execute(Event event) override;
};

class AkDodgeAreaCastAction : public MovementAction
{
public:
    AkDodgeAreaCastAction(PlayerbotAI* botAI) : MovementAction(botAI, "ak dodge area cast") {}
    bool Execute(Event event) override;
};

class TwilightBackToHoldAction : public MovementAction
{
public:
    TwilightBackToHoldAction(PlayerbotAI* botAI) : MovementAction(botAI, "twilight back to hold") {}
    bool Execute(Event event) override;
};

class InterruptFlingerBlastAction : public Action
{
public:
    InterruptFlingerBlastAction(PlayerbotAI* botAI) : Action(botAI, "ak interrupt flinger blast") {}
    bool Execute(Event event) override;
};

class AvoidShadowCrashAction : public MovementAction
{
public:
    AvoidShadowCrashAction(PlayerbotAI* botAI) : MovementAction(botAI, "avoid shadow crash") {}
    bool Execute(Event event) override;
};

#endif
