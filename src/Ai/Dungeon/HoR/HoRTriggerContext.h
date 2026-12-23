/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HORTRIGGERCONTEXT_H
#define PLAYERBOTS_HORTRIGGERCONTEXT_H

#include "HoRTriggers.h"
#include "NamedObjectContext.h"

class WotlkDungeonHoRTriggerContext : public NamedObjectContext<Trigger>
{
public:
    WotlkDungeonHoRTriggerContext()
    {
        creators["hor wave boss boost"] = &WotlkDungeonHoRTriggerContext::hor_wave_boss_boost;
        creators["hor escape keep up"] = &WotlkDungeonHoRTriggerContext::hor_escape_keep_up;
        creators["hor escape formation"] = &WotlkDungeonHoRTriggerContext::hor_escape_formation;
        creators["hor wave stack"] = &WotlkDungeonHoRTriggerContext::hor_wave_stack;
        creators["hor abomination front"] = &WotlkDungeonHoRTriggerContext::hor_abomination_front;
        creators["hor tank surrounded"] = &WotlkDungeonHoRTriggerContext::hor_tank_surrounded;
        creators["hor meleed ranged"] = &WotlkDungeonHoRTriggerContext::hor_meleed_ranged;
        creators["hor caster unmarked"] = &WotlkDungeonHoRTriggerContext::hor_caster_unmarked;
        creators["hor witch doctor volley"] = &WotlkDungeonHoRTriggerContext::hor_witch_doctor_volley;
    }

private:
    static Trigger* hor_escape_keep_up(PlayerbotAI* ai) { return new HoREscapeKeepUpTrigger(ai); }
    static Trigger* hor_escape_formation(PlayerbotAI* ai) { return new HoREscapeFormationTrigger(ai); }
    static Trigger* hor_witch_doctor_volley(PlayerbotAI* ai) { return new HoRWitchDoctorVolleyTrigger(ai); }
    static Trigger* hor_abomination_front(PlayerbotAI* ai) { return new HoRAbominationFrontTrigger(ai); }
    static Trigger* hor_tank_surrounded(PlayerbotAI* ai) { return new HoRTankSurroundedTrigger(ai); }
    static Trigger* hor_meleed_ranged(PlayerbotAI* ai) { return new HoRMeleedRangedTrigger(ai); }
    static Trigger* hor_caster_unmarked(PlayerbotAI* ai) { return new HoRCasterUnmarkedTrigger(ai); }
    static Trigger* hor_wave_stack(PlayerbotAI* ai) { return new HoRWaveStackTrigger(ai); }
    static Trigger* hor_wave_boss_boost(PlayerbotAI* ai) { return new HoRWaveBossBoostTrigger(ai); }
};

#endif
