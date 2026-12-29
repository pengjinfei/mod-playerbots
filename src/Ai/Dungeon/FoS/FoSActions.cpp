/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "FoSActions.h"

#include <cmath>
#include "FoSTriggers.h"

#include "Playerbots.h"
#include "ThreatHelpers.h"

bool MoveFromReaperNovaAction::Execute(Event /*event*/)
{
    std::list<Creature*> reapers;
    bot->GetCreatureListWithEntryInGrid(reapers, NPC_SOULGUARD_REAPER, REAPER_NOVA_RADIUS + 2.0f);
    Creature* reaper = nullptr;
    for (Creature* r : reapers)
        if (r->IsAlive() && r->IsInCombat() && r->GetVictim() != bot &&
            (!reaper || bot->GetExactDist2d(r) < bot->GetExactDist2d(reaper)))
            reaper = r;
    if (!reaper)
        return false;
    // Stay where the tank can be healed from: a healer stepped back to 30 yd, out of his sight on the ramp, and the
    // tank died on 70% of her mana (fos_k7 realm5).
    Unit* tank = AI_VALUE(Unit*, "main tank");
    // And the one she is healing: 5 yd from the tank the rogue was out of sight of the spot, she stepped in to see him
    // and back out again for 17 s, and he died at 29% unhealed (hfull874 realm 4).
    Unit* wounded = botAI->IsHeal(bot) ? AI_VALUE(Unit*, "party member to heal no los") : nullptr;

    // Straight out from him, turning up to 60 degrees either way for a spot clear of every reaper and in sight:
    // a short step back the way the bot is already standing, not a run across the room into the next pack.
    float const away = reaper->GetAngle(bot);
    float const out = REAPER_NOVA_RADIUS + 3.0f;
    for (float turn : {0.0f, 0.524f, -0.524f, 1.047f, -1.047f})
    {
        float const x = reaper->GetPositionX() + out * std::cos(away + turn);
        float const y = reaper->GetPositionY() + out * std::sin(away + turn);
        // The ground there, not the bot's height: on pack 732's ramp a spot 6 yd lower passed the sight checks at
        // his own height, and the healer down there never saw the tank again; he died on her 60% mana (fos_w realm4).
        float const z = bot->GetMapHeight(x, y, bot->GetPositionZ() + 2.0f);
        if (z == INVALID_HEIGHT || std::fabs(z - bot->GetPositionZ()) > 3.0f)
            continue;
        if (ReaperNovaReaches(bot, x, y, 2.5f) || !bot->IsWithinLOS(x, y, z))
            continue;
        if (tank && tank != bot &&
            (tank->GetExactDist2d(x, y) > 28.0f || !tank->IsWithinLOS(x, y, z + bot->GetCollisionHeight())))
            continue;
        if (wounded && wounded != bot && !wounded->IsWithinLOS(x, y, z + bot->GetCollisionHeight()))
            continue;
        return MoveTo(bot->GetMapId(), x, y, z, false, false, false, false, MovementPriority::MOVEMENT_FORCED);
    }
    return false;
}

bool MoveFromBronjahmAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "bronjahm");
    if (!boss)
        return false;

    constexpr float fragmentSpawnDistance = 25.0f;
    if (bot->GetExactDist2d(boss) < fragmentSpawnDistance)
        return FleePosition(boss->GetPosition(), fragmentSpawnDistance, 2000U);

    // Far enough: do not hold the tick, so the bot keeps casting while it waits for the debuff to run out.
    return false;
}

bool AttackCorruptedSoulFragmentAction::Execute(Event /*event*/)
{
    GuidVector targets = AI_VALUE(GuidVector, "possible targets");

    // If no valid skull target, search for corrupted soul fragment
    for (auto i = targets.begin(); i != targets.end(); ++i)
    {
        Unit* unit = botAI->GetUnit(*i);
        if (!unit || !unit->IsAlive())
            continue;

        if (unit->GetEntry() == NPC_CORRUPTED_SOUL_FRAGMENT)
        {
            // Mark corrupted soul fragment with skull if in group and not already marked
            if (Group* group = bot->GetGroup())
            {
                ObjectGuid currentSkullGuid = group->GetTargetIcon(7);
                if (currentSkullGuid.IsEmpty() || currentSkullGuid != unit->GetGUID())
                {
                    group->SetTargetIcon(7, bot->GetGUID(), unit->GetGUID());  // 7 = skull
                }
            }
            // In his storm phase melee wait for it inside the circle: it is walking to him, and chasing it out
            // means standing in the storm.
            Unit* boss = FindThreatTarget(bot, "bronjahm");
            if (BronjahmStormPhase(boss) && !botAI->IsRanged(bot) && unit->GetExactDist2d(boss) > 10.0f)
                break;

            // The skull alone did not move everyone: in run1125 a fragment walked into Bronjahm with 40k damage
            // on it. Damage dealers attack it directly; the tank keeps Bronjahm.
            if (botAI->IsDps(bot) && AI_VALUE(Unit*, "current target") != unit)
                return Attack(unit);
            break;
        }

    }

    return false;
}

