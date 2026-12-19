/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_VHACTIONS_H
#define PLAYERBOTS_VHACTIONS_H

#include "AttackAction.h"
#include "MovementActions.h"

class MoveFromPortalAction : public MovementAction
{
public:
    MoveFromPortalAction(PlayerbotAI* ai, std::string const name = "move from portal") : MovementAction(ai, name) {}
    bool Execute(Event event) override;
    bool isPossible() override;

protected:
    bool MoveOff(Creature* portal, float radius, MovementPriority priority = MovementPriority::MOVEMENT_COMBAT);
};

class AwaitOffPortalAction : public MoveFromPortalAction
{
public:
    AwaitOffPortalAction(PlayerbotAI* ai) : MoveFromPortalAction(ai, "await off portal") {}
    bool Execute(Event event) override;
};

class AttackPortalKeeperAction : public AttackAction
{
public:
    AttackPortalKeeperAction(PlayerbotAI* ai) : AttackAction(ai, "attack portal keeper") {}
    bool Execute(Event event) override;
};

class OpenOnSquadAction : public MovementAction
{
public:
    OpenOnSquadAction(PlayerbotAI* ai) : MovementAction(ai, "open on squad") {}
    bool Execute(Event event) override;
};

class AttackErekemAction : public AttackAction
{
public:
    AttackErekemAction(PlayerbotAI* botAI) : AttackAction(botAI, "attack erekem") {}
    bool Execute(Event event) override;
};

class AttackIchorGlobuleAction : public AttackAction
{
public:
    AttackIchorGlobuleAction(PlayerbotAI* botAI) : AttackAction(botAI, "attack ichor globule") {}
    bool Execute(Event event) override;
};

class AttackVoidSentryAction : public AttackAction
{
public:
    AttackVoidSentryAction(PlayerbotAI* botAI) : AttackAction(botAI, "attack void sentry") {}
    bool Execute(Event event) override;
};

#endif
