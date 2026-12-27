/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "PoSTriggers.h"
#include "Playerbots.h"
#include "EncounterHelpers.h"
#include "ThreatHelpers.h"

bool IckAndKrickTrigger::IsActive()
{
    return FindThreatTarget(bot, "ick");
}

bool GarfrostPermafrostTrigger::IsActive()
{
    // Permafrost skips any target with a Saronite Rock between it and Garfrost, and each stack lasts only 3 s without
    // a refresh (70336), so a few seconds behind a rock clear them all. The tank takes Garfrost with him (the boss
    // walks round the rock). Each stack also raises damage taken (aura 87), and Deep Freeze (72930) bursts after
    // 14 s for 6000 frost (70384) that the stacks multiply: 4.8-5.8k on a cleared tank or mage, 28-67k on a rogue
    // or priest still carrying them. Melee and the healer used to stay out (heroic run1288-1291, low gear, the
    // boss outlived the lost damage) and took 17 of 17 Garfrost deaths in 38 h5g fights (pos-run-2026-12-08,
    // stacks up to 30 or a Deep Freeze burst), so everyone hides now.
    Unit* boss = FindThreatTarget(bot, "forgemaster garfrost");
    if (!boss || !boss->IsInCombat())
        return false;

    Aura* permafrost = bot->GetAura(SPELL_PERMAFROST_AURA_HC);
    if (!permafrost)
        permafrost = bot->GetAura(SPELL_PERMAFROST_AURA);
    uint8 const stacks = permafrost ? permafrost->GetStackAmount() : 0;

    Aura* deepFreeze = bot->GetAura(SPELL_DEEP_FREEZE_AURA_HC);
    if (!deepFreeze)
        deepFreeze = bot->GetAura(SPELL_DEEP_FREEZE_AURA);

    // Behind the rock the stacks stop refreshing and drop, which releases the trigger; a Deep Freeze target stays
    // for the burst's last 6 s so it lands on no stacks.
    bool hide;
    if (deepFreeze && (stacks >= 2 || deepFreeze->GetDuration() <= 6 * IN_MILLISECONDS))
        hide = true;
    else
    {
        uint8 const hideAtStacks = botAI->IsTank(bot) ? 8 : botAI->IsRanged(bot) && !botAI->IsHeal(bot) ? 6 : 10;
        hide = stacks >= hideAtStacks;
    }
    if (!hide)
        return false;

    return bot->FindNearestGameObject(GO_SARONITE_ROCK, 80.0f) != nullptr;
}

Unit* DeepFreezeVictim(PlayerbotAI* botAI, Player* bot, Aura*& deepFreeze)
{
    Unit* boss = FindThreatTarget(bot, "forgemaster garfrost");
    if (!boss || !boss->IsInCombat())
        return nullptr;

    for (ObjectGuid const& guid : botAI->GetAiObjectContext()->GetValue<GuidVector>("group members")->Get())
    {
        Unit* member = botAI->GetUnit(guid);
        if (!member || !member->IsAlive())
            continue;
        deepFreeze = member->GetAura(SPELL_DEEP_FREEZE_AURA_HC);
        if (!deepFreeze)
            deepFreeze = member->GetAura(SPELL_DEEP_FREEZE_AURA);
        if (deepFreeze)
            return member;
    }
    return nullptr;
}

Unit* HoarfrostTarget(Player* bot, int32& castLeft)
{
    if (!bot->IsInCombat())
        return nullptr;
    Creature* rimefang = bot->FindNearestCreature(NPC_RIMEFANG, 200.0f);
    if (!rimefang)
        return nullptr;
    Spell* spell = rimefang->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    if (!spell || spell->GetSpellInfo()->Id != RIMEFANG_SPELL_HOARFROST)
        return nullptr;
    castLeft = spell->GetCastTimeRemaining();
    return spell->m_targets.GetUnitTarget();
}

char const* HoarfrostSelfSave(PlayerbotAI* botAI, Player* bot, int32 castLeft)
{
    // Only when the hit could kill: 9.8k at most, and a stun after it.
    if (castLeft > 1500 || bot->GetHealth() >= 12000)
        return nullptr;
    char const* spell = bot->getClass() == CLASS_MAGE    ? "ice block"
                        : bot->getClass() == CLASS_ROGUE ? "cloak of shadows"
                                                         : nullptr;
    return spell && botAI->CanCastSpell(spell, bot) ? spell : nullptr;
}

bool HoarfrostTrigger::IsActive()
{
    int32 castLeft = 0;
    Unit* target = HoarfrostTarget(bot, castLeft);
    if (!target || !target->IsAlive())
        return false;
    if (target == bot && HoarfrostSelfSave(botAI, bot, castLeft))
        return true;
    if (botAI->IsHeal(bot))
        return true;
    return target != bot && !botAI->IsTank(bot) && bot->GetExactDist2d(target) < HOARFROST_CLEAR;
}

