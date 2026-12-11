/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_POSACTIONCONTEXT_H
#define PLAYERBOTS_POSACTIONCONTEXT_H

#include "NamedObjectContext.h"
#include "PoSActions.h"

class WotlkDungeonPoSActionContext : public NamedObjectContext<Action>
{
public:
    WotlkDungeonPoSActionContext()
    {
        creators["ick and krick"] = &WotlkDungeonPoSActionContext::ick_and_krick;
        creators["tyrannus"] = &WotlkDungeonPoSActionContext::tyrannus;
        creators["rimefang icy blast"] = &WotlkDungeonPoSActionContext::rimefang_icy_blast;
        creators["collapsing icicle"] = &WotlkDungeonPoSActionContext::collapsing_icicle;
        creators["interrupt necrolyte"] = &WotlkDungeonPoSActionContext::interrupt_necrolyte;
        creators["krick toxic waste"] = &WotlkDungeonPoSActionContext::krick_toxic_waste;
        creators["stop for overlords brand"] = &WotlkDungeonPoSActionContext::stop_for_overlords_brand;
        creators["garfrost hide behind rock"] = &WotlkDungeonPoSActionContext::garfrost_hide_behind_rock;
        creators["freezing circle"] = &WotlkDungeonPoSActionContext::freezing_circle;
        creators["garfrost deep freeze"] = &WotlkDungeonPoSActionContext::deep_freeze;
        creators["hoarfrost"] = &WotlkDungeonPoSActionContext::hoarfrost;
        creators["glacial strike"] = &WotlkDungeonPoSActionContext::glacial_strike;
        creators["attack coldwraith"] = &WotlkDungeonPoSActionContext::attack_coldwraith;
    }
private:
    static Action* ick_and_krick(PlayerbotAI* botAI) { return new IckAndKrickAction(botAI); }
    static Action* tyrannus(PlayerbotAI* botAI) { return new TyrannusAction(botAI); }
    static Action* rimefang_icy_blast(PlayerbotAI* botAI) { return new RimefangIcyBlastAction(botAI); }
    static Action* collapsing_icicle(PlayerbotAI* botAI) { return new CollapsingIcicleAction(botAI); }
    static Action* interrupt_necrolyte(PlayerbotAI* botAI) { return new NecrolyteCastAction(botAI); }
    static Action* krick_toxic_waste(PlayerbotAI* botAI) { return new KrickToxicWasteAction(botAI); }
    static Action* stop_for_overlords_brand(PlayerbotAI* botAI) { return new OverlordsBrandAction(botAI); }
    static Action* garfrost_hide_behind_rock(PlayerbotAI* botAI) { return new GarfrostHideBehindRockAction(botAI); }
    static Action* freezing_circle(PlayerbotAI* botAI) { return new FreezingCircleAction(botAI); }
    static Action* deep_freeze(PlayerbotAI* botAI) { return new DeepFreezeAction(botAI); }
    static Action* hoarfrost(PlayerbotAI* botAI) { return new HoarfrostAction(botAI); }
    static Action* glacial_strike(PlayerbotAI* botAI) { return new GlacialStrikeAction(botAI); }
    static Action* attack_coldwraith(PlayerbotAI* botAI) { return new AttackColdwraithAction(botAI); }
};

#endif
