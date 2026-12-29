/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "RogueActions.h"
#include "RogueTriggers.h"
#include "Event.h"
#include "ObjectGuid.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "RtiTargetValue.h"

namespace
{
constexpr uint32 BG_WS_SPELL_WARSONG_FLAG = 23333;
constexpr uint32 BG_WS_SPELL_SILVERWING_FLAG = 23335;
constexpr uint32 BG_EY_NETHERSTORM_FLAG_SPELL = 34976;
constexpr uint32 SPELL_MASTER_POISONER_RANK_3 = 58410;
}

bool CastStealthAction::isUseful()
{
    Unit* target = AI_VALUE(Unit*, "current target");
    if (target && bot->GetDistance(target) >= sPlayerbotAIConfig.SpellDistance)
        return false;
    return true;
}

bool CastStealthAction::isPossible()
{
    // do not use with WSG flag or EYE flag
    return !bot->HasAura(BG_WS_SPELL_WARSONG_FLAG) && !bot->HasAura(BG_WS_SPELL_SILVERWING_FLAG) &&
           !bot->HasAura(BG_EY_NETHERSTORM_FLAG_SPELL);
}

// Not beside a pack that has not seen it: the out-of-combat "often -> unstealth" ran the moment a sap gave up or
// landed, 8-12 yd from the pack, which then took the rogue first. 23 such unstealths were answered within 3 s in 200
// heroic runs and one rogue died (the Nexus, heroic-unified-2026-12-16 h2 realm 2).
bool UnstealthAction::isUseful()
{
    if (bot->IsInCombat() || !bot->HasStealthAura())
        return true;

    // Nor with a sap assigned: leaving stealth now starts its 10 s cooldown inside the crowd-control wait.
    if (TrashCcRole const* role = TrashCcRoleForClass(CLASS_ROGUE))
        if (TrashCcCastTarget(botAI, bot, *role))
            return false;

    constexpr float MARGIN = 8.0f;
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "possible targets no los"))
    {
        Unit* unit = botAI->GetUnit(guid);
        Creature* creature = unit ? unit->ToCreature() : nullptr;
        if (creature && creature->IsAlive() && !creature->IsInCombat() && creature->IsHostileTo(bot) &&
            bot->GetDistance(creature) < creature->GetAttackDistance(bot) + MARGIN)
            return false;
    }
    return true;
}

bool UnstealthAction::Execute(Event /*event*/)
{
    botAI->RemoveAura("stealth");
    // botAI->ChangeStrategy("+combat,-stealthed", BOT_STATE_COMBAT);

    return true;
}

bool CheckStealthAction::Execute(Event /*event*/)
{
    if (botAI->HasAura("stealth", bot))
    {
        botAI->ChangeStrategy("-combat,+stealthed", BOT_STATE_COMBAT);
    }
    else
    {
        botAI->ChangeStrategy("+combat,-stealthed", BOT_STATE_COMBAT);
    }

    return true;
}

bool CastVanishAction::isUseful()
{
    // do not use with WSG flag or EYE flag
    if (bot->HasAura(BG_WS_SPELL_WARSONG_FLAG) || bot->HasAura(BG_WS_SPELL_SILVERWING_FLAG) ||
        bot->HasAura(BG_EY_NETHERSTORM_FLAG_SPELL))
        return false;
    // Vanish hands what attacks the rogue to whoever else it has threat on; one with nobody else leaves combat and
    // goes home. A Hadronox crusher pack that engaged the stealthed rogue did so, and its evade reset the whole
    // encounter (Azjol-Nerub, xd9 realm 6 and xd_anb realm 8).
    for (Unit* attacker : bot->getAttackers())
    {
        bool other = false;
        for (ThreatReference const* ref : attacker->GetThreatMgr().GetUnsortedThreatList())
            if (ref->GetVictim() != bot && ref->GetVictim()->IsControlledByPlayer())
            {
                other = true;
                break;
            }
        if (!other)
            return false;
    }
    return true;
}

bool CastEnvenomAction::isUseful()
{
    return AI_VALUE2(uint8, "energy", "self target") >= 35;
}

bool CastEnvenomAction::isPossible()
{
    // alternate to eviscerate if talents unlearned
    return bot->HasAura(SPELL_MASTER_POISONER_RANK_3);
}

bool CastTricksOfTheTradeOnMainTankAction::isUseful()
{
    return CastSpellAction::isUseful() && AI_VALUE2(float, "distance", GetTargetName()) < 20.0f;
}

namespace
{
Item* FindPoison(PlayerbotAI* botAI, bool preferDeadly)
{
    Item* const preferred = preferDeadly ? botAI->FindDeadlyPoison() : botAI->FindInstantPoison();
    if (preferred)
        return preferred;
    return preferDeadly ? botAI->FindInstantPoison() : botAI->FindDeadlyPoison();
}

uint32 GetWeaponDelay(Item const* item)
{
    if (!item)
        return 0;
    ItemTemplate const* proto = item->GetTemplate();
    return proto ? proto->Delay : 0;
}
}

bool UseBestMainHandPoisonAction::Execute(Event /*event*/)
{
    Item* const mh = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
    if (!mh)
        return false;

    Item* const oh = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
    bool const useDeadly = !oh || GetWeaponDelay(mh) <= GetWeaponDelay(oh);

    Item* const poison = FindPoison(botAI, useDeadly);
    if (!poison)
        return false;

    return UseItem(poison, ObjectGuid::Empty, mh);
}

bool UseBestOffHandPoisonAction::Execute(Event /*event*/)
{
    Item* const oh = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
    if (!oh)
        return false;

    Item* const mh = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
    bool const useDeadly = mh && GetWeaponDelay(oh) < GetWeaponDelay(mh);

    Item* const poison = FindPoison(botAI, useDeadly);
    if (!poison)
        return false;

    return UseItem(poison, ObjectGuid::Empty, oh);
}

bool CastHungerForBloodAction::isUseful()
{
    Unit* target = GetTarget();
    if (!target || !CastSpellAction::isUseful())
        return false;

    return RogueHungerForBloodNeedsRefresh(bot) && target->HasAuraState(AURA_STATE_BLEEDING);
}
