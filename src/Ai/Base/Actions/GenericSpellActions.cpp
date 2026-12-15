/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "GenericSpellActions.h"

#include <cmath>
#include <ctime>
#include <list>
#include <unordered_set>
#include <vector>

#include "AreaDefines.h"
#include "Chat.h"
#include "Creature.h"
#include "DungeonRunStrategy.h"
#include "Event.h"
#include "GenericBuffUtils.h"
#include "Group.h"
#include "HealthTriggers.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "MoveSpline.h"
#include "ObjectDefines.h"
#include "Opcodes.h"
#include "Player.h"
#include "PlayerbotAI.h"
#include "Playerbots.h"
#include "ServerFacade.h"
#include "SpellMgr.h"
#include "Timer.h"
#include "WorldPacket.h"

using ai::buff::BuffBelowRefreshTarget;
using ai::buff::MakeAuraQualifierForBuff;
using ai::spell::HasSpellOrCategoryCooldown;

namespace
{
void TraceTribunalConsecration(PlayerbotAI* botAI, Unit const* target, char const* phase, char const* reason,
                               bool result)
{
    Player* bot = botAI->GetBot();
    if (bot->GetMapId() != MAP_HALLS_OF_STONE || !bot->IsInCombat() ||
        !sLog->ShouldLog("playerbots.tribunaltaunt", LOG_LEVEL_TRACE) || !PlayerbotAI::IsTank(bot))
        return;

    constexpr float CONSECRATION_RADIUS = 8.0f;
    constexpr float OBSERVATION_RANGE = 20.0f;
    constexpr uint32 NPC_DARK_RUNE_PROTECTOR = 27983;
    constexpr uint32 NPC_DARK_RUNE_STORMCALLER = 27984;
    constexpr uint32 NPC_DARK_RUNE_CUSTODIAN = 27985;
    uint32 const traceTime = getMSTime();
    uint32 const spellId = botAI->GetAiObjectContext()->GetValue<uint32>("spell id", "consecration")->Get();
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
    auto const end = bot->movespline->Initialized()
                         ? bot->movespline->FinalDestination()
                         : G3D::Vector3(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    LOG_TRACE("playerbots.tribunaltaunt",
              "tribunal-consecration app_ms={} instance={} tank={} phase={} reason={} result={} spell={} "
              "target={} target_entry={} target_in_world={} target_same_map={} target_dist3d={:.3f} "
              "target_melee={} melee_limit={:.3f} cd_ms={} cd_active={} gcd_ms={} mana={} base_cost={} cost_pct={} "
              "pos={:.3f},{:.3f},{:.3f} moving={} spline={} spline_active={} end={:.3f},{:.3f},{:.3f}",
              traceTime, bot->GetInstanceId(), bot->GetGUID().ToString(), phase, reason, result, spellId,
              target ? target->GetGUID().ToString() : "none", target ? target->GetEntry() : 0,
              target && target->IsInWorld(), target && bot->IsInMap(target), target ? bot->GetExactDist(target) : -1.0f,
              target && bot->IsWithinMeleeRange(target),
              target ? bot->GetMeleeRange(target) + bot->GetLeewayBonusRange(target) : 0.0f,
              bot->GetSpellHistory()->GetRemainingCooldown(spellId), spellInfo && HasSpellOrCategoryCooldown(bot, spellId),
              spellInfo ? bot->GetSpellHistory()->GetRemainingGlobalCooldown(spellInfo) : 0, bot->GetPower(POWER_MANA),
              spellInfo ? spellInfo->ManaCost : 0, spellInfo ? spellInfo->ManaCostPercentage : 0, bot->GetPositionX(),
              bot->GetPositionY(), bot->GetPositionZ(), bot->isMoving(), bot->movespline->GetId(),
              !bot->movespline->Finalized(), end.x, end.y, end.z);

    // Observe all three Tribunal add types, including enemies absent from the cached attackers value.
    std::list<Creature*> enemies;
    bot->GetCreatureListWithEntryInGrid(
        enemies, std::vector<uint32>{NPC_DARK_RUNE_PROTECTOR, NPC_DARK_RUNE_STORMCALLER, NPC_DARK_RUNE_CUSTODIAN},
        OBSERVATION_RANGE);
    for (Creature const* enemy : enemies)
    {
        if (!enemy->IsAlive() || !bot->IsInMap(enemy))
            continue;
        Unit const* victim = enemy->GetVictim();
        LOG_TRACE("playerbots.tribunaltaunt",
                  "tribunal-consecration-enemy app_ms={} instance={} tank={} phase={} enemy={} entry={} "
                  "victim={} valid_attack={} center_within8={} dist3d={:.3f} tank_melee={} tank_in_front={} "
                  "pos={:.3f},{:.3f},{:.3f} facing={:.5f}",
                  traceTime, bot->GetInstanceId(), bot->GetGUID().ToString(), phase, enemy->GetGUID().ToString(),
                  enemy->GetEntry(), victim ? victim->GetGUID().ToString() : "none", bot->IsValidAttackTarget(enemy),
                  bot->GetExactDist(enemy) <= CONSECRATION_RADIUS, bot->GetExactDist(enemy),
                  bot->IsWithinMeleeRange(enemy), enemy->HasInArc(float(M_PI), bot), enemy->GetPositionX(),
                  enemy->GetPositionY(), enemy->GetPositionZ(), enemy->GetOrientation());
    }
}

    std::unordered_set<uint32> const& GetMixedTriggerTrinketSpellIds()
    {
        static std::unordered_set<uint32> const mixedTriggerSpellIds = []()
        {
            std::unordered_set<uint32> onUseSpellIds;
            std::unordered_set<uint32> onEquipSpellIds;
            std::unordered_set<uint32> mixedSpellIds;

            auto const* itemTemplates = sObjectMgr->GetItemTemplateStore();
            if (!itemTemplates)
                return mixedSpellIds;

            auto const markSpellId = [&](int32 spellId, uint8 spellTrigger)
            {
                if (spellId <= 0)
                    return;

                if (spellTrigger == ITEM_SPELLTRIGGER_ON_USE)
                {
                    if (onEquipSpellIds.find(spellId) != onEquipSpellIds.end())
                        mixedSpellIds.insert(spellId);

                    onUseSpellIds.insert(spellId);
                }
                else if (spellTrigger == ITEM_SPELLTRIGGER_ON_EQUIP)
                {
                    if (onUseSpellIds.find(spellId) != onUseSpellIds.end())
                        mixedSpellIds.insert(spellId);

                    onEquipSpellIds.insert(spellId);
                }
            };

            for (auto const& itr : *itemTemplates)
            {
                ItemTemplate const& proto = itr.second;
                if (proto.InventoryType != INVTYPE_TRINKET)
                    continue;

                for (uint8 spellIndex = 0; spellIndex < MAX_ITEM_PROTO_SPELLS; ++spellIndex)
                {
                    auto const& spellData = proto.Spells[spellIndex];
                    markSpellId(spellData.SpellId, spellData.SpellTrigger);
                }
            }

            return mixedSpellIds;
        }();

        return mixedTriggerSpellIds;
    }

    bool IsManaRestoreEffect(SpellEffectInfo const& effectInfo)
    {
        return (effectInfo.Effect == SPELL_EFFECT_ENERGIZE &&
                effectInfo.MiscValue == POWER_MANA) ||
               (effectInfo.Effect == SPELL_EFFECT_APPLY_AURA &&
                effectInfo.ApplyAuraName == SPELL_AURA_PERIODIC_ENERGIZE &&
                effectInfo.MiscValue == POWER_MANA);
    }

    bool IsManaEfficiencyEffect(SpellEffectInfo const& effectInfo)
    {
        return effectInfo.Effect == SPELL_EFFECT_APPLY_AURA &&
               (((effectInfo.ApplyAuraName == SPELL_AURA_MOD_POWER_REGEN ||
                  effectInfo.ApplyAuraName == SPELL_AURA_MOD_POWER_REGEN_PERCENT) &&
                 effectInfo.MiscValue == POWER_MANA) ||
                effectInfo.ApplyAuraName == SPELL_AURA_MOD_POWER_COST_SCHOOL ||
                effectInfo.ApplyAuraName == SPELL_AURA_MOD_POWER_COST_SCHOOL_PCT ||
                effectInfo.ApplyAuraName == SPELL_AURA_MOD_MANA_REGEN_INTERRUPT);
    }

    bool IsDefensiveTankEffect(SpellEffectInfo const& effectInfo)
    {
        if (effectInfo.Effect != SPELL_EFFECT_APPLY_AURA)
            return false;

        uint32 const tankRatingsMask =
            (1u << CR_DEFENSE_SKILL) |
            (1u << CR_DODGE) |
            (1u << CR_PARRY) |
            (1u << CR_BLOCK) |
            (1u << CR_HIT_TAKEN_MELEE) |
            (1u << CR_HIT_TAKEN_RANGED) |
            (1u << CR_HIT_TAKEN_SPELL) |
            (1u << CR_CRIT_TAKEN_MELEE) |
            (1u << CR_CRIT_TAKEN_RANGED) |
            (1u << CR_CRIT_TAKEN_SPELL);

        switch (effectInfo.ApplyAuraName)
        {
            case SPELL_AURA_MOD_RESISTANCE:
                return (effectInfo.MiscValue & SPELL_SCHOOL_MASK_NORMAL) != 0;
            case SPELL_AURA_MOD_RATING:
                return (effectInfo.MiscValue & tankRatingsMask) != 0;
            case SPELL_AURA_MOD_INCREASE_HEALTH:
            case SPELL_AURA_MOD_INCREASE_HEALTH_PERCENT:
            case SPELL_AURA_MOD_PARRY_PERCENT:
            case SPELL_AURA_MOD_DODGE_PERCENT:
            case SPELL_AURA_MOD_BLOCK_PERCENT:
            case SPELL_AURA_MOD_DAMAGE_PERCENT_TAKEN:
                return true;
            default:
                return false;
        }
    }
}

CastSpellAction::CastSpellAction(PlayerbotAI* botAI, std::string const spell)
    : Action(botAI, spell), spell(spell), range(botAI->GetRange("spell")) {}

bool CastSpellAction::Execute(Event /*event*/)
{
    if (spell == "conjure food" || spell == "conjure water")
    {
        // uint32 id = AI_VALUE2(uint32, "spell id", spell);
        // if (!id)
        //     return false;

        uint32 castId = 0;

        for (PlayerSpellMap::iterator itr = bot->GetSpellMap().begin(); itr != bot->GetSpellMap().end(); ++itr)
        {
            uint32 spellId = itr->first;

            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
            if (!spellInfo)
                continue;

            std::string const namepart = spellInfo->SpellName[0];
            std::wstring wnamepart;
            if (!Utf8toWStr(namepart, wnamepart))
                return false;

            wstrToLower(wnamepart);

            if (!Utf8FitTo(spell, wnamepart) || spellInfo->Effects[0].Effect != SPELL_EFFECT_CREATE_ITEM)
                continue;

            uint32 itemId = spellInfo->Effects[0].ItemType;
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
            if (!proto || bot->CanUseItem(proto) != EQUIP_ERR_OK)
                continue;

            if (spellInfo->Id > castId)
                castId = spellInfo->Id;
        }

        return botAI->CastSpell(castId, bot);
    }

    Unit* target = GetTarget();
    // Some offensive actions override isUseful without calling the base check.
    return CanStartAttack(target) && botAI->CastSpell(spell, target);
}

bool CastSpellAction::CanStartAttack(Unit* target)
{
    if (!target || bot->IsFriendlyTo(target) || DungeonRunStrategy::CanAssistTarget(botAI, target))
        return true;

    // Sap overrides isUseful, but uses this Execute and must remain available before the pull.
    if (spell == "sap")
        return true;

    if (getThreatType() != ActionThreatType::None || dynamic_cast<CastShootAction*>(this))
        return false;

    // Hunter Auto Shot also reports no action threat and has its own isUseful override.
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(AI_VALUE2(uint32, "spell id", spell));
    return !spellInfo || !spellInfo->IsAutoRepeatRangedSpell();
}

bool CastKnockbackSpellAction::IsBlocked(Player* bot, uint32 noKnockbackGlyph)
{
    return bot->GetMap()->IsDungeon() && !bot->HasAura(noKnockbackGlyph);
}

bool CastKnockbackSpellAction::isUseful()
{
    return !IsBlocked(bot, _noKnockbackGlyph) && CastSpellAction::isUseful();
}

bool CastSpellAction::isUseful()
{
    auto const traceDecision = [this](bool useful, Unit const* target, char const* reason)
    {
        if (spell == "consecration")
            TraceTribunalConsecration(botAI, target, "useful", reason, useful);
        if (spell == "totemic recall" && bot->GetMapId() == MAP_HALLS_OF_STONE &&
            sLog->ShouldLog("playerbots.krystallus", LOG_LEVEL_TRACE))
            LOG_TRACE("playerbots.krystallus",
                      "krystallus-recall-action app_ms={} instance={} shaman={} combat={} useful={} reason={} "
                      "target_value=\"{}\" target_guid={} target_entry={}",
                      getMSTime(), bot->GetInstanceId(), bot->GetGUID().GetCounter(), bot->IsInCombat(), useful, reason,
                      GetTargetName(), target ? target->GetGUID().GetCounter() : 0, target ? target->GetEntry() : 0);
        return useful;
    };

    if (botAI->IsInVehicle() && !botAI->IsInVehicle(false, false, true))
        return traceDecision(false, nullptr, "vehicle");

    if (spell == "mount" && !bot->IsMounted() && !bot->IsInCombat())
        return true;

    if (spell == "mount" && bot->IsInCombat())
    {
        bot->Dismount();
        return false;
    }

    Unit* spellTarget = GetTarget();
    if (!spellTarget)
        return traceDecision(false, nullptr, "no_target");
    if (!spellTarget->IsInWorld())
        return traceDecision(false, spellTarget, "target_not_in_world");
    if (spellTarget->GetMapId() != bot->GetMapId())
        return traceDecision(false, spellTarget, "target_other_map");

    if (!CanStartAttack(spellTarget))
        return traceDecision(false, spellTarget, "assist_gate");

    // float combatReach = bot->GetCombatReach() + target->GetCombatReach();
    // if (!PlayerbotAI::IsRanged(bot))
    //     combatReach += 4.0f / 3.0f;

    bool const useful = AI_VALUE2(bool, "spell cast useful", spell);
    return traceDecision(useful, spellTarget, useful ? "passed" : "spell_cast_useful");
    // && ServerFacade::instance().GetDistance2d(bot, target) <= (range + combatReach);
}

// A body out of sight is still to be raised: the cast check fails on sight, and an impossible action never pushes its
// prerequisite, so the healer stood beside the mage's body on Taldaram's platform rim for nine minutes without
// stepping to where it could be seen (Ahn'kahet, runs 2033, 2034). The walk to sight comes first; the cast follows.
bool ResurrectPartyMemberAction::isPossible()
{
    Unit* target = GetTarget();
    if (target && !bot->IsWithinLOSInMap(target, VMAP::ModelIgnoreFlags::M2))
        return true;
    return CastSpellAction::isPossible();
}

bool CastSpellAction::isPossible()
{
    if (botAI->IsInVehicle() && !botAI->IsInVehicle(false, false, true))
    {
        if (spell == "consecration")
            TraceTribunalConsecration(botAI, GetTarget(), "possible", "vehicle", false);
        if (!sPlayerbotAIConfig.LogInGroupOnly || (bot->GetGroup() && botAI->HasGameClientMaster()))
            LOG_DEBUG("playerbots", "Can cast spell failed. Vehicle. - bot name: {}", bot->GetName());

        return false;
    }

    if (spell == "mount" && !bot->IsMounted() && !bot->IsInCombat())
        return true;

    if (spell == "mount" && bot->IsInCombat())
    {
        if (!sPlayerbotAIConfig.LogInGroupOnly || (bot->GetGroup() && botAI->HasGameClientMaster()))
            LOG_DEBUG("playerbots", "Can cast spell failed. Mount. - bot name: {}", bot->GetName());

        bot->Dismount();
        return false;
    }

    // Spell* currentSpell = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL); //not used, line marked for removal.
    bool const possible = botAI->CanCastSpell(spell, GetTarget());
    if (spell == "consecration")
        TraceTribunalConsecration(botAI, GetTarget(), "possible", possible ? "passed" : "cast_check", possible);
    return possible;
}

CastMeleeSpellAction::CastMeleeSpellAction(
    PlayerbotAI* botAI, std::string const spell) : CastSpellAction(botAI, spell)
{
    range = ATTACK_DISTANCE;
}

bool CastMeleeSpellAction::isUseful()
{
    Unit* target = GetTarget();
    if (!target || !bot->IsWithinMeleeRange(target))
    {
        if (spell == "consecration")
            TraceTribunalConsecration(botAI, target, "useful", target ? "target_outside_melee" : "no_target", false);
        return false;
    }

    return CastSpellAction::isUseful();
}

CastMeleeDebuffSpellAction::CastMeleeDebuffSpellAction(
    PlayerbotAI* botAI, std::string const spell, bool isOwner, float needLifeTime) :
    CastDebuffSpellAction(botAI, spell, isOwner, needLifeTime)
{
    range = ATTACK_DISTANCE;
}

bool CastMeleeDebuffSpellAction::isUseful()
{
    Unit* target = GetTarget();
    if (!target || !bot->IsWithinMeleeRange(target))
        return false;

    return CastDebuffSpellAction::isUseful();
}

bool CastAuraSpellAction::isUseful()
{
    if (!GetTarget() || !CastSpellAction::isUseful())
        return false;

    Aura* aura = botAI->GetAura(spell, GetTarget(), isOwner, checkDuration);
    return BuffBelowRefreshTarget(botAI, aura, beforeDuration);
}

bool CastBuffSpellAction::isUseful()
{
    Unit* target = GetTarget();
    if (!target || !CastSpellAction::isUseful())
        return false;

    Aura* aura = botAI->GetAura(spell, target, isOwner, checkDuration);
    return BuffBelowRefreshTarget(botAI, aura, beforeDuration);
}

bool CastBuffSpellAction::Execute(Event /*event*/)
{
    botAI->forceRebuff.NoteBuffWork();

    return botAI->CastSpell(spell, GetTarget());
}

bool GroupBuffSpellAction::isUseful()
{
    Unit* target = GetTarget();
    if (!target || !CastSpellAction::isUseful())
        return false;

    if (ai::buff::IsGroupVariantEnabled(bot, spell))
    {
        std::string const groupVariant = ai::buff::GroupVariantFor(spell);
        if (!groupVariant.empty() && !BuffBelowRefreshTarget(
                botAI, botAI->GetAura(groupVariant, target, isOwner, checkDuration), beforeDuration))
            return false;
    }

    Aura* aura = botAI->GetAura(spell, target, isOwner, checkDuration);
    return BuffBelowRefreshTarget(botAI, aura, beforeDuration);
}

bool GroupBuffSpellAction::Execute(Event /*event*/)
{
    botAI->forceRebuff.NoteBuffWork();

    std::string missingReagentGroupName;
    std::string const castName = ai::buff::UpgradeToGroupIfAppropriate(
        bot, botAI, spell, &missingReagentGroupName);

    if (!botAI->CastSpell(castName, GetTarget()))
        return false;

    if (!missingReagentGroupName.empty())
        ai::buff::TryAnnounceMissingBuffReagents(botAI, spell, missingReagentGroupName);

    return true;
}

CastEnchantItemMainHandAction::CastEnchantItemMainHandAction(
    PlayerbotAI* botAI, std::string const spell) : CastSpellAction(botAI, spell) {}

bool CastEnchantItemMainHandAction::Execute(Event /*event*/)
{
    Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
    return item && botAI->CastSpell(spell, bot, item);
}

bool CastEnchantItemMainHandAction::isPossible()
{
    Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
    if (!item || item->GetTemplate()->SubClass == ITEM_SUBCLASS_WEAPON_MISC ||
        item->GetTemplate()->SubClass == ITEM_SUBCLASS_WEAPON_FISHING_POLE ||
        item->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT))
    {
        return false;
    }

