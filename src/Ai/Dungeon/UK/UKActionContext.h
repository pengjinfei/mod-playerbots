/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_UKACTIONCONTEXT_H
#define PLAYERBOTS_UKACTIONCONTEXT_H

#include "NamedObjectContext.h"
#include "UKActions.h"

class WotlkDungeonUKActionContext : public NamedObjectContext<Action>
{
public:
    WotlkDungeonUKActionContext()
    {
        creators["attack frost tomb"] = &WotlkDungeonUKActionContext::attack_frost_tomb;
        creators["attack dalronn"] = &WotlkDungeonUKActionContext::attack_dalronn;
        creators["ingvar get behind"] = &WotlkDungeonUKActionContext::ingvar_get_behind;
        creators["ingvar evade dark smash"] = &WotlkDungeonUKActionContext::ingvar_evade_dark_smash;
        creators["ingvar clear contact"] = &WotlkDungeonUKActionContext::ingvar_clear_contact;
        // creators["ingvar hide los"] = &WotlkDungeonUKActionContext::ingvar_hide_los;
        creators["ingvar dodge smash"] = &WotlkDungeonUKActionContext::ingvar_dodge_smash;
        creators["ingvar avoid shadow axe"] = &WotlkDungeonUKActionContext::ingvar_avoid_shadow_axe;
        creators["ingvar spread"] = &WotlkDungeonUKActionContext::ingvar_spread;
        creators["ingvar keep range"] = &WotlkDungeonUKActionContext::ingvar_keep_range;
        creators["ingvar regain los"] = &WotlkDungeonUKActionContext::ingvar_regain_los;
        creators["uk proto-drake rear flank"] = &WotlkDungeonUKActionContext::uk_proto_drake_rear_flank;
    }
private:
    static Action* attack_frost_tomb(PlayerbotAI* botAI) { return new AttackFrostTombAction(botAI); }
    static Action* attack_dalronn(PlayerbotAI* botAI) { return new AttackDalronnAction(botAI); }
    static Action* ingvar_get_behind(PlayerbotAI* botAI) { return new IngvarGetBehindAction(botAI); }
    static Action* ingvar_evade_dark_smash(PlayerbotAI* botAI) { return new IngvarEvadeDarkSmashAction(botAI); }
    static Action* ingvar_clear_contact(PlayerbotAI* botAI) { return new IngvarClearContactAction(botAI); }
    // static Action* ingvar_hide_los(PlayerbotAI* botAI) { return new TellLosAction(botAI); }
    static Action* ingvar_dodge_smash(PlayerbotAI* botAI) { return new IngvarDodgeSmashAction(botAI); }
    static Action* ingvar_avoid_shadow_axe(PlayerbotAI* botAI) { return new IngvarAvoidShadowAxeAction(botAI); }
    static Action* ingvar_spread(PlayerbotAI* botAI) { return new IngvarSpreadAction(botAI); }
    static Action* ingvar_keep_range(PlayerbotAI* botAI) { return new IngvarKeepRangeAction(botAI); }
    static Action* ingvar_regain_los(PlayerbotAI* botAI) { return new IngvarRegainLosAction(botAI); }
    static Action* uk_proto_drake_rear_flank(PlayerbotAI* botAI) { return new UkProtoDrakeRearFlankAction(botAI); }
};

#endif
