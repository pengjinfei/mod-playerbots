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
#include "CleaveSpots.h"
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

class KrystallusReachHealerAction : public MovementAction
{
public:
    KrystallusReachHealerAction(PlayerbotAI* botAI) : MovementAction(botAI, "krystallus reach healer") {}
    bool Execute(Event event) override;
    static Unit* FindHealer(PlayerbotAI* botAI);
};

class TribunalInterruptStormcallerAction : public Action
{
public:
    TribunalInterruptStormcallerAction(PlayerbotAI* botAI) : Action(botAI, "tribunal interrupt stormcaller") {}
    bool Execute(Event event) override;
};

class ConstructShortCircuitStepAction : public MovementAction
{
public:
    ConstructShortCircuitStepAction(PlayerbotAI* botAI) : MovementAction(botAI, "construct short circuit step") {}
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

class SjonnirStopAttackAction : public Action
{
public:
    SjonnirStopAttackAction(PlayerbotAI* botAI) : Action(botAI, "stop for lightning shield") {}
    bool Execute(Event event) override;
};

class TribunalReturnToHoldAction : public MovementAction
{
public:
    TribunalReturnToHoldAction(PlayerbotAI* ai) : MovementAction(ai, "tribunal return to hold") {}
    bool Execute(Event event) override;
};

class TribunalStepOutOfCleaveAction : public MovementAction
{
public:
    TribunalStepOutOfCleaveAction(PlayerbotAI* ai) : MovementAction(ai, "tribunal step out of cleave") {}
    bool Execute(Event event) override;
};

class TheurgistConeStepAsideAction : public MovementAction
{
public:
    TheurgistConeStepAsideAction(PlayerbotAI* ai) : MovementAction(ai, "theurgist cone step aside") {}
    bool Execute(Event event) override;
};

class MaidenTankIntoStormAction : public MovementAction
{
public:
    MaidenTankIntoStormAction(PlayerbotAI* ai) : MovementAction(ai, "maiden tank into storm") {}
    bool Execute(Event event) override;
};

class MaidenMeleeOutOfStormAction : public MovementAction
{
public:
    MaidenMeleeOutOfStormAction(PlayerbotAI* ai) : MovementAction(ai, "maiden melee out of storm") {}
    bool Execute(Event event) override;
};

class TribunalMeleeOutOfCleaveAction : public MeleeToBackAction
{
public:
    TribunalMeleeOutOfCleaveAction(PlayerbotAI* ai) : MeleeToBackAction(ai, "tribunal melee out of cleave") {}
    bool Execute(Event event) override;
};

class TribunalFleeDarkMatterAction : public MovementAction
{
public:
    TribunalFleeDarkMatterAction(PlayerbotAI* ai) : MovementAction(ai, "tribunal flee dark matter") {}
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
