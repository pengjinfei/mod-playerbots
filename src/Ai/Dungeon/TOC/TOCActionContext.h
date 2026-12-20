/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_TOCACTIONCONTEXT_H
#define PLAYERBOTS_TOCACTIONCONTEXT_H

#include "NamedObjectContext.h"
#include "TOCActions.h"

class WotlkDungeonToCActionContext : public NamedObjectContext<Action>
{
public:
    WotlkDungeonToCActionContext()
    {
        creators["toc lance"] = &WotlkDungeonToCActionContext::toc_lance;
        creators["toc ue lance"] = &WotlkDungeonToCActionContext::toc_ue_lance;
        creators["toc mount"] = &WotlkDungeonToCActionContext::toc_mount;
        creators["toc mounted"] = &WotlkDungeonToCActionContext::toc_mounted;
        creators["toc eadric"] = &WotlkDungeonToCActionContext::toc_eadric;
        creators["toc paletress shield"] = &WotlkDungeonToCActionContext::toc_paletress_shield;
        creators["toc memory tremor totem"] = &WotlkDungeonToCActionContext::toc_memory_tremor_totem;
        creators["toc protect marked"] = &WotlkDungeonToCActionContext::toc_protect_marked;
        creators["toc marked self heal"] = &WotlkDungeonToCActionContext::toc_marked_self_heal;
        creators["toc paletress range"] = &WotlkDungeonToCActionContext::toc_paletress_range;
        creators["toc champion spread"] = &WotlkDungeonToCActionContext::toc_champion_spread;
        creators["toc avoid bladestorm"] = &WotlkDungeonToCActionContext::toc_avoid_bladestorm;
        creators["toc sacrifice marked"] = &WotlkDungeonToCActionContext::toc_sacrifice_marked;
        creators["toc divine sacrifice marked"] = &WotlkDungeonToCActionContext::toc_divine_sacrifice_marked;
    }
private:
    static Action* toc_lance(PlayerbotAI* botAI) { return new ToCLanceAction(botAI); }
    static Action* toc_ue_lance(PlayerbotAI* botAI) { return new ToCUELanceAction(botAI); }
    static Action* toc_mount(PlayerbotAI* botAI) { return new ToCMountAction(botAI); }
    static Action* toc_mounted(PlayerbotAI* botAI) { return new ToCMountedAction(botAI); }
    static Action* toc_eadric(PlayerbotAI* botAI) { return new ToCEadricAction(botAI); }
    static Action* toc_paletress_shield(PlayerbotAI* botAI) { return new ToCPaletressShieldAction(botAI); }
    static Action* toc_memory_tremor_totem(PlayerbotAI* botAI) { return new ToCMemoryTremorTotemAction(botAI); }
    static Action* toc_protect_marked(PlayerbotAI* botAI) { return new ToCProtectMarkedAction(botAI); }
    static Action* toc_marked_self_heal(PlayerbotAI* botAI) { return new ToCMarkedSelfHealAction(botAI); }
    static Action* toc_paletress_range(PlayerbotAI* botAI) { return new ToCPaletressRangeAction(botAI); }
    static Action* toc_champion_spread(PlayerbotAI* botAI) { return new ToCChampionSpreadAction(botAI); }
    static Action* toc_avoid_bladestorm(PlayerbotAI* botAI) { return new ToCAvoidBladestormAction(botAI); }
    static Action* toc_sacrifice_marked(PlayerbotAI* botAI) { return new ToCSacrificeMarkedAction(botAI); }
    static Action* toc_divine_sacrifice_marked(PlayerbotAI* botAI) { return new ToCDivineSacrificeMarkedAction(botAI); }
};

#endif
