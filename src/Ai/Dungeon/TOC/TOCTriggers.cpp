/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "TOCTriggers.h"
#include "Playerbots.h"
#include "TOCActions.h"
#include "ThreatHelpers.h"

bool ToCLanceTrigger::IsActive()
{
    if (bot->GetVehicle())
        return false;

    Unit* mount1 = bot->FindNearestCreature(NPC_ARGENT_WARHORSE, 100.0f);
    if (!mount1)
        return false;

    Unit* mount2 = bot->FindNearestCreature(NPC_ARGENT_BATTLEWORG, 100.0f);
    if (!mount2)
        return false;

    if (!bot->HasItemOrGemWithIdEquipped(ITEM_LANCE, 1))
        return true;

    if (bot->HasItemCount(ITEM_LANCE, 1))
        return false;

    // Find the nearest spear
    GameObject* lanceRack = bot->FindNearestGameObject(OBJECT_LANCE_RACK, 100.0f);
    if (!lanceRack)
        return false;

    return true;
}

bool ToCUELanceTrigger::IsActive()
{
    if (bot->GetVehicle())
        return false;

    Unit* mount1 = bot->FindNearestCreature(NPC_ARGENT_WARHORSE, 100.0f);
    if (!mount1 && bot->HasItemOrGemWithIdEquipped(ITEM_LANCE, 1))
        return true;

    Unit* mount2 = bot->FindNearestCreature(NPC_ARGENT_BATTLEWORG, 100.0f);
    if (!mount2 && bot->HasItemOrGemWithIdEquipped(ITEM_LANCE, 1))
        return true;

    return false;
}

bool ToCMountedTrigger::IsActive()
{
    Unit* vehicleBase = bot->GetVehicleBase();
    Vehicle* vehicle = bot->GetVehicle();
    if (!vehicleBase || !vehicle)
        return false;

    uint32 entry = vehicleBase->GetEntry();
    return entry == NPC_ARGENT_BATTLEWORG || entry == NPC_ARGENT_WARHORSE;
}

bool ToCMountNearTrigger::IsActive()
{
    // Any free mount, also mid-joust: requiring both kinds left a rider whose mount died standing on foot for 19 s
    // when only one kind was left, until it was ridden down (toc-1208y realm 7).
    return !bot->GetVehicle() && ToCMountAction::FindMount(botAI);
}

bool ToCEadricTrigger::IsActive()
{
    return FindThreatTarget(bot, "eadric the pure");
}

bool ToCPaletressShieldTrigger::IsActive() { return IsPaletressMemoryPhase(botAI, bot); }

bool IsPaletressMemoryPhase(PlayerbotAI* botAI, Player* bot)
{
    Unit* boss = FindThreatTarget(bot, "argent confessor paletress");
    if (!boss || !boss->HasAura(SPELL_PALETRESS_REFLECTIVE_SHIELD))
        return false;

    // The shield only breaks by absorbing damage, so holding off her for good lets Renew heal her back to full
    // (run1223: 23% -> 100%). Stay off her only while her Memory is alive, then break the shield.
    GuidVector targets = botAI->GetAiObjectContext()->GetValue<GuidVector>("possible targets")->Get();
    for (ObjectGuid const& guid : targets)
    {
        Unit* unit = botAI->GetUnit(guid);
        if (unit && unit != boss && unit->IsAlive() && unit->IsInCombat())
            return true;
    }
    return false;
}

Player* FindMarkedMember(Player* bot)
{
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (member && member->IsAlive() && member->IsInMap(bot) &&
            (member->HasAura(SPELL_MARKED_FOR_DEATH_H) || member->HasAura(SPELL_MARKED_FOR_DEATH)))
            return member;
    }
    return nullptr;
}

Player* FindUnprotectedMarkedMember(Player* bot)
{
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;

    // Marks overlap for up to a second (a new one every 9 s, each 10 s), so every marked member is checked: toc-1208v
    // realm 6 spent Hand of Sacrifice on a mark with 1.8 s left, then saw only that protected member while the priest's
    // fresh mark went uncovered until it died.
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || !member->IsAlive() || !member->IsInMap(bot))
            continue;

        Aura* mark = member->GetAura(SPELL_MARKED_FOR_DEATH_H);
        if (!mark)
            mark = member->GetAura(SPELL_MARKED_FOR_DEATH);
        if (!mark || mark->GetDuration() < 2000)
            continue;

        // 0.5 s for the member's own Ice Block, Cloak or Pain Suppression to land first. With no wait for priests
        // (toc-1208w) Hand and Pain Suppression went on the same mark and the next one found both on cooldown.
        if (mark->GetMaxDuration() - mark->GetDuration() < 500)
            continue;

        // Pain Suppression, Ice Block, Cloak of Shadows, Hand of Sacrifice.
        bool protectedNow = false;
        for (uint32 spell : {33206u, 45438u, 31224u, 6940u})
            protectedNow = protectedNow || member->HasAura(spell);
        if (!protectedNow)
            return member;
    }
    return nullptr;
}