    return botAI->CanCastSpell(spell, bot, item);
}

CastEnchantItemOffHandAction::CastEnchantItemOffHandAction(
    PlayerbotAI* botAI, std::string const spell) : CastSpellAction(botAI, spell) {}

bool CastEnchantItemOffHandAction::Execute(Event /*event*/)
{
    Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
    return item && botAI->CastSpell(spell, bot, item);
}

bool CastEnchantItemOffHandAction::isPossible()
{
    Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
    if (!item || item->GetTemplate()->SubClass == ITEM_SUBCLASS_WEAPON_MISC ||
        item->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT))
    {
        return false;
    }

    return botAI->CanCastSpell(spell, bot, item);
}

CastHealingSpellAction::CastHealingSpellAction(PlayerbotAI* botAI, std::string const spell, uint8 estAmount,
                                               HealingManaEfficiency manaEfficiency, bool isOwner)
    : CastAuraSpellAction(botAI, spell, isOwner), manaEfficiency(manaEfficiency), estAmount(estAmount)
{
    range = botAI->GetRange("heal");
}

bool CastHealingSpellAction::isUseful() { return CastAuraSpellAction::isUseful(); }

bool CastAoeHealSpellAction::isUseful() { return CastSpellAction::isUseful(); }

CastCureSpellAction::CastCureSpellAction(
    PlayerbotAI* botAI, std::string const spell) : CastSpellAction(botAI, spell)
{
    range = botAI->GetRange("heal");
}

