/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HOSACTIONS_H
#define PLAYERBOTS_HOSACTIONS_H

#include "AttackAction.h"
#include "HoSTriggers.h"
#include "PaladinActions.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "ReachTargetActions.h"
#include "MovementActions.h"

class TribunalPickupProtectorAction : public CastHandOfReckoningAction
{
public:
    TribunalPickupProtectorAction(PlayerbotAI* ai) : CastHandOfReckoningAction(ai) {}
    std::string const getName() override { return "tribunal pickup protector"; }
    Unit* GetTarget() override;
    bool Execute(Event event) override;
};

class TribunalHealerFleeAction : public FleeAction
{
public:
    TribunalHealerFleeAction(PlayerbotAI* ai) : FleeAction(ai) {}
    bool isUseful() override;
    bool Execute(Event event) override;

private:
    uint32 _lastCandidateTraceMs = 0;
};

class TribunalHealerReachToHealAction : public ReachPartyMemberToHealAction
{
public:
    TribunalHealerReachToHealAction(PlayerbotAI* ai) : ReachPartyMemberToHealAction(ai) {}
    bool Execute(Event event) override;

private:
    uint32 _lastCandidateTraceMs = 0;
};

class ShatterSpreadAction : public MovementAction
{
public:
    ShatterSpreadAction(PlayerbotAI* botAI) : MovementAction(botAI, "shatter spread") {}
    bool Execute(Event event) override;
};

class KrystallusHealerReachTankAction : public MovementAction
{
public:
    KrystallusHealerReachTankAction(PlayerbotAI* botAI) : MovementAction(botAI, "krystallus healer reach tank") {}
    bool Execute(Event event) override;
};

class AvoidLightningRingAction : public MovementAction
{
public:
    AvoidLightningRingAction(PlayerbotAI* botAI) : MovementAction(botAI, "avoid lightning ring") {}
    bool Execute(Event event) override;
};

class TribunalLosReacquireAction : public MovementAction
{
public:
    TribunalLosReacquireAction(PlayerbotAI* ai) : MovementAction(ai, "tribunal los reacquire") {}
    bool Execute(Event event) override;
};

class TribunalRangedLosRegainAction : public MovementAction
{
public:
    TribunalRangedLosRegainAction(PlayerbotAI* ai) : MovementAction(ai, "tribunal ranged los regain") {}
    bool Execute(Event event) override;
};

class TribunalFleeSearingGazeAction : public MovementAction
{
public:
    TribunalFleeSearingGazeAction(PlayerbotAI* ai) : MovementAction(ai, "tribunal flee searing gaze") {}
    bool Execute(Event event) override;

private:
    uint32 _lastCandidateTraceMs = 0;
};

#endif
