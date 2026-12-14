/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "DTKTriggers.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"

// Players step away from the corpse Trollgore has just set off, not from every corpse. The check had only the first of
// the three invader entries: a rogue stood 4.85 yd from a 27754 corpse for 24 s until it blew up (dtk-run b5 realm 8).
bool IsExplodingInvaderCorpse(Unit* unit)
{
    if (!unit || unit->IsAlive())
        return false;
    uint32 const entry = unit->GetEntry();
    if (entry != NPC_DRAKKARI_INVADER && entry != NPC_DRAKKARI_INVADER_2 && entry != NPC_DRAKKARI_INVADER_3)
        return false;
    return unit->HasAura(SPELL_CORPSE_EXPLODE) || unit->HasAura(SPELL_CORPSE_EXPLODE_H);
}

bool CorpseExplodeTrigger::IsActive()
{
    if (!FindThreatTarget(bot, "trollgore")) { return false; }

    float distance = 6.0f;  // 5 unit radius, 1 unit added as buffer
    GuidVector corpses = AI_VALUE(GuidVector, "nearest corpses");
    for (auto i = corpses.begin(); i != corpses.end(); ++i)
    {
        Unit* unit = botAI->GetUnit(*i);
        if (IsExplodingInvaderCorpse(unit))
        {
            if (bot->GetExactDist2d(unit) < distance)
            {
                return true;
            }
        }
    }
    return false;
}

Player* FindGrievousBiteTarget(Player* bot)
{
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;

    Player* best = nullptr;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || !member->IsAlive() || !member->IsInWorld() || member->GetMapId() != bot->GetMapId() ||
            member->GetHealth() >= member->GetMaxHealth() || !member->HasAura(SPELL_GRIEVOUS_BITE))
            continue;
        if (!best || member->GetHealthPct() < best->GetHealthPct())
            best = member;
    }
    return best;
}

bool GrievousBiteTrigger::IsActive()
{
    return botAI->IsHeal(bot) && FindGrievousBiteTarget(bot);
}

bool ArcaneFieldTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "novos the summoner");
    return boss && boss->HasUnitState(UNIT_STATE_CASTING) && boss->FindCurrentSpellBySpellId(SPELL_ARCANE_FIELD);
}

Creature* FindDredWithRoarsLeft(Player* bot)
{
    Creature* dred = bot->FindNearestCreature(NPC_KING_DRED, 80.0f, true);
    return dred && dred->IsInCombat() && dred->GetHealthPct() > 30.0f ? dred : nullptr;
}

bool DredTremorTotemTrigger::IsActive()
{
    return bot->getClass() == CLASS_SHAMAN && bot->HasSpell(SPELL_DTK_TREMOR_TOTEM) && FindDredWithRoarsLeft(bot) &&
           !AI_VALUE2(bool, "has totem", "tremor totem");
}

bool GiftOfTharonjaTrigger::IsActive()
{
    return bot->HasAura(SPELL_GIFT_OF_THARONJA);
}