Value<Unit*>* CurePartyMemberAction::GetTargetValue()
{
    std::string const qualifier = std::to_string(dispelType) + " " + spell;
    return context->GetValue<Unit*>("party member to dispel", qualifier);
}

Value<Unit*>* BuffOnPartyAction::GetTargetValue()
{
    return context->GetValue<Unit*>("party member without aura", spell);
}

Value<Unit*>* GroupBuffOnPartyAction::GetTargetValue()
{
    return context->GetValue<Unit*>("party member without aura", MakeAuraQualifierForBuff(spell));
}

CastShootAction::CastShootAction(
    PlayerbotAI* botAI) : CastSpellAction(botAI, "shoot"), shootSpellId(0)
{
    if (Item* const pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED))
    {
        spell = "shoot";

        switch (pItem->GetTemplate()->SubClass)
        {
            case ITEM_SUBCLASS_WEAPON_GUN:
                spell += " gun";
                shootSpellId = 3018;
                break;
            case ITEM_SUBCLASS_WEAPON_BOW:
                spell += " bow";
                shootSpellId = 3018;
                break;
            case ITEM_SUBCLASS_WEAPON_CROSSBOW:
                spell += " crossbow";
                shootSpellId = 3018;
                break;
            case ITEM_SUBCLASS_WEAPON_THROWN:
                spell = "throw";
                shootSpellId = 2764;
                break;
        }
    }
}