bool BronjahmGroupPositionAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "bronjahm");
    if (!boss)
        return false;

    Aura* aura = botAI->GetAura("soulstorm", boss);
    bool hasAura = aura;

    Unit* corruptedSoul = bot->FindNearestCreature(NPC_CORRUPTED_SOUL_FRAGMENT, 50.0f);
    bool activeSoulExists = corruptedSoul && corruptedSoul->IsAlive();

    if (PlayerbotAI::IsTank(bot) && botAI->HasAggro(boss))
    {
        // If any corrupted soul exists, handle positioning carefully
        if (activeSoulExists)
        {
            GuidVector npcs = AI_VALUE(GuidVector, "nearest hostile npcs");
            for (auto& npc : npcs)
            {
                Unit* unit = botAI->GetUnit(npc);
                if (unit && unit->GetEntry() == NPC_CORRUPTED_SOUL_FRAGMENT)
                {
                    // Soul exists - check positions
                    float soulToBossDist = unit->GetExactDist2d(boss);
                    float tankToBossDist = bot->GetExactDist2d(boss);
                    float soulToTankDist = unit->GetExactDist2d(bot);

                    // Handle edge case: if soul is between tank and boss
                    // This happens when: (tankToBossDist > soulToBossDist) AND (soulToTankDist < tankToBossDist)
                    if (tankToBossDist > soulToBossDist && soulToTankDist < tankToBossDist)
                    {
                        // Calculate position 5 yards behind boss from the soul's perspective
                        float angle = boss->GetAngle(unit);                                  // Angle from boss to soul
                        float oppositeAngle = Position::NormalizeOrientation(angle + M_PI);  // Opposite direction

                        // Calculate position 5 yards behind boss
                        float x = boss->GetPositionX() + 5.0f * cos(oppositeAngle);
                        float y = boss->GetPositionY() + 5.0f * sin(oppositeAngle);
                        float z = boss->GetPositionZ();

                        return MoveTo(bot->GetMapId(), x, y, z, false, false, false, true,
                                      MovementPriority::MOVEMENT_NORMAL);
                    }

                    // If soul is near boss, flee from boss
                    if (soulToBossDist < 10.0f)
                        return FleePosition(unit->GetPosition(), 13.0f, 1000U);

                    // If soul exists but none of the above conditions, don't move to tank position yet
                    bot->SetFacingToObject(boss);
                    return true;
                }
            }
        }
        else
        {
            // No souls exist, safe to move to tank position
            if (bot->GetExactDist2d(BRONJAHM_TANK_POSITION) > 5.0f)
            {
                return MoveTo(bot->GetMapId(), BRONJAHM_TANK_POSITION.GetPositionX(),
                              BRONJAHM_TANK_POSITION.GetPositionY(), BRONJAHM_TANK_POSITION.GetPositionZ(), false,
                              false, false, true, MovementPriority::MOVEMENT_NORMAL);
            }
        }
    }
    else
    {
        float maxMovement = 10.0f;

        // Soulstorm hits everyone more than 10 yd (2D) from him (spell_bronjahm_soulstorm_targeting). At 35% he
        // teleports and roots (UNIT_FLAG_DISABLE_MOVE) about 4 s before the first tick; the visuals are auras, never
        // his current spell, so waiting for them left the group outside for the first ticks (2026-12-11 regression).
        // Everyone, fragment or not: the fragments walk to him, into the circle. Damage dealers held out by one took
        // the storm plus Magic's Bane and died from full health in about 3 s (2026-12-12 fos_cone realm4, fos_tremor
        // realm3); a healer held out took 4-10 ticks a run.
        // Stack on him, ranged too: Fear (68950, on someone within 10 yd) runs its target away from him, and from the
        // ranged spot at 6.5 yd that is outside within a second; the slowed walk back under the storm plus Magic's
        // Bane killed a warlock from full health in 2.5 s (2026-12-13 fos_jk realm5). Players stack on top of him.
        constexpr float stackDistance = 4.0f;
        if (bot->GetExactDist2d(boss) > stackDistance && (hasAura || BronjahmStormPhase(boss)))
        {
            // FORCED, like the hazard escapes elsewhere: at the default priority MoveTo refuses a new point until the
            // last move's time has run out, even when a cast stopped that move.
            float const step = fmin(bot->GetExactDist2d(boss) - 2.0f, maxMovement);
            float const angle = bot->GetAngle(boss);
            float const x = bot->GetPositionX() + std::cos(angle) * step;
            float const y = bot->GetPositionY() + std::sin(angle) * step;
            return MoveTo(bot->GetMapId(), x, y, boss->GetPositionZ(), false, false, false, true,
                          MovementPriority::MOVEMENT_FORCED);
        }
        else
            return false;
    }

    return false;
}

