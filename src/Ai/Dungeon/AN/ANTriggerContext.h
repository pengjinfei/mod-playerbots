/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ANTRIGGERCONTEXT_H
#define PLAYERBOTS_ANTRIGGERCONTEXT_H

#include "ANTriggers.h"
#include "NamedObjectContext.h"

class WotlkDungeonANTriggerContext : public NamedObjectContext<Trigger>
{
public:
    WotlkDungeonANTriggerContext()
    {
        creators["narjil blinding webs"] = &WotlkDungeonANTriggerContext::narjil_blinding_webs;
        creators["krik'thir web wrap"] = &WotlkDungeonANTriggerContext::krikthir_web_wrap;
        creators["krik'thir watchers"] = &WotlkDungeonANTriggerContext::krikthir_watchers;
        creators["hadronox tank acid"] = &WotlkDungeonANTriggerContext::hadronox_tank_acid;
        creators["anub'arak impale"] = &WotlkDungeonANTriggerContext::anubarak_impale;
        creators["anub'arak pound"] = &WotlkDungeonANTriggerContext::anubarak_pound;
        creators["anub'arak rim"] = &WotlkDungeonANTriggerContext::anubarak_rim;
        creators["anub'arak ranged too close"] = &WotlkDungeonANTriggerContext::anubarak_ranged_too_close;
        creators["anub'arak pound tank"] = &WotlkDungeonANTriggerContext::anubarak_pound_tank;
        creators["anub'arak pound healer"] = &WotlkDungeonANTriggerContext::anubarak_pound_healer;
        creators["anub'arak venomancer focus"] = &WotlkDungeonANTriggerContext::anubarak_venomancer_focus;
        creators["anub'arak offheal"] = &WotlkDungeonANTriggerContext::anubarak_offheal;
        creators["anub'arak heroism"] = &WotlkDungeonANTriggerContext::anubarak_heroism;
        creators["anub'arak melee front"] = &WotlkDungeonANTriggerContext::anubarak_melee_front;
    }
private:
    static Trigger* narjil_blinding_webs(PlayerbotAI* ai) { return new NarjilBlindingWebsTrigger(ai); }
    static Trigger* krikthir_web_wrap(PlayerbotAI* botAI) { return new KrikthirWebWrapTrigger(botAI); }
    static Trigger* krikthir_watchers(PlayerbotAI* botAI) { return new KrikthirWatchersTrigger(botAI); }
    static Trigger* hadronox_tank_acid(PlayerbotAI* botAI) { return new HadronoxTankAcidTrigger(botAI); }
    static Trigger* anubarak_impale(PlayerbotAI* botAI) { return new AnubarakImpaleTrigger(botAI); }
    static Trigger* anubarak_pound(PlayerbotAI* botAI) { return new AnubarakPoundTrigger(botAI); }
    static Trigger* anubarak_rim(PlayerbotAI* botAI) { return new AnubarakRimTrigger(botAI); }
    static Trigger* anubarak_ranged_too_close(PlayerbotAI* botAI) { return new AnubarakRangedTooCloseTrigger(botAI); }
    static Trigger* anubarak_pound_tank(PlayerbotAI* botAI) { return new AnubarakPoundTankTrigger(botAI); }
    static Trigger* anubarak_pound_healer(PlayerbotAI* botAI) { return new AnubarakPoundHealerTrigger(botAI); }
    static Trigger* anubarak_venomancer_focus(PlayerbotAI* botAI) { return new AnubarakVenomancerFocusTrigger(botAI); }
    static Trigger* anubarak_offheal(PlayerbotAI* botAI) { return new AnubarakOffhealTrigger(botAI); }
    static Trigger* anubarak_heroism(PlayerbotAI* botAI) { return new AnubarakHeroismTrigger(botAI); }
    static Trigger* anubarak_melee_front(PlayerbotAI* botAI) { return new AnubarakMeleeFrontTrigger(botAI); }
};

#endif
