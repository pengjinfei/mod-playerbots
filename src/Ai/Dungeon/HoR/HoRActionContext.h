/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HORACTIONCONTEXT_H
#define PLAYERBOTS_HORACTIONCONTEXT_H

#include "HoRActions.h"
#include "NamedObjectContext.h"

class WotlkDungeonHoRActionContext : public NamedObjectContext<Action>
{
public:
    WotlkDungeonHoRActionContext()
    {
        creators["hor escape keep up"] = &WotlkDungeonHoRActionContext::hor_escape_keep_up;
        creators["hor escape formation"] = &WotlkDungeonHoRActionContext::hor_escape_formation;
        creators["hor wave stack"] = &WotlkDungeonHoRActionContext::hor_wave_stack;
        creators["hor abomination behind"] = &WotlkDungeonHoRActionContext::hor_abomination_behind;
        creators["hor tank gather"] = &WotlkDungeonHoRActionContext::hor_tank_gather;
        creators["hor ranged to tank"] = &WotlkDungeonHoRActionContext::hor_ranged_to_tank;
        creators["hor mark caster"] = &WotlkDungeonHoRActionContext::hor_mark_caster;
        creators["hor interrupt volley"] = &WotlkDungeonHoRActionContext::hor_interrupt_volley;
    }

private:
    static Action* hor_interrupt_volley(PlayerbotAI* ai) { return new HoRInterruptVolleyAction(ai); }
    static Action* hor_abomination_behind(PlayerbotAI* ai) { return new HoRAbominationBehindAction(ai); }
    static Action* hor_tank_gather(PlayerbotAI* ai) { return new HoRTankGatherAction(ai); }
    static Action* hor_ranged_to_tank(PlayerbotAI* ai) { return new HoRRangedToTankAction(ai); }
    static Action* hor_mark_caster(PlayerbotAI* ai) { return new HoRMarkCasterAction(ai); }
    static Action* hor_wave_stack(PlayerbotAI* ai) { return new HoRWaveStackAction(ai); }
    static Action* hor_escape_keep_up(PlayerbotAI* ai) { return new HoREscapeKeepUpAction(ai); }
    static Action* hor_escape_formation(PlayerbotAI* ai) { return new HoREscapeFormationAction(ai); }
};

#endif