bool HealerCanReach(Player* bot, Unit* target)
{
    return bot->GetExactDist(target) < sPlayerbotAIConfig.HealDistance && bot->IsWithinLOSInMap(target);
}

Unit* GlacialStrikeVictim(PlayerbotAI* botAI)
{
    Unit* victim = nullptr;
    for (ObjectGuid const& guid : botAI->GetAiObjectContext()->GetValue<GuidVector>("group members")->Get())
    {
        Unit* member = botAI->GetUnit(guid);
        if (!member || !member->IsAlive() || member->IsFullHealth())
            continue;
        if (!member->HasAura(SPELL_GLACIAL_STRIKE) && !member->HasAura(SPELL_GLACIAL_STRIKE_HC) &&
            !member->HasAura(SPELL_GLACIAL_STRIKE_HC2))
            continue;
        if (!victim || member->GetHealthPct() < victim->GetHealthPct())
            victim = member;
    }
    return victim;
}

bool GlacialStrikeTrigger::IsActive() { return botAI->IsHeal(bot) && GlacialStrikeVictim(botAI); }

bool DeepFreezeTrigger::IsActive()
{
    Aura* deepFreeze = nullptr;
    Unit* frozen = DeepFreezeVictim(botAI, bot, deepFreeze);
    if (!frozen)
        return false;

    // Ice Block makes the mage immune when the burst lands.
    if (frozen == bot && bot->getClass() == CLASS_MAGE)
        return deepFreeze->GetDuration() <= 2500 && botAI->CanCastSpell("ice block", bot);
    // Cloak of Shadows: 90% to resist the burst; the debuff has no dispel type, so it stays (rogue took 35.6k at 12 Permafrost, pos_icy r7).
    if (frozen == bot && bot->getClass() == CLASS_ROGUE)
        return deepFreeze->GetDuration() <= 2500 && botAI->CanCastSpell("cloak of shadows", bot);

    // Start rounding the rock before the shield window. Six seconds left the shaman out of sight (d1 r2).
    if (!botAI->IsHeal(bot) || deepFreeze->GetDuration() > 10000)
        return false;
    return (frozen != bot && !HealerCanReach(bot, frozen)) || DeepFreezeHeal(botAI, frozen, deepFreeze->GetDuration());
}

char const* DeepFreezeHeal(PlayerbotAI* botAI, Unit* frozen, int32 remaining)
{
    // An earlier shield broke on Permafrost ticks and Weakened Soul kept a second one off (pos_noaw r8).
    if (remaining > 6000)
        return nullptr;

    bool const weakened = frozen->HasAura(SPELL_WEAKENED_SOUL_POS);
    if (!weakened && botAI->CanCastSpell("power word: shield", frozen))
        return "power word: shield";
    // Pain Suppression lasts 8 s. Use the first sight window if the shield is locked out.
    if ((weakened || remaining <= 4000) && !frozen->HasAura(SPELL_PAIN_SUPPRESSION_POS) &&
        botAI->CanCastSpell("pain suppression", frozen))
        return "pain suppression";
    if (frozen->GetHealthPct() < 100.0f && botAI->CanCastSpell("flash heal", frozen))
        return "flash heal";
    return nullptr;
}

bool FreezingCircleTrigger::IsActive()
{
    if (!bot->IsInCombat())
        return false;
    Creature* stalker = bot->FindNearestCreature(NPC_FROSTBITE_STALKER, FREEZING_CIRCLE_DANGER);
    return stalker && stalker->IsAlive();
}

bool ColdwraithFirstTrigger::IsActive()
{
    if (!PlayerbotAI::IsDps(bot))
        return false;

    Unit* target = AI_VALUE(Unit*, "current target");
    if (target && target->GetEntry() == NPC_WRATHBONE_COLDWRAITH && target->IsAlive())
        return false;

    // Only casters already in the fight: "attackers" keeps an unpulled pack out of it.
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
        if (Unit* unit = botAI->GetUnit(guid))
            if (unit->GetEntry() == NPC_WRATHBONE_COLDWRAITH && unit->IsAlive())
                return true;
    return false;
}

std::vector<Position> IcyBlastPatches(Player* bot)
{
    std::vector<Position> patches = EncounterHelpers::GetDynamicObjectPositions(bot, 60.0f, 69628);
    std::vector<Position> const normal = EncounterHelpers::GetDynamicObjectPositions(bot, 60.0f, 69238);
    patches.insert(patches.end(), normal.begin(), normal.end());
    return patches;
}

