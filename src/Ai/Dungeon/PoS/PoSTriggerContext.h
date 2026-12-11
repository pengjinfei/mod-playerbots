/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_POSTRIGGERCONTEXT_H
#define PLAYERBOTS_POSTRIGGERCONTEXT_H

#include "NamedObjectContext.h"
#include "PoSTriggers.h"

class WotlkDungeonPoSTriggerContext : public NamedObjectContext<Trigger>
{
public:
    WotlkDungeonPoSTriggerContext()
    {
        creators["ick and krick"] = &WotlkDungeonPoSTriggerContext::ick_and_krick;
        creators["tyrannus"] = &WotlkDungeonPoSTriggerContext::tyrannus;
        creators["rimefang icy blast"] = &WotlkDungeonPoSTriggerContext::rimefang_icy_blast;
        creators["collapsing icicle"] = &WotlkDungeonPoSTriggerContext::collapsing_icicle;
        creators["necrolyte cast"] = &WotlkDungeonPoSTriggerContext::necrolyte_cast;
        creators["krick toxic waste"] = &WotlkDungeonPoSTriggerContext::krick_toxic_waste;
        creators["overlords brand"] = &WotlkDungeonPoSTriggerContext::overlords_brand;
        creators["pos tank defensive"] = &WotlkDungeonPoSTriggerContext::tank_defensive;
        creators["garfrost permafrost"] = &WotlkDungeonPoSTriggerContext::garfrost_permafrost;
        creators["freezing circle"] = &WotlkDungeonPoSTriggerContext::freezing_circle;
        creators["garfrost deep freeze"] = &WotlkDungeonPoSTriggerContext::deep_freeze;
        creators["hoarfrost"] = &WotlkDungeonPoSTriggerContext::hoarfrost;
        creators["glacial strike"] = &WotlkDungeonPoSTriggerContext::glacial_strike;
        creators["coldwraith first"] = &WotlkDungeonPoSTriggerContext::coldwraith_first;
    }

private:
    static Trigger* ick_and_krick(PlayerbotAI* botAI) { return new IckAndKrickTrigger(botAI); }
    static Trigger* tyrannus(PlayerbotAI* botAI) { return new TyrannusTrigger(botAI); }
    static Trigger* rimefang_icy_blast(PlayerbotAI* botAI) { return new RimefangIcyBlastTrigger(botAI); }
    static Trigger* collapsing_icicle(PlayerbotAI* botAI) { return new CollapsingIcicleTrigger(botAI); }
    static Trigger* necrolyte_cast(PlayerbotAI* botAI) { return new NecrolyteCastTrigger(botAI); }
    static Trigger* krick_toxic_waste(PlayerbotAI* botAI) { return new KrickToxicWasteTrigger(botAI); }
    static Trigger* overlords_brand(PlayerbotAI* botAI) { return new OverlordsBrandTrigger(botAI); }
    static Trigger* tank_defensive(PlayerbotAI* botAI) { return new TankDefensiveTrigger(botAI); }
    static Trigger* garfrost_permafrost(PlayerbotAI* botAI) { return new GarfrostPermafrostTrigger(botAI); }
    static Trigger* freezing_circle(PlayerbotAI* botAI) { return new FreezingCircleTrigger(botAI); }
    static Trigger* deep_freeze(PlayerbotAI* botAI) { return new DeepFreezeTrigger(botAI); }
    static Trigger* hoarfrost(PlayerbotAI* botAI) { return new HoarfrostTrigger(botAI); }
    static Trigger* glacial_strike(PlayerbotAI* botAI) { return new GlacialStrikeTrigger(botAI); }
    static Trigger* coldwraith_first(PlayerbotAI* botAI) { return new ColdwraithFirstTrigger(botAI); }
};

#endif
