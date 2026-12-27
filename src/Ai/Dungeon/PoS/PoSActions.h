/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_POSACTIONS_H
#define PLAYERBOTS_POSACTIONS_H

#include "AttackAction.h"
#include "MovementActions.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "PoSTriggers.h"
#include "Position.h"

Position const ICKANDKRICK_TANK_POSITION = Position(816.8508f, 102.331505f, 509.1586f);

class IckAndKrickAction : public AttackAction
{
public:
    IckAndKrickAction(PlayerbotAI* botAI) : AttackAction(botAI, "ick and krick") {}
    bool Execute(Event event) override;

    bool TankPosition(Unit* boss);
    bool Pursuit(bool pursuit, Unit* boss);
    bool PoisonNova(bool poisonNova, Unit* boss);
    bool ExplosiveBarrage(Unit* boss);
};

class GarfrostHideBehindRockAction : public MovementAction
{
public:
    GarfrostHideBehindRockAction(PlayerbotAI* ai) : MovementAction(ai, "garfrost hide behind rock") {}
    bool Execute(Event event) override;
};

class HoarfrostAction : public MovementAction
{
public:
    HoarfrostAction(PlayerbotAI* botAI) : MovementAction(botAI, "hoarfrost") {}
    bool Execute(Event event) override;
};

class GlacialStrikeAction : public Action
{
public:
    GlacialStrikeAction(PlayerbotAI* botAI) : Action(botAI, "glacial strike") {}
    bool Execute(Event event) override;
};

class DeepFreezeAction : public MovementAction
{
public:
    DeepFreezeAction(PlayerbotAI* botAI) : MovementAction(botAI, "garfrost deep freeze") {}
    bool Execute(Event event) override;
};

class FreezingCircleAction : public MovementAction
{
public:
    FreezingCircleAction(PlayerbotAI* ai) : MovementAction(ai, "freezing circle") {}
    bool Execute(Event event) override;
};

class AttackColdwraithAction : public AttackAction
{
public:
    AttackColdwraithAction(PlayerbotAI* botAI) : AttackAction(botAI, "attack coldwraith") {}
    bool Execute(Event event) override;
};

class KrickToxicWasteAction : public MovementAction
{
public:
    KrickToxicWasteAction(PlayerbotAI* botAI) : MovementAction(botAI, "krick toxic waste") {}
    bool Execute(Event event) override;
};

class OverlordsBrandAction : public Action
{
public:
    OverlordsBrandAction(PlayerbotAI* botAI) : Action(botAI, "stop for overlords brand") {}
    bool Execute(Event event) override;
};

class NecrolyteCastAction : public Action
{
public:
    NecrolyteCastAction(PlayerbotAI* botAI) : Action(botAI, "interrupt necrolyte") {}
    bool Execute(Event event) override;
};

class CollapsingIcicleAction : public MovementAction
{
public:
    CollapsingIcicleAction(PlayerbotAI* botAI) : MovementAction(botAI, "collapsing icicle") {}
    bool Execute(Event event) override;
};

class RimefangIcyBlastAction : public MovementAction
{
public:
    RimefangIcyBlastAction(PlayerbotAI* botAI) : MovementAction(botAI, "rimefang icy blast") {}
    bool Execute(Event event) override;
};

class TyrannusAction : public AttackAction
{
public:
    TyrannusAction(PlayerbotAI* botAI) : AttackAction(botAI, "tyrannus") {}
    bool Execute(Event event) override;

    bool RangedSpread(bool rangedSpread);
    bool KeepOutOfSlaveFight();
    bool ApproachAroundPatches(Unit* boss);
    bool DragOffPatches(Unit* boss);

private:
    uint32 iceWaitStartMs = 0;
    uint32 iceWaitLastMs = 0;
};
#endif
