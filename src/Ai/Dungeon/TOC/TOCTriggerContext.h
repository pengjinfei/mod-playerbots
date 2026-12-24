/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_TOCTRIGGERCONTEXT_H
#define PLAYERBOTS_TOCTRIGGERCONTEXT_H

#include "NamedObjectContext.h"
#include "TOCTriggers.h"

class WotlkDungeonToCTriggerContext : public NamedObjectContext<Trigger>
{
public:
    WotlkDungeonToCTriggerContext()
    {
        creators["toc lance"] = &WotlkDungeonToCTriggerContext::toc_lance;
        creators["toc ue lance"] = &WotlkDungeonToCTriggerContext::toc_ue_lance;
        creators["toc mount near"] = &WotlkDungeonToCTriggerContext::toc_mount_near;
        creators["toc mounted"] = &WotlkDungeonToCTriggerContext::toc_mounted;
        creators["toc eadric"] = &WotlkDungeonToCTriggerContext::toc_eadric;
        creators["toc paletress shield"] = &WotlkDungeonToCTriggerContext::toc_paletress_shield;
        creators["toc paletress range"] = &WotlkDungeonToCTriggerContext::toc_paletress_range;
        creators["toc champion spread"] = &WotlkDungeonToCTriggerContext::toc_champion_spread;
        creators["toc bladestorm"] = &WotlkDungeonToCTriggerContext::toc_bladestorm;
        creators["toc memory low"] = &WotlkDungeonToCTriggerContext::toc_memory_low;
        creators["toc memory tremor totem"] = &WotlkDungeonToCTriggerContext::toc_memory_tremor_totem;
        creators["toc black knight ghost"] = &WotlkDungeonToCTriggerContext::toc_black_knight_ghost;
        creators["toc marked"] = &WotlkDungeonToCTriggerContext::toc_marked;
        creators["toc marked hurt"] = &WotlkDungeonToCTriggerContext::toc_marked_hurt;
        creators["toc party member marked"] = &WotlkDungeonToCTriggerContext::toc_party_member_marked;
    }
private:
    static Trigger* toc_lance(PlayerbotAI* botAI) { return new ToCLanceTrigger(botAI); }
    static Trigger* toc_ue_lance(PlayerbotAI* botAI) { return new ToCUELanceTrigger(botAI); }
    static Trigger* toc_mount_near(PlayerbotAI* botAI) { return new ToCMountNearTrigger(botAI); }
    static Trigger* toc_mounted(PlayerbotAI* botAI) { return new ToCMountedTrigger(botAI); }
    static Trigger* toc_eadric(PlayerbotAI* botAI) { return new ToCEadricTrigger(botAI); }
    static Trigger* toc_paletress_shield(PlayerbotAI* botAI) { return new ToCPaletressShieldTrigger(botAI); }
    static Trigger* toc_paletress_range(PlayerbotAI* botAI) { return new ToCPaletressRangeTrigger(botAI); }
    static Trigger* toc_champion_spread(PlayerbotAI* botAI) { return new ToCChampionSpreadTrigger(botAI); }
    static Trigger* toc_bladestorm(PlayerbotAI* botAI) { return new ToCBladestormTrigger(botAI); }
    static Trigger* toc_memory_low(PlayerbotAI* botAI) { return new ToCMemoryLowTrigger(botAI); }
    static Trigger* toc_memory_tremor_totem(PlayerbotAI* botAI) { return new ToCMemoryTremorTotemTrigger(botAI); }
    static Trigger* toc_black_knight_ghost(PlayerbotAI* botAI) { return new ToCBlackKnightGhostTrigger(botAI); }
    static Trigger* toc_marked(PlayerbotAI* botAI) { return new ToCMarkedTrigger(botAI); }
    static Trigger* toc_marked_hurt(PlayerbotAI* botAI) { return new ToCMarkedHurtTrigger(botAI); }
    static Trigger* toc_party_member_marked(PlayerbotAI* botAI) { return new ToCPartyMemberMarkedTrigger(botAI); }
};

#endif
