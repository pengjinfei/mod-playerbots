/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_ANACTIONCONTEXT_H
#define PLAYERBOTS_ANACTIONCONTEXT_H

#include "ANActions.h"
#include "NamedObjectContext.h"

class WotlkDungeonANActionContext : public NamedObjectContext<Action>
{
public:
    WotlkDungeonANActionContext()
    {
        creators["narjil divine sacrifice"] = &WotlkDungeonANActionContext::narjil_divine_sacrifice;
        creators["attack web wrap"] = &WotlkDungeonANActionContext::attack_web_wrap;
        creators["krik'thir priority"] = &WotlkDungeonANActionContext::krikthir_priority;
        creators["hadronox tank leave acid"] = &WotlkDungeonANActionContext::hadronox_tank_leave_acid;
        creators["dodge pound"] = &WotlkDungeonANActionContext::dodge_pound;
        creators["dodge impale"] = &WotlkDungeonANActionContext::dodge_impale;
        creators["anub'arak rim guard"] = &WotlkDungeonANActionContext::anubarak_rim_guard;
        creators["anub'arak keep range"] = &WotlkDungeonANActionContext::anubarak_keep_range;
        creators["anub'arak pound shield tank"] = &WotlkDungeonANActionContext::anubarak_pound_shield_tank;
        creators["anub'arak pound heal tank"] = &WotlkDungeonANActionContext::anubarak_pound_heal_tank;
        creators["anub'arak focus venomancer"] = &WotlkDungeonANActionContext::anubarak_focus_venomancer;
        creators["anub'arak offheal"] = &WotlkDungeonANActionContext::anubarak_offheal;
        creators["anub'arak melee behind"] = &WotlkDungeonANActionContext::anubarak_melee_behind;
    }
private:
    // Keep the damage split for anyone who resists the web. The usual paladin node cancels it immediately.
    static Action* narjil_divine_sacrifice(PlayerbotAI* ai) { return new CastBuffSpellAction(ai, "divine sacrifice"); }
    static Action* attack_web_wrap(PlayerbotAI* botAI) { return new AttackWebWrapAction(botAI); }
    static Action* krikthir_priority(PlayerbotAI* botAI) { return new WatchersTargetAction(botAI); }
    static Action* hadronox_tank_leave_acid(PlayerbotAI* botAI) { return new HadronoxTankLeaveAcidAction(botAI); }
    static Action* dodge_pound(PlayerbotAI* botAI) { return new AnubarakDodgePoundAction(botAI); }
    static Action* dodge_impale(PlayerbotAI* botAI) { return new AnubarakDodgeImpaleAction(botAI); }
    static Action* anubarak_rim_guard(PlayerbotAI* botAI) { return new AnubarakRimGuardAction(botAI); }
    static Action* anubarak_keep_range(PlayerbotAI* botAI) { return new AnubarakKeepRangeAction(botAI); }
    static Action* anubarak_pound_shield_tank(PlayerbotAI* botAI) { return new AnubarakPoundShieldTankAction(botAI); }
    static Action* anubarak_pound_heal_tank(PlayerbotAI* botAI) { return new AnubarakPoundHealTankAction(botAI); }
    static Action* anubarak_focus_venomancer(PlayerbotAI* botAI) { return new AnubarakFocusVenomancerAction(botAI); }
    static Action* anubarak_offheal(PlayerbotAI* botAI) { return new AnubarakOffhealAction(botAI); }
    static Action* anubarak_melee_behind(PlayerbotAI* botAI) { return new AnubarakMeleeBehindAction(botAI); }
};

#endif
