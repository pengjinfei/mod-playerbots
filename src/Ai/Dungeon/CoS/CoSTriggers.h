/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_COSTRIGGERS_H
#define PLAYERBOTS_COSTRIGGERS_H

#include "DungeonStrategyUtils.h"
#include "Trigger.h"

class EpochRangedTrigger : public Trigger
{
public:
    EpochRangedTrigger(PlayerbotAI* botAI) : Trigger(botAI, "chrono-lord epoch ranged") {}
    bool IsActive() override;
};

#endif
