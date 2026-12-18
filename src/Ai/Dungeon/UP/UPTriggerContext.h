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
        creators["wolf fixate"] = &WotlkDungeonUPTriggerContext::wolf_fixate;
        creators["wolf fixate on priest"] = &WotlkDungeonUPTriggerContext::wolf_fixate_on_priest;
        creators["wolf fixate on rogue"] = &WotlkDungeonUPTriggerContext::wolf_fixate_on_rogue;
        creators["wolf fixate on priest hurt"] = &WotlkDungeonUPTriggerContext::wolf_fixate_on_priest_hurt;
        creators["ymirjar berserker tremor"] = &WotlkDungeonUPTriggerContext::berserker_tremor;
        creators["ymiron bane"] = &WotlkDungeonUPTriggerContext::bane;
        creators["ymiron bane step out"] = &WotlkDungeonUPTriggerContext::bane_step_out;
        creators["skadi tank pack"] = &WotlkDungeonUPTriggerContext::skadi_tank_pack;
        creators["skadi hold back"] = &WotlkDungeonUPTriggerContext::skadi_hold_back;
        creators["svala ritual heal spot"] = &WotlkDungeonUPTriggerContext::svala_ritual_heal_spot;
        creators["svala channeler no cover"] = &WotlkDungeonUPTriggerContext::svala_channeler_no_cover;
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
    static Trigger* wolf_fixate(PlayerbotAI* botAI) { return new WolfFixateTrigger(botAI); }
    static Trigger* wolf_fixate_on_priest(PlayerbotAI* botAI) { return new WolfFixateOnPriestTrigger(botAI); }
    static Trigger* wolf_fixate_on_rogue(PlayerbotAI* botAI) { return new WolfFixateOnRogueTrigger(botAI); }
    static Trigger* wolf_fixate_on_priest_hurt(PlayerbotAI* botAI)
    {
        return new WolfFixateOnPriestHurtTrigger(botAI);
    }
    static Trigger* berserker_tremor(PlayerbotAI* botAI) { return new BerserkerTremorTrigger(botAI); }
    static Trigger* bane(PlayerbotAI* botAI) { return new YmironBaneTrigger(botAI); }
    static Trigger* bane_step_out(PlayerbotAI* botAI) { return new YmironBaneStepOutTrigger(botAI); }
    static Trigger* skadi_tank_pack(PlayerbotAI* botAI) { return new SkadiTankPackTrigger(botAI); }
    static Trigger* skadi_hold_back(PlayerbotAI* botAI) { return new SkadiHoldBackTrigger(botAI); }
    static Trigger* svala_ritual_heal_spot(PlayerbotAI* botAI) { return new SvalaRitualHealSpotTrigger(botAI); }
    static Trigger* svala_channeler_no_cover(PlayerbotAI* botAI) { return new SvalaChannelerNoCoverTrigger(botAI); }
};

#endif
