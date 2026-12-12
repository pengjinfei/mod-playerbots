/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "FoSTriggers.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"

bool MoveFromBronjahmTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "bronjahm");
    if (!boss)
        return false;

    // The fragment spawns where the target stands when the 4 s debuff ends and walks to Bronjahm; the farther out it
    // appears, the longer the group has to kill it (heroic run1125: one fragment reached him and healed 34% -> 61%).
    // Hold the distance for the whole debuff, not only during his cast.
    if (!bot->HasAura(SPELL_CORRUPT_SOUL))
        return false;

    return true;
}

bool SwitchToSoulFragment::IsActive()
{
    if (!FindThreatTarget(bot, "bronjahm"))
        return false;

    Unit* corruptedSoul = bot->FindNearestCreature(NPC_CORRUPTED_SOUL_FRAGMENT, 50.0f);
    bool activeSoulExists = corruptedSoul && corruptedSoul->IsAlive();

    if (!activeSoulExists)
        return false;

    return true;
}

bool BronjahmPositionTrigger::IsActive()
{
    if (!FindThreatTarget(bot, "bronjahm"))
        return false;

    if (bot->HasAura(SPELL_CORRUPT_SOUL))
        return false;

    return true;
}

bool BronjahmStormPhase(Unit* boss) { return boss && boss->HasUnitFlag(UNIT_FLAG_DISABLE_MOVE); }

bool ReaperNovaReaches(Player* bot, float x, float y, float margin)
{
    std::list<Creature*> reapers;
    bot->GetCreatureListWithEntryInGrid(reapers, NPC_SOULGUARD_REAPER, REAPER_NOVA_RADIUS + 20.0f);
    for (Creature* reaper : reapers)
        // One that is on the bot follows him: stepping away only drags it off the tank (fos_k7 realm4, 50 yd, dead).
        if (reaper->IsAlive() && reaper->IsInCombat() && reaper->GetVictim() != bot &&
            reaper->GetExactDist2d(x, y) < REAPER_NOVA_RADIUS + margin)
            return true;
    return false;
}

bool ReaperFrostNovaTrigger::IsActive()
{
    // Healer and ranged stand out of it, as players do; inside it they took 16 novas a run at pack 180, the healer
    // 3.5 of them, mostly 5-10 yd from the reaper (2026-12-13 fos_k3..fos_k5), and two of the three deaths there
    // were a healer and a mage in it. Melee cannot.
    if (!bot->IsInCombat() || botAI->IsTank(bot) || (!botAI->IsRanged(bot) && !botAI->IsHeal(bot)))
        return false;
    return ReaperNovaReaches(bot, bot->GetPositionX(), bot->GetPositionY(), 1.5f);
}

bool BronjahmFearWardTrigger::IsActive()
{
    // The healer took 13 of the 38 fears in the 2026-12-13 batches (fos_m..fos_k4), and a healer feared out of the
    // circle can neither heal the group through Magic's Bane nor himself on the slow walk back (fos_k4 realm8).
    // A priest healer wards himself for this phase.
    if (bot->getClass() != CLASS_PRIEST || !botAI->IsHeal(bot) || !bot->HasSpell(SPELL_FEAR_WARD))
        return false;

    return BronjahmStormPhase(FindThreatTarget(bot, "bronjahm")) && !bot->HasAura(SPELL_FEAR_WARD);
}

bool BronjahmTremorTotemTrigger::IsActive()
{
    // His Fear (68950) only picks someone inside the safe 10 yd, who then runs out into Soulstorm: every storm-phase
    // death checked in the 2026-12 regressions (5 of 5) came 1-5 s after a fear. Tremor Totem is the shaman's answer.
    if (bot->getClass() != CLASS_SHAMAN || !bot->HasSpell(SPELL_TREMOR_TOTEM))
        return false;

    Unit* boss = FindThreatTarget(bot, "bronjahm");
    if (!BronjahmStormPhase(boss))
        return false;

    // Drop it by him, not on the way in: the 2026-12-12 batches put it 11-29 yd out in 14 of 16 runs, where the storm
    // falls and a feared player's run ends; fears there still lasted the full 3 s.
    if (bot->GetExactDist2d(boss) > 8.0f)
        return false;

    return !AI_VALUE2(bool, "has totem", "tremor totem");
}

bool DevourerOfSoulsTrigger::IsActive()
{
    return FindThreatTarget(bot, "devourer of souls");
}
