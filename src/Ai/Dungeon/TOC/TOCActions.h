/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_TOCACTIONS_H
#define PLAYERBOTS_TOCACTIONS_H

#include "AttackAction.h"
#include "GenericSpellActions.h"
#include "MovementActions.h"
#include "ObjectGuid.h"
#include "Position.h"

class ToCLanceAction : public AttackAction
{
public:
    ToCLanceAction(PlayerbotAI* botAI) : AttackAction(botAI, "toc lance") {}
    bool Execute(Event event) override;
};

class ToCUELanceAction : public AttackAction
{
public:
    ToCUELanceAction(PlayerbotAI* botAI) : AttackAction(botAI, "toc ue lance") {}
    bool Execute(Event event) override;
};

class ToCMountedAction : public MovementAction
{
public:
    ToCMountedAction(PlayerbotAI* botAI, std::string const name = "toc mounted")
        : MovementAction(botAI, name) {}
    bool Execute(Event event) override;

private:
    enum JoustMove : uint8
    {
        JOUST_MOVE_NONE,
        JOUST_MOVE_FLEE,
        JOUST_MOVE_KITE,
        JOUST_MOVE_APPROACH
    };

    void ScanArena(std::vector<Unit*>& hostiles, std::vector<Unit*>& walking);
    Unit* FindJoustTarget(std::vector<Unit*>& hostiles);
    Unit* FindTrampleTarget(std::vector<Unit*>& walking);
    std::vector<ObjectGuid> MountedRiders(bool tramplersOnly);
    size_t RiderLane(std::vector<ObjectGuid> const& riders);
    uint32 JoustSpellId(Unit* vehicleBase, uint8 slot);
    bool CastJoustSpell(uint32 spellId, Unit* target);
    bool AimAndCast(Unit* vehicleBase, uint32 spellId, Unit* target);
    bool DelaysCharge(Unit* vehicleBase, uint32 spellId, uint32 chargeWait);
    bool CastDefend(Unit* vehicleBase, uint8 belowStacks, uint32 chargeWait);
    bool RefreshDefend(Unit* vehicleBase, uint32 now);
    bool UseFillers(Unit* vehicleBase, Unit* target, float dist, uint32 chargeWait);
    bool ChargeCycle(Unit* vehicleBase, Unit* target, std::vector<Unit*> const& hostiles, float dist, uint32 now);
    void FleeDestination(Unit* target, std::vector<Unit*> const& hostiles, float& x, float& y);
    bool StartFlee(Unit* target, std::vector<Unit*> const& hostiles, uint32 now);
    void KiteDestination(Unit* target, float& x, float& y);
    bool Kite(Unit* vehicleBase, Unit* target, uint32 now);
    bool Approach(Unit* vehicleBase, Unit* target, uint32 now);
    bool KeepMoving(Unit* vehicleBase, JoustMove mode, uint32 now);
    bool MoveJoust(JoustMove mode, float x, float y, uint32 now);

    ObjectGuid spellIdsBase;
    uint32 spellIds[4] = {};
    Position moveDest;
    JoustMove moveMode = JOUST_MOVE_NONE;
    uint32 moveRefreshAt = 0;
    int8 kiteDir = 0;
    uint32 fleeUntil = 0;
    uint32 fleeBlockedUntil = 0;
    uint32 idleUntil = 0;
    uint32 defendCheckAt = 0;
};

class ToCMountAction : public MovementAction
{
public:
    ToCMountAction(PlayerbotAI* botAI, std::string const name = "toc mount")
        : MovementAction(botAI, name) {}
    bool Execute(Event event) override;
    bool EnterVehicle(Unit* vehicleBase, bool moveIfFar);
    static Unit* FindMount(PlayerbotAI* botAI);
};

class ToCEadricAction : public MovementAction
{
public:
    ToCEadricAction(PlayerbotAI* botAI, std::string const name = "toc eadric")
        : MovementAction(botAI, name) {}
    bool Execute(Event event) override;
};

