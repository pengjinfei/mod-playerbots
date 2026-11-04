/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_UPACTIONCONTEXT_H
#define PLAYERBOTS_UPACTIONCONTEXT_H

#include "NamedObjectContext.h"
#include "UPActions.h"

class WotlkDungeonUPActionContext : public NamedObjectContext<Action>
{
    public:
        WotlkDungeonUPActionContext() {
            creators["skadi breath side"] = &WotlkDungeonUPActionContext::skadi_breath_side;
            creators["avoid freezing cloud"] = &WotlkDungeonUPActionContext::avoid_freezing_cloud;
            creators["avoid skadi whirlwind"] = &WotlkDungeonUPActionContext::avoid_whirlwind;
            creators["ymiron bane stop attack"] = &WotlkDungeonUPActionContext::ymiron_bane_stop_attack;
            creators["skadi tank pull next"] = &WotlkDungeonUPActionContext::skadi_tank_pull_next;
            creators["skadi tank landed"] = &WotlkDungeonUPActionContext::skadi_tank_landed;
            creators["skadi harpoon pickup"] = &WotlkDungeonUPActionContext::skadi_harpoon_pickup;
            creators["skadi harpoon launch"] = &WotlkDungeonUPActionContext::skadi_harpoon_launch;
        }
    private:
        static Action* skadi_tank_pull_next(PlayerbotAI* botAI) { return new SkadiTankPullNextAction(botAI); }
        static Action* skadi_tank_landed(PlayerbotAI* botAI) { return new SkadiTankLandedAction(botAI); }
        static Action* skadi_harpoon_pickup(PlayerbotAI* botAI) { return new SkadiHarpoonPickupAction(botAI); }
        static Action* skadi_harpoon_launch(PlayerbotAI* botAI) { return new SkadiHarpoonLaunchAction(botAI); }
        static Action* skadi_breath_side(PlayerbotAI* botAI) { return new SkadiBreathSideAction(botAI); }
        static Action* avoid_freezing_cloud(PlayerbotAI* botAI) { return new AvoidFreezingCloudAction(botAI); }
        static Action* avoid_whirlwind(PlayerbotAI* botAI) { return new AvoidSkadiWhirlwindAction(botAI); }
        static Action* ymiron_bane_stop_attack(PlayerbotAI* botAI) { return new YmironBaneStopAttackAction(botAI); }
};

#endif