bool ToCPaletressRangeTrigger::IsActive()
{
    if (!PlayerbotAI::IsHeal(bot) || bot->GetVehicleBase())
        return false;

    Unit* boss = FindThreatTarget(bot, "argent confessor paletress");
    return boss && boss->IsAlive() && bot->GetExactDist2d(boss) < 32.0f;
}

bool FindGroundChampions(PlayerbotAI* botAI, Player* bot, Position& centroid, float& nearest, Unit*& warrior)
{
    float x = 0.0f, y = 0.0f, z = 0.0f;
    uint8 count = 0;
    nearest = 1000.0f;
    warrior = nullptr;
    GuidVector attackers = botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get();
    for (ObjectGuid const& guid : attackers)
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsAlive() || unit->GetVehicleBase())
            continue;

        switch (unit->GetEntry())
        {
            case NPC_MOKRA: case NPC_ERESSEA: case NPC_RUNOK: case NPC_ZULTORE: case NPC_VISCERI:
            case NPC_JACOB: case NPC_AMBROSE: case NPC_COLOSOS: case NPC_JAELYNE: case NPC_LANA:
                break;
            default:
                continue;
        }
        if (unit->GetEntry() == NPC_MOKRA || unit->GetEntry() == NPC_JACOB)
            warrior = unit;
        x += unit->GetPositionX();
        y += unit->GetPositionY();
        z += unit->GetPositionZ();
        ++count;
        nearest = std::min(nearest, bot->GetExactDist2d(unit));
    }
    if (!count)
        return false;

    centroid.Relocate(x / count, y / count, z / count);
    return true;
}

bool ToCChampionSpreadTrigger::IsActive()
{
    if (PlayerbotAI::IsTank(bot) || !PlayerbotAI::IsRanged(bot) || bot->GetVehicleBase())
        return false;

    Position centroid;
    float nearest;
    Unit* warrior;
    if (!FindGroundChampions(botAI, bot, centroid, nearest, warrior))
        return false;

    return nearest < 20.0f || (warrior && bot->GetExactDist2d(warrior) < WARRIOR_KEEP_AWAY);
}

Unit* FindNearbyBladestorm(PlayerbotAI* botAI, Player* bot)
{
    GuidVector attackers = botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get();
    for (ObjectGuid const& guid : attackers)
    {
        Unit* unit = botAI->GetUnit(guid);
        if (unit && unit->HasAura(SPELL_BLADESTORM) && bot->GetExactDist2d(unit) < 11.0f)
            return unit;
    }
    return nullptr;
}

bool ToCBladestormTrigger::IsActive() { return !PlayerbotAI::IsTank(bot) && FindNearbyBladestorm(botAI, bot); }

bool ToCMemoryLowTrigger::IsActive()
{
    // While Old Wounds bleeds (1.8k/s), or below half health. At < 80% the Cloak went before the bleed in toc-1208t
    // realm 3 and toc-1209a realm 5, then the bleed plus two spells killed the rogue (1209a: the start of a wipe).
    bool const bleeding = bot->HasAura(SPELL_OLD_WOUNDS_H) || bot->HasAura(SPELL_OLD_WOUNDS);
    return (bleeding || bot->GetHealthPct() < 50.0f) && IsPaletressMemoryPhase(botAI, bot);
}

bool ToCMemoryTremorTotemTrigger::IsActive()
{
    return bot->getClass() == CLASS_SHAMAN && bot->HasSpell(SPELL_TOC_TREMOR_TOTEM) &&
           IsPaletressMemoryPhase(botAI, bot) && !AI_VALUE2(bool, "has totem", "tremor totem");
}

bool ToCMarkedTrigger::IsActive()
{
    return bot->HasAura(SPELL_MARKED_FOR_DEATH_H) || bot->HasAura(SPELL_MARKED_FOR_DEATH);
}

// A Death's Bite on the marked was 8.9-11.6k (heroic-unified-2026-12-16 r6 realm 3, lt1 realm 2).
// The Black Knight's third phase, a ghost whose Death's Bite stacks on everyone, is the one that kills: 6 of the 12
// Trial runs with a death in 106. Heroism went on his ghouls in the second and covered only the first 8 s of its 22.
// He is no dungeon boss to the core (credit by spell), so alone he never wakes the shaman's own trigger for it.
bool IsBlackKnightGhost(Player* bot)
{
    Unit* knight = FindThreatTarget(bot, "the black knight");
    return knight && knight->GetDisplayId() == DISPLAY_BLACK_KNIGHT_GHOST;
}

bool ToCBlackKnightGhostTrigger::IsActive() { return IsBlackKnightGhost(bot); }

bool ToCMarkedHurtTrigger::IsActive()
{
    return bot->GetHealth() < 15000 && (bot->HasAura(SPELL_MARKED_FOR_DEATH_H) || bot->HasAura(SPELL_MARKED_FOR_DEATH));
}