// Reflective Shield sends a share of every hit back to the attacker (heroic run1211: 884 reflected hits, 152k
// damage) while her Memory, the add she summons at the same moment, is left alone. Move off her onto the Memory
// while it lives; the shield has to be broken on her afterwards.
class ToCPaletressShieldAction : public AttackAction
{
public:
    ToCPaletressShieldAction(PlayerbotAI* botAI) : AttackAction(botAI, "toc paletress shield") {}
    bool Execute(Event event) override;
    bool isUseful() override;
};

class ToCMemoryTremorTotemAction : public Action
{
public:
    ToCMemoryTremorTotemAction(PlayerbotAI* botAI) : Action(botAI, "toc memory tremor totem") {}
    bool Execute(Event event) override;
};

// Pain Suppression on the member Marked For Death. The generic "protect party member" never picks it: it wants raw
// health under 30% and a melee attacker, and the mark's damage is the Black Knight's area Death's Bite.
class ToCProtectMarkedAction : public CastSpellAction
{
public:
    ToCProtectMarkedAction(PlayerbotAI* botAI) : CastSpellAction(botAI, "pain suppression") {}
    std::string const getName() override { return "toc protect marked"; }
    Unit* GetTarget() override;
    bool isUseful() override;
};

// Paladin cover for a marked member that nothing else protected (a shaman or priest, or Pain Suppression on cooldown
// after the same member was marked twice running: toc-1208j realm 1 and 3).
// Paletress: Holy Fire (2.5k + a 3-4k DoT) goes to a random player within 30 yd. Two healer deaths were Holy Fire plus
// back-to-back Smites (toc-1208h realm 4, which started that wipe; toc-1208n realm 5: 19k in 2.6 s at 24 yd). The
// healer stands 34 yd off her; the tank stays next to her or her Memory, within heal range.
class ToCPaletressRangeAction : public MovementAction
{
public:
    ToCPaletressRangeAction(PlayerbotAI* botAI) : MovementAction(botAI, "toc paletress range") {}
    bool Execute(Event event) override;
};

// Grand champions on foot: ranged and the healer fought 3-7 yd from them against the north wall, inside Blast Wave
// (10 yd), Bladestorm and Fan of Knives (8 yd), and the warrior Intercepts anyone 8-25 yd away every 7 s (its hits on
// the Intercepted mage/shaman were 12-16k a fight). Stand 28 yd off, towards the arena centre.
class ToCChampionSpreadAction : public MovementAction
{
public:
    ToCChampionSpreadAction(PlayerbotAI* botAI) : MovementAction(botAI, "toc champion spread") {}
    bool Execute(Event event) override;
};

// Bladestorm was the largest champion-fight damage on non-tanks (rogue 20.6k a fight on average, casters 8-13k when it
// Intercepted them), more than the rogue's 18.5k; in a 1 s overlap with Blast Wave and Fan of Knives it killed.
class ToCAvoidBladestormAction : public MovementAction
{
public:
    ToCAvoidBladestormAction(PlayerbotAI* botAI) : MovementAction(botAI, "toc avoid bladestorm") {}
    bool Execute(Event event) override;
};

// The marked member's own fastest heal on itself; no spell for a class without one.
class ToCMarkedSelfHealAction : public CastSpellAction
{
public:
    ToCMarkedSelfHealAction(PlayerbotAI* botAI);
    std::string const getName() override { return "toc marked self heal"; }
    std::string const GetTargetName() override { return "self target"; }
    bool isUseful() override;
    bool isPossible() override;
};

class ToCSacrificeMarkedAction : public CastSpellAction
{
public:
    ToCSacrificeMarkedAction(PlayerbotAI* botAI) : CastSpellAction(botAI, "hand of sacrifice") {}
    std::string const getName() override { return "toc sacrifice marked"; }
    Unit* GetTarget() override;
    bool isUseful() override;
};

class ToCDivineSacrificeMarkedAction : public CastSpellAction
{
public:
    ToCDivineSacrificeMarkedAction(PlayerbotAI* botAI) : CastSpellAction(botAI, "divine sacrifice") {}
    std::string const getName() override { return "toc divine sacrifice marked"; }
    std::string const GetTargetName() override { return "self target"; }
    bool isUseful() override;
};
#endif
