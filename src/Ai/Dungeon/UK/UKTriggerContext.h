/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_UKTRIGGERCONTEXT_H
#define PLAYERBOTS_UKTRIGGERCONTEXT_H

#include "NamedObjectContext.h"
#include "UKTriggers.h"

class WotlkDungeonUKTriggerContext : public NamedObjectContext<Trigger>
{
public:
    WotlkDungeonUKTriggerContext()
    {
        creators["keleseth frost tomb"] = &WotlkDungeonUKTriggerContext::keleseth_frost_tomb;
        creators["dalronn priority"] = &WotlkDungeonUKTriggerContext::dalronn_priority_target;
        creators["ingvar dreadful roar"] = &WotlkDungeonUKTriggerContext::ingvar_dreadful_roar;
        creators["ingvar smash tank"] = &WotlkDungeonUKTriggerContext::ingvar_smash_tank;
        creators["ingvar dark smash non tank"] = &WotlkDungeonUKTriggerContext::ingvar_dark_smash_non_tank;
        creators["ingvar contact clearance"] = &WotlkDungeonUKTriggerContext::ingvar_contact_clearance;
        creators["not behind ingvar"] = &WotlkDungeonUKTriggerContext::not_behind_ingvar;
        creators["ingvar shadow axe"] = &WotlkDungeonUKTriggerContext::ingvar_shadow_axe;
        creators["ingvar spread"] = &WotlkDungeonUKTriggerContext::ingvar_spread;
        creators["ingvar ranged clearance"] = &WotlkDungeonUKTriggerContext::ingvar_ranged_clearance;
        creators["ingvar down top up"] = &WotlkDungeonUKTriggerContext::ingvar_down_top_up;
        creators["ingvar los lost"] = &WotlkDungeonUKTriggerContext::ingvar_los_lost;
        creators["uk proto-drake front"] = &WotlkDungeonUKTriggerContext::uk_proto_drake_front;
    }
private:
    static Trigger* keleseth_frost_tomb(PlayerbotAI* botAI) { return new KelesethFrostTombTrigger(botAI); }
    static Trigger* dalronn_priority_target(PlayerbotAI* botAI) { return new DalronnDpsTrigger(botAI); }
    static Trigger* ingvar_dreadful_roar(PlayerbotAI* botAI) { return new IngvarDreadfulRoarTrigger(botAI); }
    static Trigger* ingvar_smash_tank(PlayerbotAI* botAI) { return new IngvarSmashTankTrigger(botAI); }
    static Trigger* ingvar_dark_smash_non_tank(PlayerbotAI* botAI) { return new IngvarDarkSmashNonTankTrigger(botAI); }
    static Trigger* ingvar_contact_clearance(PlayerbotAI* botAI) { return new IngvarContactClearanceTrigger(botAI); }
    static Trigger* not_behind_ingvar(PlayerbotAI* botAI) { return new NotBehindIngvarTrigger(botAI); }
    static Trigger* ingvar_shadow_axe(PlayerbotAI* botAI) { return new IngvarShadowAxeTrigger(botAI); }
    static Trigger* ingvar_spread(PlayerbotAI* botAI) { return new IngvarSpreadTrigger(botAI); }
    static Trigger* ingvar_ranged_clearance(PlayerbotAI* botAI) { return new IngvarRangedClearanceTrigger(botAI); }
    static Trigger* ingvar_down_top_up(PlayerbotAI* botAI) { return new IngvarDownTopUpTrigger(botAI); }
    static Trigger* ingvar_los_lost(PlayerbotAI* botAI) { return new IngvarLosLostTrigger(botAI); }
    static Trigger* uk_proto_drake_front(PlayerbotAI* botAI) { return new UkProtoDrakeFrontTrigger(botAI); }
};

#endif
