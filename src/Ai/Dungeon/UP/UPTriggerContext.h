/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_UPTRIGGERCONTEXT_H
#define PLAYERBOTS_UPTRIGGERCONTEXT_H

#include "NamedObjectContext.h"
#include "UPTriggers.h"

class WotlkDungeonUPTriggerContext : public NamedObjectContext<Trigger>
{
    public:
        WotlkDungeonUPTriggerContext()
        {
            creators["skadi breath side"] = &WotlkDungeonUPTriggerContext::skadi_breath_side;
            creators["freezing cloud"] = &WotlkDungeonUPTriggerContext::freezing_cloud;
            creators["skadi whirlwind"] = &WotlkDungeonUPTriggerContext::whirlwind;
            creators["ymiron bane"] = &WotlkDungeonUPTriggerContext::bane;
            creators["skadi tank pull next"] = &WotlkDungeonUPTriggerContext::skadi_tank_pull_next;
            creators["skadi landed"] = &WotlkDungeonUPTriggerContext::skadi_landed;
            creators["skadi harpoon pickup"] = &WotlkDungeonUPTriggerContext::skadi_harpoon_pickup;
            creators["skadi harpoon launch"] = &WotlkDungeonUPTriggerContext::skadi_harpoon_launch;
        }
    private:
        static Trigger* skadi_tank_pull_next(PlayerbotAI* botAI) { return new SkadiTankPullNextTrigger(botAI); }
        static Trigger* skadi_landed(PlayerbotAI* botAI) { return new SkadiLandedTrigger(botAI); }
        static Trigger* skadi_harpoon_pickup(PlayerbotAI* botAI) { return new SkadiHarpoonPickupTrigger(botAI); }
        static Trigger* skadi_harpoon_launch(PlayerbotAI* botAI) { return new SkadiHarpoonLaunchTrigger(botAI); }
        static Trigger* skadi_breath_side(PlayerbotAI* botAI) { return new SkadiBreathSideTrigger(botAI); }
        static Trigger* freezing_cloud(PlayerbotAI* botAI) { return new SkadiFreezingCloudTrigger(botAI); }
        static Trigger* whirlwind(PlayerbotAI* botAI) { return new SkadiWhirlwindTrigger(botAI); }
        static Trigger* bane(PlayerbotAI* botAI) { return new YmironBaneTrigger(botAI); }
};

#endif