bool BrandedDamageDealer(Player* bot)
{
    return PlayerbotAI::IsDps(bot) && (bot->HasAura(SPELL_OVERLORDS_BRAND) || bot->HasAura(SPELL_OVERLORDS_BRAND_DOT));
}

bool OverlordsBrandTrigger::IsActive()
{
    return BrandedDamageDealer(bot) && (bot->GetVictim() || bot->IsNonMeleeSpellCast(false));
}

bool TankDefensiveTrigger::IsActive()
{
    if (bot->getClass() != CLASS_PALADIN || !botAI->IsTank(bot) || bot->GetHealthPct() >= 60.0f)
        return false;

    uint32 onMe = 0;
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
        if (Unit* unit = botAI->GetUnit(guid))
            if (unit->IsAlive() && unit->GetVictim() == bot)
                ++onMe;
    return onMe >= 3;
}

std::vector<Position> ToxicWastePools(Player* bot)
{
    std::vector<Position> pools = EncounterHelpers::GetDynamicObjectPositions(bot, 40.0f, 70436);
    std::vector<Position> const normal = EncounterHelpers::GetDynamicObjectPositions(bot, 40.0f, 69024);
    pools.insert(pools.end(), normal.begin(), normal.end());
    return pools;
}

// Not for Ick's Pursuit target or during Poison Nova: the Ick action runs those, away from him. Pools outlive Ick:
// the group stood in them through Krick's outro (19 of 124 ticks in pos_toxic).
bool KrickToxicWasteTrigger::IsActive()
{
    Unit* ick = FindThreatTarget(bot, "ick");
    if (bot->HasAura(SPELL_PURSUIT) ||
        (ick && ick->HasUnitState(UNIT_STATE_CASTING) &&
         (ick->FindCurrentSpellBySpellId(SPELL_POISON_NOVA_POS) ||
          ick->FindCurrentSpellBySpellId(SPELL_POISON_NOVA_POS_HC))))
        return false;
    for (Position const& pool : ToxicWastePools(bot))
        if (pool.GetExactDist2d(bot) < TOXIC_WASTE_CLEAR)
            return true;
    return false;
}

std::vector<Creature*> CastingNecrolytes(Player* bot)
{
    // A Wrathbone Coldwraith's Frostbolt too (3 s cast, 7.6-10.4k): 7 of them landed in the first 25 s of an upper
    // ambush, 32k, more than the tank's health, and the first interrupt came at 9.3 s (22 runs, fix27/frostbolt.py).
    std::vector<Creature*> casting;
    for (uint32 entry : {NPC_DEATHWHISPER_NECROLYTE, uint32(NPC_WRATHBONE_COLDWRAITH)})
    {
        std::list<Creature*> casters;
        bot->GetCreatureListWithEntryInGrid(casters, entry, 36.0f);
        for (Creature* caster : casters)
            // Not a bolt already in the air: nothing is left to interrupt, and the Counterspell spent on one was missing
            // for the next, which killed the priest (hfull873 realm 2; 65 of 369 interrupts there went that way).
            if (caster->IsAlive() && caster->IsInCombat() && caster->IsNonMeleeSpellCast(false))
                casting.push_back(caster);
    }
    return casting;
}

bool NecrolyteCastTrigger::IsActive() { return !CastingNecrolytes(bot).empty(); }

std::vector<Position> FallingIcicles(Player* bot)
{
    std::list<Creature*> icicles;
    bot->GetCreatureListWithEntryInGrid(icicles, NPC_COLLAPSING_ICICLE, 20.0f);
    std::vector<Position> falling;
    for (Creature* icicle : icicles)
        // Landed: the aura that hits is gone, the empty cast that began with it still runs. Nothing more comes of it,
        // yet the priest was kept off it for 3 s and out of sight of a dying shaman (hpass1102 realm 1).
        if (icicle->IsAlive() && icicle->GetDisplayId() == icicle->GetNativeDisplayId() &&
            (icicle->HasAura(SPELL_ICICLE_FALL) || !icicle->FindCurrentSpellBySpellId(SPELL_ICICLE_DUMMY)))
            falling.push_back(icicle->GetPosition());
    return falling;
}

bool CollapsingIcicleTrigger::IsActive()
{
    for (Position const& icicle : FallingIcicles(bot))
        if (icicle.GetExactDist2d(bot) < ICICLE_CLEAR)
            return true;
    return false;
}

bool RimefangIcyBlastTrigger::IsActive()
{
    if (!FindThreatTarget(bot, "scourgelord tyrannus"))
        return false;
    for (Position const& patch : IcyBlastPatches(bot))
        if (patch.GetExactDist2d(bot) < ICY_BLAST_CLEAR)
            return true;
    return false;
}

bool TyrannusTrigger::IsActive()
{
    return FindThreatTarget(bot, "scourgelord tyrannus");
}