bool CastShootAction::isPossible()
{
    if (shootSpellId)
        return botAI->CanCastSpell(shootSpellId, GetTarget(), false);

    return CastSpellAction::isPossible();
}

bool CastShootAction::Execute(Event /*event*/)
{
    Unit* target = GetTarget();
    if (!CanStartAttack(target))
        return false;

    if (shootSpellId)
        return botAI->CastSpell(shootSpellId, target);

    return botAI->CastSpell(spell, target);
}

Value<Unit*>* CastDebuffSpellOnAttackerAction::GetTargetValue()
{
    return context->GetValue<Unit*>("attacker without aura", spell);
}

Value<Unit*>* CastDebuffSpellOnMeleeAttackerAction::GetTargetValue()
{
    return context->GetValue<Unit*>("melee attacker without aura", spell);
}

CastBuffSpellAction::CastBuffSpellAction(
    PlayerbotAI* botAI, std::string const spell, bool checkIsOwner, uint32 beforeDuration)
    : CastAuraSpellAction(botAI, spell, checkIsOwner, false, beforeDuration)
{
    range = botAI->GetRange("spell");
}

Value<Unit*>* CastSpellOnEnemyHealerAction::GetTargetValue()
{
    return context->GetValue<Unit*>("enemy healer target", spell);
}

