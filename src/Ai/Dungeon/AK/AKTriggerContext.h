/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_AKTRIGGERCONTEXT_H
#define PLAYERBOTS_AKTRIGGERCONTEXT_H

#include "AKTriggers.h"
#include "NamedObjectContext.h"

class WotlkDungeonOKTriggerContext : public NamedObjectContext<Trigger>
{
public:
    WotlkDungeonOKTriggerContext()
    {
        creators["nadox guardian"] = &WotlkDungeonOKTriggerContext::nadox_guardian;
        creators["jedoga volunteer"] = &WotlkDungeonOKTriggerContext::jedoga_volunteer;
        creators["jedoga worshipper"] = &WotlkDungeonOKTriggerContext::jedoga_worshipper;
        creators["taldaram embrace"] = &WotlkDungeonOKTriggerContext::taldaram_embrace;
        creators["eye of taldaram dying"] = &WotlkDungeonOKTriggerContext::eye_of_taldaram_dying;
        creators["shadow crash"] = &WotlkDungeonOKTriggerContext::shadow_crash;
        creators["ak area cast"] = &WotlkDungeonOKTriggerContext::ak_area_cast;
        creators["twilight darkcaster standoff"] = &WotlkDungeonOKTriggerContext::twilight_darkcaster_standoff;
        creators["taldaram flame sphere"] = &WotlkDungeonOKTriggerContext::taldaram_flame_sphere;
        creators["ak flinger blast"] = &WotlkDungeonOKTriggerContext::ak_flinger_blast;
    }
private:
    static Trigger* nadox_guardian(PlayerbotAI* botAI) { return new NadoxGuardianTrigger(botAI); }
    static Trigger* jedoga_volunteer(PlayerbotAI* botAI) { return new JedogaVolunteerTrigger(botAI); }
    static Trigger* jedoga_worshipper(PlayerbotAI* botAI) { return new JedogaWorshipperTrigger(botAI); }
    static Trigger* taldaram_embrace(PlayerbotAI* botAI) { return new TaldaramEmbraceTrigger(botAI); }
    static Trigger* eye_of_taldaram_dying(PlayerbotAI* botAI) { return new EyeOfTaldaramDyingTrigger(botAI); }
    static Trigger* shadow_crash(PlayerbotAI* botAI) { return new ShadowCrashTrigger(botAI); }
    static Trigger* ak_area_cast(PlayerbotAI* botAI) { return new AkDodgeAreaCastTrigger(botAI); }
    static Trigger* twilight_darkcaster_standoff(PlayerbotAI* botAI) { return new TwilightDarkcasterStandoffTrigger(botAI); }
    static Trigger* taldaram_flame_sphere(PlayerbotAI* botAI) { return new TaldaramFlameSphereTrigger(botAI); }
    static Trigger* ak_flinger_blast(PlayerbotAI* botAI) { return new FlingerShadowBlastTrigger(botAI); }
};

#endif