bool BronjahmGroupPositionAction::isUseful() { return true; }

// Well of Souls (36536, unselectable, NullCreatureAI): its aura ticks 70323 every second on everyone within 4 yd
// plus their own size. The generic avoid aoe never moved anyone out of it: up to 124k a run in it, and two deaths
// when the whole group went behind him for Wailing Souls into one (2026-12-13 fos_k7 realm7).
static bool InWellOfSouls(Player* bot, float x, float y)
{
    std::list<Creature*> wells;
    bot->GetCreatureListWithEntryInGrid(wells, NPC_WELL_OF_SOULS, 50.0f);
    for (Creature* well : wells)
        if (well->IsAlive() && well->GetExactDist2d(x, y) < 4.0f + bot->GetObjectSize() + 1.0f)
            return true;
    return false;
}

// 18 degrees: what Wailing Souls sweeps in 3 s, longer than any cast a bot starts beside it.
constexpr float SWEEP_CAST_MARGIN = 0.32f;

bool DevourerOfSoulsAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "devourer of souls");
    if (!boss)
        return false;

    // Wailing Souls: he roots facing one target and sweeps a beam 90 degrees from there (heroic run1121: ~130k damage
    // on the group). Behind him is outside the sweep. The tank goes too: he is rooted and passive for the sweep, and
    // a tank left in front took 17-23 of the 30 ticks (41-50k) and died in 3 of 4 regression runs (2026-12-11/12).
    bool const wailing = boss->FindCurrentSpellBySpellId(SPELL_WAILING_SOULS) ||
        boss->HasAura(SPELL_WAILING_SOULS_PERIODIC) || boss->HasAura(SPELL_WAILING_SOULS_PERIODIC_2);
    if (wailing)
    {
        // 68912 is a channel that tracks its target: until the cast ends he turns to whoever he picked, and the beam
        // starts there. So during the cast "behind him" is the side away from that player, wherever they go; going by
        // his current facing sent everyone, the picked player too, to one spot that he then turned to (2026-12-13
        // fos_tremor realm5 wipe: all five in front when the sweep began).
        bool const casting = boss->FindCurrentSpellBySpellId(SPELL_WAILING_SOULS);
        Unit* picked = nullptr;
        if (casting)
            if (Group* group = bot->GetGroup())
                for (GroupReference* ref = group->GetFirstMember(); ref && !picked; ref = ref->next())
                    if (Player* member = ref->GetSource(); member && member->HasAura(SPELL_WAILING_SOULS_TARGETING))
                        picked = member;
        // His own AI only waits while he casts: a mage 25 yd out finished her Fireball first, was still walking
        // in when the beam began and died, the only one of 28 picked in mid-cast (hfull874 realm 2).
        if (picked && picked != bot && picked->IsNonMeleeSpellCast(false))
            if (PlayerbotAI* pickedAI = GET_PLAYERBOT_AI(picked->ToPlayer()))
                pickedAI->RequestSpellInterrupt();

        // He keeps turning to the picked player, so no side is safe yet; but the band is as wide at 3 yd as at 20 and
        // leaving it backwards takes his distance plus 2 yd, so walk in during the 3 s cast. Straight in keeps the
        // angle the others take "behind" from. Standing still left him 7-22 yd out: 3-5 ticks, four deaths in
        // fos_final b1 and fos_k5 (17k-hp players die to 3 heroic ticks).
        if (picked == bot)
        {
            float const in = bot->GetExactDist2d(boss);
            // Hold the tick there: let go, he started a 1.7 s Lightning Bolt as the cast ended and stood in the band
            // through 3-4 ticks with K6 (fos_k6 realm2, realm3).
            if (in <= 4.0f)
                return true;
            float const a = boss->GetAngle(bot);
            float const wx = boss->GetPositionX() + 3.0f * std::cos(a);
            float const wy = boss->GetPositionY() + 3.0f * std::sin(a);
            return MoveTo(bot->GetMapId(), wx, wy, boss->GetPositionZ(), false, false, false, true,
                          MovementPriority::MOVEMENT_FORCED);
        }

        float const facing = picked ? boss->GetAngle(picked) : boss->GetOrientation();

        // From in front, go round him at the same distance, 60 degrees a step: a straight line to a point beside or
        // behind him runs along the beam, and the picked player, 15-24 yd out at the beam's start, walked it in to
        // 6 yd and died in 4 of 5 sweeps (2026-12-13 fos_stack).
        float const rel = Position::NormalizeOrientation(boss->GetAngle(bot) - facing);
        float const side = rel > M_PI ? rel - 2 * M_PI : rel;
        bool const inFront = std::fabs(side) < M_PI / 2;

        // The beam is a band, not a thin cone: spell_custom_attr gives 68873/70324 SPELL_ATTR0_CU_CONE_LINE, so the
        // core hits everyone in his front half whose distance from the beam's line is under his object size plus
        // theirs (Position::HasInLine): about 7.9 yd each side. The picked player 23 yd out was hit at 3, 8 and 15
        // degrees off the line and died (2026-12-13 fos_beam realm7). Inside the band, leave it the short way:
        // straight out to the side, or back past his shoulder line.
        float const dist = bot->GetExactDist2d(boss);
        float const along = dist * std::cos(side);
        float const lateral = dist * std::sin(side);
        float const halfWidth = boss->GetObjectSize() + bot->GetObjectSize();
        // Which way the beam turns is a coin toss (spell_wailing_souls_periodic_aura::Load). The picked player starts
        // on its line, so any side he picks is a guess, and running the way it turns lets it follow him at his
        // distance times 6 degrees a second: 4-5 ticks and three deaths in fos_final b1, against 1-2 when he guessed
        // right. The first tick turns it 3 degrees before it hits, so wait for that and run the other way (the side
        // he is then on); he cannot leave the band before the first tick anyway.
        // Only worth it when the way out is to the side (see below); backwards works whichever way it turns.
        bool const onLine = inFront && !casting && std::fabs(side) < 1.5f * M_PI / 180.0f;

        if (inFront && std::fabs(lateral) < halfWidth + 0.5f)
        {
            // 3 yd past the edge: the band turns after whoever it is turning towards, at his distance times 6
            // degrees a second, and a healer 1.5 yd past it kept the edge on him for 6 ticks (fos_k3 realm3).
            float const sideStep = halfWidth + 3.0f - std::fabs(lateral);
            float const backStep = along + 2.0f;
            float const newAlong = sideStep < backStep ? along : -2.0f;
            float const newLateral = sideStep < backStep ? std::copysign(halfWidth + 3.0f, lateral) : lateral;
            // Wells do not count here: a well ticks 3k a second, the band 6-8k every half second, and a well beside
            // him shut both the walk in and the way back: the picked player stood 11 yd out and took 5-7 ticks
            // (fos_p3 b2 realm4, fos_k8 realm3 and realm4, all dead). The spot behind him below still avoids them.
            float const ex = boss->GetPositionX() + newAlong * std::cos(facing) - newLateral * std::sin(facing);
            float const ey = boss->GetPositionY() + newAlong * std::sin(facing) + newLateral * std::cos(facing);
            // Out to the side: wait for the first tick when still on the line, as above.
            if (newLateral != lateral && onLine)
                return true;
            if (bot->GetExactDist2d(ex, ey) > 1.0f)
            {
                // MoveTo does not stop a cast already running, and every tick in the band is 5-8k.
                if (bot->IsNonMeleeSpellCast(false))
                    bot->InterruptNonMeleeSpells(false);
                return MoveTo(bot->GetMapId(), ex, ey, boss->GetPositionZ(), false, false, false, true,
                              MovementPriority::MOVEMENT_FORCED);
            }
        }
        float radius = inFront ? std::max(bot->GetExactDist2d(boss), 7.0f) : 6.0f;
        float const behind0 = inFront
            ? Position::NormalizeOrientation(facing + side + std::copysign(M_PI / 3, side))
            : Position::NormalizeOrientation(facing + M_PI);
        float behind = behind0;
        // Behind him, but not in a well: 30 and 60 degrees either way, then 5 yd further out.
        for (float r : {radius, radius + 5.0f})
        {
            bool found = false;
            for (float turn : {0.0f, 0.524f, -0.524f, 1.047f, -1.047f})
            {
                float const a = Position::NormalizeOrientation(behind0 + turn);
                if (!InWellOfSouls(bot, boss->GetPositionX() + r * std::cos(a), boss->GetPositionY() + r * std::sin(a)))
                {
                    behind = a;
                    radius = r;
                    found = true;
                    break;
                }
            }
            if (found)
                break;
        }
        float const x = boss->GetPositionX() + radius * std::cos(behind);
        float const y = boss->GetPositionY() + radius * std::sin(behind);
        // FORCED: at COMBAT, MoveTo refused each new point until the last move's time ran out, while a cast had
        // already stopped that move; three players stood still in the sweep (2026-12-13 fos_wail realm7).
        // Not clear yet just behind his shoulder line either: the bot does not think during a cast, and the beam turns 6
        // degrees a second. 5 degrees clear, a shaman began a 1.7 s Lightning Bolt and took three ticks and died
        // (hsync1214 realm4).
        bool const nearFront = !casting && std::fabs(side) < M_PI / 2 + SWEEP_CAST_MARGIN;
        bool moved = false;
        if (bot->GetExactDist2d(x, y) > 2.5f || (nearFront && !inFront))
        {
            // In front, a cast already running holds the bot where the band reaches it (fos_k7 realm8: 4 s, 3 ticks).
            if (inFront && !casting && bot->IsNonMeleeSpellCast(false))
                bot->InterruptNonMeleeSpells(false);
            moved = MoveTo(bot->GetMapId(), x, y, boss->GetPositionZ(), false, false, false, true,
                           MovementPriority::MOVEMENT_FORCED);
        }
        // In his front half while the beam sweeps, keep the tick even when MoveTo refused the new point (the last
        // move is still running): a cast-time spell in that tick stops the bot where the band reaches it.
        if (moved || nearFront)
            return true;
    }

    if (InWellOfSouls(bot, bot->GetPositionX(), bot->GetPositionY()))
    {
        std::list<Creature*> wells;
        bot->GetCreatureListWithEntryInGrid(wells, NPC_WELL_OF_SOULS, 15.0f);
        Creature* well = nullptr;
        for (Creature* w : wells)
            if (w->IsAlive() && (!well || bot->GetExactDist2d(w) < bot->GetExactDist2d(well)))
                well = w;
        if (well)
        {
            float const out = 4.0f + bot->GetObjectSize() + 2.0f;
            float const away = well->GetAngle(bot);
            for (float turn : {0.0f, 0.785f, -0.785f, 1.571f, -1.571f, 2.356f, -2.356f, 3.142f})
            {
                float const x = well->GetPositionX() + out * std::cos(away + turn);
                float const y = well->GetPositionY() + out * std::sin(away + turn);
                if (InWellOfSouls(bot, x, y) || !bot->IsWithinLOS(x, y, bot->GetPositionZ()))
                    continue;
                return MoveTo(bot->GetMapId(), x, y, bot->GetPositionZ(), false, false, false, true,
                              MovementPriority::MOVEMENT_FORCED);
            }
        }
    }

    Aura* aura = botAI->GetAura("mirrored soul", boss);
    bool hasAura = aura;

    if (!PlayerbotAI::IsTank(bot) && !PlayerbotAI::IsHeal(bot) && hasAura)
    {
        // Mirrored Soul stops the damage, not the interrupts: they deal none, and in the 8 s link he casts Phantom
        // Blast about every 2.5 s - 20 of the 27 blasts that landed in the 2026-12 regressions came in these windows,
        // with kick and Wind Shear ready, because this action held every tick above the interrupt triggers.
        if (boss->FindCurrentSpellBySpellId(SPELL_PHANTOM_BLAST) || boss->FindCurrentSpellBySpellId(SPELL_PHANTOM_BLAST_H))
            for (char const* interrupt : { "kick", "wind shear", "counterspell", "pummel", "mind freeze" })
                if (botAI->CanCastSpell(interrupt, boss))
                    return botAI->CastSpell(interrupt, boss);

        // Calculate the opposite direction
        float angle = bot->GetAngle(boss);
        float newAngle = Position::NormalizeOrientation(angle + M_PI);  // Add 180 degrees (PI radians)

        // Set the bot's orientation to face away from DoS = no attacks
        bot->SetFacingTo(newAngle);
        return true;
    }

    return false;
}
