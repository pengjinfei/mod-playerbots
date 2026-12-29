/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

/*
 * Ported from the CMaNGOS playerbots project (https://github.com/cmangos/playerbots), GPL v2,
 * with modifications for AzerothCore.
 * Original authors:
 *   ike3 <ike@email.org> - original author
 *   Sebastiaan Keek (mostlikely4r) <sebastiaan.keek@gmail.com>
 *   David Parra Ausina (Flekz) <davidparraausina@gmail.com>
 */

#ifndef PLAYERBOTS_PULLSTRATEGY_H
#define PLAYERBOTS_PULLSTRATEGY_H

#include "Strategy.h"
#include "Timer.h"

#include <algorithm>

class Action;
class Multiplier;
class Unit;

class PlayerbotAI;

// How far a pulling tank walks back to where it cast the pull; farther, the pull position is stale.
static constexpr float PULL_BACK_MAX_DISTANCE = 50.0f;

class PullStrategy : public Strategy
{
public:
    PullStrategy(PlayerbotAI* botAI, std::string const action, std::string const preAction = "");

    void InitTriggers(std::vector<TriggerNode*>& triggers) override;
    void InitMultipliers(std::vector<Multiplier*>& multipliers) override;
    std::string const getName() override { return "pull"; }
    std::vector<NextAction> getDefaultActions() override;
    uint32 GetType() const override { return STRATEGY_TYPE_COMBAT | STRATEGY_TYPE_NONCOMBAT; }

    static PullStrategy* Get(PlayerbotAI* botAI);
    static uint8 GetMaxPullTime() { return 15; }

    time_t GetPullStartTime() const { return pullStartTime; }
    bool IsPullPendingToStart() const { return pendingToStart; }
    bool HasPullStarted() const { return pullStartTime > 0; }
    // The pull target was first seen in combat less than this long ago: it has not had time to pick a victim or take
    // its first step. Counted from the hit, not the cast: an Avenger's Shield in flight leaves the mob out of combat.
    static uint32 GetEngageGraceMs() { return 1500; }
    void NoteEngaged()
    {
        if (!engageMs)
            engageMs = std::max<uint32>(getMSTime(), 1);
    }
    uint32 GetEngagedForMs() const { return engageMs ? getMSTimeDiff(engageMs, getMSTime()) : 0; }
    bool IsJustEngaged() const { return engageMs && GetEngagedForMs() < GetEngageGraceMs(); }

    bool CanDoPullAction(Unit* target);
    Unit* GetTarget() const;
    bool HasTarget() const;

    virtual std::string GetPullActionName() const;
    std::string GetPullActionNameFor(Unit* target);
    std::string GetSpellName() const;
    float GetRange() const;
    virtual std::string GetPreActionName() const;

    void RequestPull(Unit* target, bool resetTime = true);
    void OnPullStarted();
    void OnPullEnded();
    // Two ticks running: of 50 pulls whose target turned away on the approach and that still came off, 37 had it turn
    // for a single tick (2974 runs).
    bool WalkedOff(bool now)
    {
        walkOffTicks = now ? walkOffTicks + 1 : 0;
        return walkOffTicks >= 2;
    }

    ReactStates GetPetReactState() const { return petReactState; }
    void SetPetReactState(ReactStates reactState) { petReactState = reactState; }

private:
    void SetTarget(Unit* target);

private:
    std::string const action;
    std::string const preAction;
    bool pendingToStart = false;
    time_t pullStartTime = 0;
    uint32 engageMs = 0;
    uint32 walkOffTicks = 0;
    ReactStates petReactState = REACT_DEFENSIVE;
};

class PullMultiplier : public Multiplier
{
public:
    PullMultiplier(PlayerbotAI* botAI);

    float GetValue(Action* action) override;
};

class PossibleAddsStrategy : public Strategy
{
public:
    PossibleAddsStrategy(PlayerbotAI* botAI) : Strategy(botAI) {}

    void InitTriggers(std::vector<TriggerNode*>& triggers) override;
    std::string const getName() override { return "adds"; }
};

class PullBackStrategy : public Strategy
{
public:
    PullBackStrategy(PlayerbotAI* botAI) : Strategy(botAI) {}

    void InitTriggers(std::vector<TriggerNode*>& triggers) override;
    std::string const getName() override { return "pull back"; }
};

#endif