Value<Unit*>* CastSnareSpellAction::GetTargetValue() { return context->GetValue<Unit*>("snare target", spell); }

Value<Unit*>* CastCrowdControlSpellAction::GetTargetValue() { return context->GetValue<Unit*>("cc target", getName()); }

bool CastCrowdControlSpellAction::Execute(Event /*event*/) { return botAI->CastSpell(getName(), GetTarget()); }

bool CastCrowdControlSpellAction::isPossible() { return botAI->CanCastSpell(getName(), GetTarget()); }

bool CastCrowdControlSpellAction::isUseful() { return true; }

std::string const CastProtectSpellAction::GetTargetName() { return "party member to protect"; }

bool CastProtectSpellAction::isUseful() { return GetTarget() && !botAI->HasAura(spell, GetTarget()); }

bool CastVehicleSpellAction::isPossible()
{
    uint32 spellId = AI_VALUE2(uint32, "vehicle spell id", spell);
    return botAI->CanCastVehicleSpell(spellId, GetTarget());
}

bool CastVehicleSpellAction::isUseful() { return botAI->IsInVehicle(false, true); }

bool CastVehicleSpellAction::Execute(Event /*event*/)
{
    uint32 spellId = AI_VALUE2(uint32, "vehicle spell id", spell);
    return botAI->CastVehicleSpell(spellId, GetTarget());
}

