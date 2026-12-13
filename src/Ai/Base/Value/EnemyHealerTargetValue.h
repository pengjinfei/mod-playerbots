/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ENEMYHEALERTARGETVALUE_H
#define PLAYERBOTS_ENEMYHEALERTARGETVALUE_H

#include "NamedObjectContext.h"
#include "Value.h"

class PlayerbotAI;
class Unit;

class EnemyHealerTargetValue : public UnitCalculatedValue, public Qualified
{
public:
    EnemyHealerTargetValue(PlayerbotAI* botAI) : UnitCalculatedValue(botAI, "enemy healer target") {}

protected:
    Unit* Calculate() override;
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
