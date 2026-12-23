/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_CLEAVESPOTS_H
#define PLAYERBOTS_CLEAVESPOTS_H

#include <functional>
#include <initializer_list>
#include <vector>

#include "MovementActions.h"

class Creature;

// Keeping melee damage dealers out of the front half of cleaving adds held by somebody else. Worked out on the Lumbering
// Abominations of the Halls of Reflection (hor lpass66-68), shared with the Tribunal's protectors.
constexpr float CLEAVE_JUMP_REACH = 12.5f;  // 10 yd jump off its victim, plus their size and the 1 s samples

// Where an add in combat stands and faces to swing at its victim: now, or once it has run there.
struct Cleave
{
    Creature* attacker;
    Unit* victim;
    Position stance;
};
// Those of these entries within 40 yd on somebody else than the bot.
std::vector<Cleave> GetCleaves(Player* bot, std::initializer_list<uint32> entries);
// Whether a point is where some add's Cleave would jump to (its victim within CLEAVE_JUMP_REACH, the point in its front
// half).
bool InCleaveJump(std::vector<Cleave> const& cleaves, Position const& point);
// Where a melee stands at an add's back, and all round a target at the edge of melee range. Unchecked: fronts, bounds and
// walls are the caller's.
std::vector<Position> GetBackSpots(Player* bot, Cleave const& cleave);
std::vector<Position> GetSideSpots(Player* bot, Unit* target);
// A melee stands in some add's front, or cannot reach yet a target that is one of them or stands in a front (nobody
// took it to a custodian there: a tenth of the rogue's idle ticks in the Tribunal, hos hpass72). It then picks its own
// way to a back: judged by where they stood, the rogue was sent to the back of one still running in, across its front,
// and could not turn round for 2 s (hor lpass66 realm 8).
bool MeleeMustReposition(Player* bot, Unit* target, std::vector<Cleave> const& cleaves);

// The arc attackers take up as seen from a point.
float GetStandingArc(Position const& at, std::vector<Creature*> const& attackers);
constexpr float GATHER_ARC = 1.4f;    // two in contact leave no back free from here on
constexpr float GATHERED_ARC = 1.2f;  // the most to settle for

class MeleeToBackAction : public MovementAction
{
protected:
    MeleeToBackAction(PlayerbotAI* ai, std::string const name) : MovementAction(ai, name) {}
    // Out of the fronts, or round them to the back of its target; `inBounds` limits where it may go.
    bool MeleeToBack(std::vector<Cleave> const& cleaves, std::function<bool(Position const&)> const& inBounds);
};

#endif
