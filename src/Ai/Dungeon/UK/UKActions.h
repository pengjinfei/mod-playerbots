/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_UKACTIONS_H
#define PLAYERBOTS_UKACTIONS_H

#include "AttackAction.h"
#include "MovementActions.h"

class AttackFrostTombAction : public AttackAction
{
public:
    AttackFrostTombAction(PlayerbotAI* botAI) : AttackAction(botAI, "attack frost tomb") {}
    bool Execute(Event event) override;
    bool isUseful() override;
};

class AttackDalronnAction : public AttackAction
{
public:
    AttackDalronnAction(PlayerbotAI* botAI) : AttackAction(botAI, "attack dalronn") {}
    bool Execute(Event event) override;
};

class IngvarGetBehindAction : public MovementAction
{
public:
    IngvarGetBehindAction(PlayerbotAI* botAI, std::string const& name = "ingvar get behind") : MovementAction(botAI, name) {}
    bool Execute(Event event) override;

protected:
    bool MoveBehind(Unit* boss, MovementPriority priority, char const* reason);
};

class IngvarDodgeSmashAction : public IngvarGetBehindAction
{
public:
    IngvarDodgeSmashAction(PlayerbotAI* botAI) : IngvarGetBehindAction(botAI, "ingvar dodge smash") {}
    bool Execute(Event event) override;
    bool isUseful() override;
};

class IngvarEvadeDarkSmashAction : public IngvarGetBehindAction
{
public:
    IngvarEvadeDarkSmashAction(PlayerbotAI* botAI) : IngvarGetBehindAction(botAI, "ingvar evade dark smash") {}
    bool Execute(Event event) override;
    bool isUseful() override;
    bool isPossible() override;
};

class IngvarClearContactAction : public IngvarGetBehindAction
{
public:
    IngvarClearContactAction(PlayerbotAI* ai) : IngvarGetBehindAction(ai, "ingvar clear contact") {}
    bool Execute(Event event) override;
    bool isUseful() override;
};

class IngvarKeepRangeAction : public IngvarGetBehindAction
{
public:
    IngvarKeepRangeAction(PlayerbotAI* ai) : IngvarGetBehindAction(ai, "ingvar keep range") {}
    bool Execute(Event event) override;
    bool isUseful() override;
};

class IngvarSpreadAction : public MovementAction
{
public:
    IngvarSpreadAction(PlayerbotAI* ai) : MovementAction(ai, "ingvar spread") {}
    bool Execute(Event event) override;
    bool isUseful() override;
};

// 视线恢复：后排看不见主坦时，绕开挡住视线的柱子——而不是跑到坦克身上去。
// 这条动作必须排在散开/保持距离之上（是它们把人挪进柱子影里的），
// 又必须排在躲猛击/躲斧之下（那两条是即时致命伤害）。
class IngvarRegainLosAction : public MovementAction
{
public:
    IngvarRegainLosAction(PlayerbotAI* ai) : MovementAction(ai, "ingvar regain los") {}
    bool Execute(Event event) override;
    bool isUseful() override;
};

class IngvarAvoidShadowAxeAction : public MovementAction
{
public:
    IngvarAvoidShadowAxeAction(PlayerbotAI* ai) : MovementAction(ai, "ingvar avoid shadow axe") {}
    bool Execute(Event event) override;
    bool isUseful() override;

private:
    // Diagnostic-only: log the 20 yd trigger / 12 yd execution threshold once per axe.
    ObjectGuid _lastLoggedAxe;
};

// Out of the drake's breath cone (and, for members that do not need melee contact, out of its Knock Away ring): the
// drake's flank or rear, 90-150 deg off its facing.
class UkProtoDrakeRearFlankAction : public RearFlankAction
{
public:
    UkProtoDrakeRearFlankAction(PlayerbotAI* ai)
        : RearFlankAction(ai, 0.0f, ANGLE_90_DEG, float(M_PI) * 5.0f / 6.0f, "uk proto-drake rear flank") {}

    Unit* GetTarget() override;
    bool isUseful() override { return GetTarget() != nullptr; }
    bool Execute(Event event) override;
};

#endif
