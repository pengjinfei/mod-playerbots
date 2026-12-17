/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_AKACTIONCONTEXT_H
#define PLAYERBOTS_AKACTIONCONTEXT_H

#include "AKActions.h"
#include "NamedObjectContext.h"

class WotlkDungeonOKActionContext : public NamedObjectContext<Action>
{
public:
    WotlkDungeonOKActionContext()
    {
        creators["attack nadox guardian"] = &WotlkDungeonOKActionContext::attack_nadox_guardian;
        creators["attack jedoga volunteer"] = &WotlkDungeonOKActionContext::attack_jedoga_volunteer;
        creators["attack jedoga worshipper"] = &WotlkDungeonOKActionContext::attack_jedoga_worshipper;
        creators["attack taldaram embracing"] = &WotlkDungeonOKActionContext::attack_taldaram_embracing;
        creators["avoid shadow crash"] = &WotlkDungeonOKActionContext::avoid_shadow_crash;
        creators["ak dodge area cast"] = &WotlkDungeonOKActionContext::ak_dodge_area_cast;
        creators["avoid flame sphere"] = &WotlkDungeonOKActionContext::avoid_flame_sphere;
        creators["twilight back to hold"] = &WotlkDungeonOKActionContext::twilight_back_to_hold;
        creators["ak interrupt flinger blast"] = &WotlkDungeonOKActionContext::ak_interrupt_flinger_blast;
    }
private:
    static Action* attack_nadox_guardian(PlayerbotAI* botAI) { return new AttackNadoxGuardianAction(botAI); }
    static Action* attack_jedoga_volunteer(PlayerbotAI* botAI) { return new AttackJedogaVolunteerAction(botAI); }
    static Action* attack_jedoga_worshipper(PlayerbotAI* botAI) { return new AttackJedogaWorshipperAction(botAI); }
    static Action* attack_taldaram_embracing(PlayerbotAI* botAI) { return new AttackTaldaramEmbracingAction(botAI); }
    static Action* avoid_shadow_crash(PlayerbotAI* botAI) { return new AvoidShadowCrashAction(botAI); }
    static Action* ak_dodge_area_cast(PlayerbotAI* botAI) { return new AkDodgeAreaCastAction(botAI); }
    static Action* avoid_flame_sphere(PlayerbotAI* botAI) { return new AvoidFlameSphereAction(botAI); }
    static Action* twilight_back_to_hold(PlayerbotAI* botAI) { return new TwilightBackToHoldAction(botAI); }
    static Action* ak_interrupt_flinger_blast(PlayerbotAI* botAI) { return new InterruptFlingerBlastAction(botAI); }
};

#endif
