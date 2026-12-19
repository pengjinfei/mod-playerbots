/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_VHACTIONCONTEXT_H
#define PLAYERBOTS_VHACTIONCONTEXT_H

#include "NamedObjectContext.h"
#include "VHActions.h"

class WotlkDungeonVHActionContext : public NamedObjectContext<Action>
{
public:
    WotlkDungeonVHActionContext()
    {
        creators["attack erekem"] = &WotlkDungeonVHActionContext::attack_erekem;
        creators["attack ichor globule"] = &WotlkDungeonVHActionContext::attack_ichor_globule;
        creators["attack void sentry"] = &WotlkDungeonVHActionContext::attack_void_sentry;
        creators["attack portal keeper"] = &WotlkDungeonVHActionContext::attack_portal_keeper;
        creators["move from portal"] = &WotlkDungeonVHActionContext::move_from_portal;
        creators["await off portal"] = &WotlkDungeonVHActionContext::await_off_portal;
        creators["open on squad"] = &WotlkDungeonVHActionContext::open_on_squad;
    }
private:
    static Action* attack_erekem(PlayerbotAI* botAI) { return new AttackErekemAction(botAI); }
    static Action* attack_ichor_globule(PlayerbotAI* botAI) { return new AttackIchorGlobuleAction(botAI); }
    static Action* attack_void_sentry(PlayerbotAI* botAI) { return new AttackVoidSentryAction(botAI); }
    static Action* attack_portal_keeper(PlayerbotAI* botAI) { return new AttackPortalKeeperAction(botAI); }
    static Action* move_from_portal(PlayerbotAI* botAI) { return new MoveFromPortalAction(botAI); }
    static Action* await_off_portal(PlayerbotAI* botAI) { return new AwaitOffPortalAction(botAI); }
    static Action* open_on_squad(PlayerbotAI* botAI) { return new OpenOnSquadAction(botAI); }
};

#endif
