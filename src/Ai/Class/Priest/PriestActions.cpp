/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "PriestActions.h"
#include "Event.h"
#include "PartyMemberToHeal.h"
#include "Playerbots.h"

bool CastRemoveShadowformAction::Execute(Event /*event*/)
{
    botAI->RemoveAura("shadowform");
    return true;
}

bool CastFadeAction::isUseful()
{
    Unit* target = AI_VALUE(Unit*, "current target");
    return bot->GetGroup() && !(target && target->IsPlayer());  // players have no threat
}

bool CastRemoveShadowformAction::isUseful() { return botAI->HasAura("shadowform", AI_VALUE(Unit*, "self target")); }

Unit* CastPowerWordShieldOnAlmostFullHealthBelowAction::GetTarget()
{
    Group* group = bot->GetGroup();
    for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
    {
        Player* player = gref->GetSource();
        if (!player)
            continue;
        if (player->isDead())
        {
            continue;
        }
        if (player->GetHealthPct() > sPlayerbotAIConfig.AlmostFullHealth)
        {
            continue;
        }
        if (player->GetDistance2d(bot) > sPlayerbotAIConfig.SpellDistance)
        {
            continue;
        }
        if (botAI->HasAnyAuraOf(player, "weakened soul", "power word: shield", nullptr))
        {
            continue;
        }
        return player;
    }
    return nullptr;
}

bool CastPowerWordShieldOnAlmostFullHealthBelowAction::isUseful()
{
    Group* group = bot->GetGroup();
    for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
    {
        Player* player = gref->GetSource();
        if (!player)
            continue;
        if (player->isDead())
        {
            continue;
        }
        if (player->GetHealthPct() > sPlayerbotAIConfig.AlmostFullHealth)
        {
            continue;
        }
        if (player->GetDistance2d(bot) > sPlayerbotAIConfig.SpellDistance)
        {
            continue;
        }
        if (botAI->HasAnyAuraOf(player, "weakened soul", "power word: shield", nullptr))
        {
            continue;
        }
        return true;
    }
    return false;
}

Unit* CastPowerWordShieldOnNotFullAction::GetTarget()
{
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;
    MinValueCalculator calc(100);
    for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
    {
        Player* player = gref->GetSource();
        if (!player)
            continue;
        if (player->isDead() || player->IsFullHealth())
        {
            continue;
        }
        if (player->GetDistance2d(bot) > sPlayerbotAIConfig.SpellDistance)
        {
            continue;
        }
        if (botAI->HasAnyAuraOf(player, "weakened soul", "power word: shield", nullptr))
        {
            continue;
        }
        calc.probe(player->GetHealthPct(), player);
    }
    return (Unit*)calc.param;
}

// A party's only healer answers a member in danger first: the pre-shield takes the global cooldown only when it is
// that member's. At 27 and 35 it ran ahead of every heal of a low member (20-24) and of Flash Heal on a critical one
// (32): two shields for members at 62% and 77% while the priest herself stood marked by the Black Knight (dead 1.4k
// short, Trial of the Champion, heroic-unified r6 realm 3), four in a row for others with the tank at 28-46% on the
// Halls of Reflection escape (r4 realm 2). A raid has other healers and keeps its shields going.
// A shield for another low member is not held back: with the priest herself the lowest and already shielded, the
// rogue at 30% went 13 s without one while she cast Prayer of Healing under Falric's Hopelessness (healing cut,
// absorbs not), and Defiling Horror killed it (Halls of Reflection, heroic-unified f1 realm 7).
bool CastPowerWordShieldOnNotFullAction::isUseful()
{
    Unit* target = GetTarget();
    if (!target)
        return false;
    if (bot->GetGroup()->isRaidGroup())
        return true;
    // A pet in danger does not hold the players' shields back.
    Unit* lowest = AI_VALUE(Unit*, "party member to heal");
    return !lowest || !lowest->IsPlayer() || EffectiveHealthPct(lowest) > sPlayerbotAIConfig.LowHealth ||
           EffectiveHealthPct(target) <= sPlayerbotAIConfig.LowHealth;
}