// Creatures pass over a victim that is confused or in a stun damage breaks while another one is free
// (ThreatReference::ShouldBeSuppressed), and stay on their top threat only when every victim is. Caught in a group-wide
// crowd control together with the main tank, the one who breaks out becomes the only target: two mobs left the webbed
// tank for the mage, dead in 2 s (Ahn'kahet Blinding Webs, an_merge realm 7); the Maiden of Grief turned from the tank
// to the rogue or mage after 15 of her 30 Shocks of Sorrow, each time right after Every Man for Himself, and killed two
// (hos-run-2026-12-14 h3 realms 3, 4). A player waits it out with the tank.
// Only what creatures pass over (a root, a fear or an unbreakable stun is no reason to wait), and not against players,
// who pick their targets without a threat list.
static bool PassedOverByCreatures(Unit const* unit)
{
    return unit->HasAuraType(SPELL_AURA_MOD_CONFUSE) || unit->HasBreakableByDamageAuraType(SPELL_AURA_MOD_STUN);
}

static bool BreakingOutDrawsTheTanksFoes(PlayerbotAI* botAI, Player* bot)
{
    if (!bot->IsInCombat() || PlayerbotAI::IsTank(bot) || bot->InBattleground() || bot->InArena() ||
        !PassedOverByCreatures(bot))
        return false;
    Unit* tank = botAI->GetAiObjectContext()->GetValue<Unit*>("main tank")->Get();
    return tank && tank != bot && tank->IsAlive() && tank->IsInCombat() && tank->IsInMap(bot) &&
           PassedOverByCreatures(tank);
}

