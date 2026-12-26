/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ENEMYHEALERTARGETVALUE_H
#define PLAYERBOTS_ENEMYHEALERTARGETVALUE_H

#include <unordered_set>

#include "NamedObjectContext.h"
#include "Value.h"

class Player;
class PlayerbotAI;
class Spell;
class Unit;

// Not one already in flight: a missile stays the current spell until it lands.
bool IsBeingCast(Spell const* cast);

// As Spell::EffectInterruptCast tests it.
bool CanBeInterrupted(Spell const* cast);

// How much an interrupt on what this enemy is casting now is worth, if it can stop it. Ordinary: a small hit.
// Heavy: an enemy buff, or a hit for 30% or more of the health its victim has left. Control: a heal, or a fear,
// polymorph, stun, charm or silence on the party.
enum class CastThreat : uint8
{
    Ordinary,
    Heavy,
    Control
};

CastThreat GetCastThreat(Player* bot, Unit* caster);

// The enemy in reach whose cast is most worth the interrupt (qualifier: the interrupt), the current target first among
// equals; none for ordinary casts. The name is from when it only looked for healers.
class EnemyHealerTargetValue : public UnitCalculatedValue, public Qualified
{
public:
    EnemyHealerTargetValue(PlayerbotAI* botAI) : UnitCalculatedValue(botAI, "enemy healer target") {}

protected:
    Unit* Calculate() override;
};

// True while an enemy that has been seen casting control or a heal that the qualifier stops is in its reach: the
// interrupt is kept for that, not spent on its or its friends' small bolts. The bot remembers the creatures it has met.
// Has to be asked every tick to see their casts.
class ControlCasterInFightValue : public BoolCalculatedValue, public Qualified
{
public:
    ControlCasterInFightValue(PlayerbotAI* botAI) : BoolCalculatedValue(botAI, "control caster in fight") {}

protected:
    bool Calculate() override;

private:
    std::unordered_set<uint32> known;
};

// The enemy to take a dispellable buff off (qualifier: "<dispel type> <spell>"): the current target if it has one,
// else (not for healers) the nearest attacker in spell range and sight that has one - a player purges every Runecaster's Rune of Flame in a
// pull, not only the one the group is killing.
class AttackerToDispelValue : public UnitCalculatedValue, public Qualified
{
public:
    AttackerToDispelValue(PlayerbotAI* botAI) : UnitCalculatedValue(botAI, "attacker to dispel") {}

protected:
    Unit* Calculate() override;
};

#endif