bool CastEveryManForHimselfAction::isUseful()
{
    return !BreakingOutDrawsTheTanksFoes(botAI, bot) && CastSpellAction::isUseful();
}

bool CastWillOfTheForsakenAction::isUseful()
{
    return !BreakingOutDrawsTheTanksFoes(botAI, bot) && CastSpellAction::isUseful();
}

bool CastEveryManForHimselfAction::isPossible()
{
    uint32 spellId = AI_VALUE2(uint32, "spell id", spell);
    return spellId && !HasSpellOrCategoryCooldown(bot, spellId);
}

bool CastWillOfTheForsakenAction::isPossible()
{
    uint32 spellId = AI_VALUE2(uint32, "spell id", spell);
    return spellId && !HasSpellOrCategoryCooldown(bot, spellId);
}

bool UseTrinketAction::Execute(Event /*event*/)
{
    Item* trinket1 = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_TRINKET1);

    if (trinket1 && UseTrinket(trinket1))
        return true;

    Item* trinket2 = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_TRINKET2);
    if (trinket2 && UseTrinket(trinket2))
        return true;

    return false;
}

bool UseTrinketAction::UseTrinket(Item* item)
{
    if (bot->CanUseItem(item) != EQUIP_ERR_OK || bot->IsNonMeleeSpellCast(true))
        return false;

    uint8 bagIndex = item->GetBagSlot();
    uint8 slot = item->GetSlot();
    uint8 cast_count = 1;
    ObjectGuid item_guid = item->GetGUID();
    uint32 glyphIndex = 0;
    uint8 castFlags = 0;
    uint32 targetFlag = TARGET_FLAG_NONE;
    uint32 spellId = 0;
    int32 itemSpellCooldown = 0;
    uint32 itemSpellCategory = 0;
    int32 itemSpellCategoryCooldown = 0;

    for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
    {
        if (item->GetTemplate()->Spells[i].SpellId > 0 &&
            item->GetTemplate()->Spells[i].SpellTrigger == ITEM_SPELLTRIGGER_ON_USE)
        {
            spellId = item->GetTemplate()->Spells[i].SpellId;
            itemSpellCooldown = item->GetTemplate()->Spells[i].SpellCooldown;
            itemSpellCategory = item->GetTemplate()->Spells[i].SpellCategory;
            itemSpellCategoryCooldown = item->GetTemplate()->Spells[i].SpellCategoryCooldown;
            uint64 const itemCooldownKey = (static_cast<uint64>(item->GetEntry()) << 32) | spellId;
            uint32 const now = getMSTime();

            if (itemSpellCooldown > 0)
            {
                auto const itemCooldownItr = trinketItemCooldownExpiries.find(itemCooldownKey);
                if (itemCooldownItr != trinketItemCooldownExpiries.end())
                {
                    if (itemCooldownItr->second > now)
                        return false;

                    trinketItemCooldownExpiries.erase(itemCooldownItr);
                }
            }

            if (itemSpellCategory && itemSpellCategoryCooldown > 0)
            {
                auto const categoryCooldownItr = trinketCategoryCooldownExpiries.find(itemSpellCategory);
                if (categoryCooldownItr != trinketCategoryCooldownExpiries.end())
                {
                    if (categoryCooldownItr->second > now)
                        return false;

                    trinketCategoryCooldownExpiries.erase(categoryCooldownItr);
                }
            }

            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
            if (!spellInfo || !spellInfo->IsPositive())
                return false;

            bool applyAura = false;
            bool restoresMana = false;
            bool improvesManaEfficiency = false;
            bool defensiveTankEffect = false;
            for (int i = 0; i < MAX_SPELL_EFFECTS; i++)
            {
                SpellEffectInfo const& effectInfo = spellInfo->Effects[i];
                if (effectInfo.Effect == SPELL_EFFECT_APPLY_AURA)
                    applyAura = true;

                restoresMana = restoresMana || IsManaRestoreEffect(effectInfo);
                improvesManaEfficiency = improvesManaEfficiency || IsManaEfficiencyEffect(effectInfo);
                defensiveTankEffect = defensiveTankEffect || IsDefensiveTankEffect(effectInfo);
            }

            if (!applyAura && !restoresMana)
                return false;

            if (restoresMana || improvesManaEfficiency)
            {
                if (!AI_VALUE2(bool, "has mana", "self target"))
                    return false;

                uint8 const manaPct = AI_VALUE2(uint8, "mana", "self target");
                if ((restoresMana && manaPct >= sPlayerbotAIConfig.MediumMana) ||
                    manaPct >= sPlayerbotAIConfig.HighMana)
                {
                    return false;
                }
            }

            if (defensiveTankEffect)
            {
                uint8 const healthPct = AI_VALUE2(uint8, "health", "self target");
                if (healthPct > sPlayerbotAIConfig.LowHealth)
                    return false;
            }

            auto const& mixedTriggerTrinketSpellIds = GetMixedTriggerTrinketSpellIds();
            // Exclude trinkets that expose the same spell as both ON_EQUIP and ON_USE across
            // item templates. Those are equip/proc effects leaking into the active-use path,
            // as seen with the error versions of Oracle Talisman of Ablution (44870) and
            // Frenzyheart Insignia of Fury (44869).
            if (mixedTriggerTrinketSpellIds.find(spellId) != mixedTriggerTrinketSpellIds.end())
                return false;

            if (!botAI->CanCastSpell(spellId, bot, false, nullptr, item))
                return false;

            break;
        }
    }

    if (!spellId)
        return false;

    WorldPacket packet(CMSG_USE_ITEM);
    packet << bagIndex << slot << cast_count << spellId << item_guid << glyphIndex << castFlags;

    targetFlag = TARGET_FLAG_NONE;
    packet << targetFlag << bot->GetPackGUID();

    // HandleUseItemOpcode can destroy the trinket on its last charge.
    uint32 const itemId = item->GetEntry();
    bot->GetSession()->HandleUseItemOpcode(packet);

    uint32 const now = getMSTime();
    uint32 const cooldownDelay = bot->GetSpellHistory()->GetRemainingCooldown(spellId);
    if (cooldownDelay > 0)
    {
        if (itemSpellCooldown > 0)
        {
            uint64 const itemCooldownKey = (static_cast<uint64>(itemId) << 32) | spellId;
            trinketItemCooldownExpiries[itemCooldownKey] = now + static_cast<uint32>(itemSpellCooldown);
        }

        if (itemSpellCategory && itemSpellCategoryCooldown > 0)
        {
            trinketCategoryCooldownExpiries[itemSpellCategory] = now + static_cast<uint32>(itemSpellCategoryCooldown);
        }
    }

    return true;
}

Value<Unit*>* BuffOnMainTankAction::GetTargetValue() { return context->GetValue<Unit*>("main tank", spell); }

bool CastDebuffSpellAction::isUseful()
{
    Unit* target = GetTarget();
    if (!target || !target->IsAlive() || !target->IsInWorld())
        return false;

    return CastAuraSpellAction::isUseful() &&
           (target->GetHealth() / AI_VALUE(float, "estimated group dps")) >= needLifeTime;
}

OffhealAction::OffhealAction(PlayerbotAI* botAI)
    : CastSpellAction(botAI, OffhealSpellName(botAI->GetBot()))
{
}
