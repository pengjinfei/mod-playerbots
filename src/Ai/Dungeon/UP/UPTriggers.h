/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_UPTRIGGERS_H
#define PLAYERBOTS_UPTRIGGERS_H

#include "DungeonStrategyUtils.h"
#include "Trigger.h"

enum UtgardePinnacleIDs
{
    // Skadi the Ruthless
    DATA_SKADI_THE_RUTHLESS         = 2, // instance data, utgarde_pinnacle.h
    SPELL_FREEZING_CLOUD_N          = 47579,
    SPELL_FREEZING_CLOUD_H          = 60020,
    // Grauf's breath pass: the periodic aura on him names the side. The left pass freezes the half with y >= -511,
    // the right pass the half with y <= -511 (spell_freezing_cloud_area_left/right).
    SPELL_FREEZING_CLOUD_BREATH_RIGHT = 47592,
    SPELL_FREEZING_CLOUD_BREATH_LEFT  = 47590,
    NPC_BREATH_TRIGGER              = 28351,
    // Without a target condition on 47574 (47594 has one; this fork adds it in core) the left pass also freezes the
    // gauntlet adds and the sparkles over dropped harpoons, which lie by the gauntlet hold (b17 realm 6: a mage drank
    // 4.3 yd from one).
    NPC_HARPOON_LOOT_SPARKLES       = 30684,
    NPC_RITUAL_CHANNELER            = 27281,
    SPELL_SHADOWS_IN_THE_DARK_DOT   = 59408,
    NPC_GRAUF                       = 26893,
    NPC_SKADI_THE_RUTHLESS          = 26693,
    NPC_YMIRJAR_WARRIOR             = 26690,
    NPC_YMIRJAR_WITCH_DOCTOR        = 26691,
    NPC_YMIRJAR_HARPOONER           = 26692,
    // Harpoon chain: a dead Ymirjar Harpooner leaves GO_HARPOON; using it gives ITEM_HARPOON, which opens a
    // Harpoon Launcher (lock 1777 needs the item). Three launches while Grauf hovers at the east end bring him down.
    GO_HARPOON                      = 192539,
    ITEM_HARPOON                    = 37372,
    GO_HARPOON_LAUNCHER_1           = 192175,
    GO_HARPOON_LAUNCHER_2           = 192176,
    GO_HARPOON_LAUNCHER_3           = 192177,
    SPELL_SKADI_WHIRLWIND_N         = 50228,
    SPELL_SKADI_WHIRLWIND_H         = 59322,

    // Bloodthirsty Tundra Wolf
    SPELL_WOLF_FIXATE               = 49026,

    // Ymirjar Berserker: Terrify (49106), a 4 s fear in a cone, 10-15 s into the fight and every 20-23 s
    NPC_YMIRJAR_BERSERKER           = 26696,

    // King Ymiron
    SPELL_BANE_N                    = 48294,
    SPELL_BANE_H                    = 59301,
};

#define SPELL_FREEZING_CLOUD        DUNGEON_MODE(bot, SPELL_FREEZING_CLOUD_N, SPELL_FREEZING_CLOUD_H)
#define SPELL_SKADI_WHIRLWIND       DUNGEON_MODE(bot, SPELL_SKADI_WHIRLWIND_N, SPELL_SKADI_WHIRLWIND_H)
#define SPELL_BANE                  DUNGEON_MODE(bot, SPELL_BANE_N, SPELL_BANE_H)

// Every creature near the bot carrying Freezing Cloud: the breath triggers, and on a core without the 47574 condition
// also gauntlet adds and harpoon sparkles.
constexpr float SKADI_CLOUD_SEARCH_RANGE = 20.0f;
std::vector<Unit*> SkadiFreezingClouds(Player* bot, float range);

class SkadiFreezingCloudTrigger : public Trigger
{
public:
    SkadiFreezingCloudTrigger(PlayerbotAI* botAI) : Trigger(botAI, "skadi freezing cloud") {}
    bool IsActive() override;
};

constexpr float SKADI_BREATH_SPLIT_Y = -511.0f;
// 0 = no breath, otherwise the y to stand on (the other half of the corridor, a few yards past the split).
float SkadiBreathSafeY(Player* bot);

class SkadiBreathSideTrigger : public Trigger
{
public:
    SkadiBreathSideTrigger(PlayerbotAI* ai) : Trigger(ai, "skadi breath side") {}
    bool IsActive() override;
};

class SkadiWhirlwindTrigger : public Trigger
{
public:
    SkadiWhirlwindTrigger(PlayerbotAI* botAI) : Trigger(botAI, "skadi whirlwind") {}
    bool IsActive() override;
};

// Grauf's hover point at the east end of the gauntlet, inside all three launchers' 60 yd cone.
const Position GRAUF_HOVER_POSITION = Position(521.9f, -545.3f, 117.4f);

// The launchers stand where the gauntlet adds spawn: a carrier who walks there ahead of the tank dies alone
// (12-11 b1 8/8 runs, b2 5/8, 40-86 yd from the tank). It stays with the group until the tank is near its launcher.
GameObject* SkadiNearestLauncher(Player* bot);
bool SkadiHarpoonReady(Player* bot);
bool SkadiCarrierWaitsForTank(Player* bot);

// Gauntlet: the first wave stands spread along the whole corridor and walking through it pulls several packs onto
// whoever is behind the tank (baseline run1401-1405: someone dies to 4-5 warriors at once ~10 s in). While nothing
// attacks the group, the tank pulls the nearest gauntlet add and the others follow its target.
Unit* SkadiNextGauntletAdd(Player* bot);

// Periodic adds walk the corridor in packs of 4-6. Pulled one at a time, the rest of a pack went for the healer or
// a damage dealer 15-18 yd away and killed it in 1.2 s, before any single taunt landed (12-11 b4 realm4, b6 realm7,
// b7 realm1; Consecration 0.1-4.7 s and Avenger's Shield 6 s after the pack engaged). The tank opens on a pack with
// Avenger's Shield and keeps Consecration down while two or more stand on it. (Blocking Divine Plea near
// adds was tried in b8 and drained the tank's mana: p10 0.54 -> 0.04.)
uint32 SkadiGauntletAddsNear(Unit* center, Player* bot, float range);

// Walking packs aggro the first player their 20 yd detection radius finds, not the nearest (SmartAI
// MoveInLineOfSight): b5-b8, 157 of 164 gauntlet engages on non-tanks had the victim within 20 yd, 101 with someone
// else closer; the two gauntlet deaths since b6 were packs meeting the group head-on at x 370-400. Stopping at 25 yd
// (b9) came too late to open a gap. Non-tanks stop once a pack not yet fighting is within 45 yd and the tank is nearer
// to it, so the tank walks on into it alone; never farther than 28 yd from the tank, to stay in heal range. Walking
// adds only: three standing at the launchers held the healer 45 yd short of the hold point until the leader gave the
// hold up and walked on, and Skadi reset (b10 realm 1).
bool SkadiHoldsBack(Player* bot, PlayerbotAI* botAI);

class SkadiHoldBackTrigger : public Trigger
{
public:
    SkadiHoldBackTrigger(PlayerbotAI* ai) : Trigger(ai, "skadi hold back") {}
    bool IsActive() override { return SkadiHoldsBack(bot, botAI); }
};

// Svala's ritual: the channelers stand at the altar, 15 yd below the room where she is fought. In heroic each hit on
// one puts Shadows in the Dark (59408, a 3 s shadow DoT) on the attacker. Whoever went down to them fought alone: the
// healer stayed upstairs 57-59 yd away, and the rogue died to the DoT in 5 of 104 runs (b1-b12). While a channeler
// lives the healer goes down the ramp to a spot 25-30 yd from the altar, where healers that went down stood.
constexpr float SVALA_HEAL_SPOT_X = 285.0f;
constexpr float SVALA_HEAL_SPOT_Y = -326.0f;
constexpr float SVALA_HEAL_SPOT_Z = 86.4f;

// The healer itself sacrificed is paralyzed at the altar and heals no one: with the healer down there the rogue still
// died at the channelers twice in b13 (realms 4, 6). Nobody hits a channeler without a healer able to act within
// 40 yd; in this core the sacrificed player takes no damage, so leaving them alone costs nothing.
// Every hit on a channeler adds a stack of Shadows in the Dark to the attacker (630 a stack every 3 s on heroic), and
// the stacks keep ticking for 21 s after the last hit, the channeler dead or not: a rogue reaches 16 stacks killing
// one alone (median of 53 rituals, 33 at most) and died at 32 (fix13). Nobody hits a channeler while carrying
// SVALA_SHADOWS_STACK_CAP stacks, counted over every channeler's aura; under the cap anyone helps on any channeler.
constexpr uint32 SVALA_SHADOWS_STACK_CAP = 10;
bool SvalaHealCover(Player* bot);
bool SvalaIsChanneler(Player* bot, Unit* unit);
bool SvalaChannelerBlocked(Player* bot);
Unit* SvalaChannelerAimedAt(Player* bot, PlayerbotAI* botAI);

class SvalaChannelerNoCoverTrigger : public Trigger
{
public:
    SvalaChannelerNoCoverTrigger(PlayerbotAI* ai) : Trigger(ai, "svala channeler no cover") {}
    bool IsActive() override
    {
        Unit* channeler = SvalaChannelerAimedAt(bot, botAI);
        return channeler && SvalaChannelerBlocked(bot);
    }
};

class SvalaRitualHealSpotTrigger : public Trigger
{
public:
    SvalaRitualHealSpotTrigger(PlayerbotAI* ai) : Trigger(ai, "svala ritual heal spot") {}
    bool IsActive() override;
};

class SkadiTankPackTrigger : public Trigger
{
public:
    SkadiTankPackTrigger(PlayerbotAI* ai) : Trigger(ai, "skadi tank pack") {}
    bool IsActive() override;
};

class SkadiTankPullNextTrigger : public Trigger
{
public:
    SkadiTankPullNextTrigger(PlayerbotAI* ai) : Trigger(ai, "skadi tank pull next") {}
    bool IsActive() override;
};

// Skadi off his drake and fighting: the tank is on him at once.
Unit* SkadiOnGround(Player* bot);

class SkadiLandedTrigger : public Trigger
{
public:
    SkadiLandedTrigger(PlayerbotAI* ai) : Trigger(ai, "skadi landed") {}
    bool IsActive() override;
};

class SkadiHarpoonPickupTrigger : public Trigger
{
public:
    SkadiHarpoonPickupTrigger(PlayerbotAI* ai) : Trigger(ai, "skadi harpoon pickup") {}
    bool IsActive() override;
};

class SkadiHarpoonLaunchTrigger : public Trigger
{
public:
    SkadiHarpoonLaunchTrigger(PlayerbotAI* ai) : Trigger(ai, "skadi harpoon launch") {}
    bool IsActive() override;
};

class YmironBaneTrigger : public Trigger
{
public:
    YmironBaneTrigger(PlayerbotAI* botAI) : Trigger(botAI, "ymiron bane") {}
    bool IsActive() override;
};

// Bane (59302) hits every enemy within 10 yd of Ymiron each time he is struck, and the DoTs already on him keep
// striking him through it (Living Bomb, Ignite, Consecration, Flame Shock, poisons, the wand: 12-11 b1-b5, 8 deaths
// in 40 runs, all but one melee). Everyone but the tank steps out of it while Bane is up.
Unit* YmironBaneUp(Player* bot);
constexpr float YMIRON_BANE_CLEAR = 11.0f;
// The boss a member steps away from right now and how far, or nullptr.
// Ymiron, by everyone but the tank while Bane is up - and by casters and the healer all fight: the reflect often
// lands in the instant Bane goes up, before anyone has stepped, and the tank brings him to where the party waited,
// so in 16 of 60 Banes a caster stood inside it when it began and took up to 22071 in the 5 s; the priest died with
// him walking past it to a spirit boat (heroic-unified-2026-12-16 fix9, p5 realm 7).
// Gortok Palehoof, by casters and the healer: Arcing Smash (48260) is a 10 yd cone at his victim, and he too is
// fought on the spot the party waited at, 8 hits on casters standing on the tank in 22 runs and a mage dead (q9
// realm 2). A creature's area spell reaches its radius from centre to centre (WorldObjectSpellAreaTargetCheck adds
// a reach only for a player's spell): with Gortok's 9 yd reach added the step went 22 yd out, off the platform and
// out of the healer's sight, and the shaman died there unhealed (q10 realm 7).
Unit* StepOutBoss(PlayerbotAI* botAI, Player* bot, float& clear);
constexpr float GORTOK_SMASH_RADIUS = 10.0f;

// A shaman with a Ymirjar Berserker among the group's attackers. Terrify landed on a member 191 times in 138 runs, 48
// of them running 15 yd or more, and no Tremor Totem was ever set: the tank, feared with five elites on it, ran into
// the next pack (heroic-unified-2026-12-16 q15 realm 8, 4 deaths). The totem's pulse every 3 s ends the fear early.
bool BerserkerFearNear(PlayerbotAI* botAI, Player* bot);

class BerserkerTremorTrigger : public Trigger
{
public:
    BerserkerTremorTrigger(PlayerbotAI* botAI) : Trigger(botAI, "ymirjar berserker tremor") {}
    bool IsActive() override;
};

// StepOutBoss() within its range: Ymiron's Bane, and Gortok's Arcing Smash for those who need not stand in it.
class YmironBaneStepOutTrigger : public Trigger
{
public:
    YmironBaneStepOutTrigger(PlayerbotAI* botAI) : Trigger(botAI, "ymiron bane step out") {}
    bool IsActive() override;
};

// A Bloodthirsty Tundra Wolf fixates on a random member 4-8 s into the fight and every 19-23 s (49026): the member
// taunts it for 10 s (49029, with 20% melee haste for the wolf) and no taunt takes it back - its immunity mask 1694
// is taunts only, so it can still be stunned. In 36 heroic runs 166 fixates fell on a non-tank: the priest and the
// mage dropped under 40% in 20 of their 86, the rogue and the shaman in 3 of 80, and both deaths were the priest,
// who has nobody to heal her. Cheapest first, one answer a fixate: the paladin stuns the wolf (never done in those
// 166), failing that Hand of Protection for the priest, failing that her own Pain Suppression.
Unit* FixatingWolf(Player* member);
Player* WolfFixatedCloth(Player* bot, Unit*& wolf);  // priest before mage

class WolfFixateTrigger : public Trigger
{
public:
    WolfFixateTrigger(PlayerbotAI* botAI) : Trigger(botAI, "wolf fixate") {}
    bool IsActive() override;
};

// The priest's own Pain Suppression, when the paladin has not answered: after the time it needs to, and not once a
// stun that did come has run out with 4 s of the fixate left.
constexpr int32 WOLF_FIXATE_UNANSWERED_MS = 1500;
constexpr int32 WOLF_FIXATE_ANSWER_WINDOW_MS = 4000;

class WolfFixateOnPriestTrigger : public Trigger
{
public:
    WolfFixateOnPriestTrigger(PlayerbotAI* botAI) : Trigger(botAI, "wolf fixate on priest") {}
    bool IsActive() override;
};

// The rogue's own answer: Evasion, used in 7 of 41 fixates while it fell under 60% in 28.
class WolfFixateOnRogueTrigger : public Trigger
{
public:
    WolfFixateOnRogueTrigger(PlayerbotAI* botAI) : Trigger(botAI, "wolf fixate on rogue") {}
    bool IsActive() override;
};

// Her heals are hers first while the wolf is on her: at 49% she cast on the tank and died to the next two bites.
constexpr float WOLF_FIXATE_SELF_HEAL_PCT = 70.0f;

class WolfFixateOnPriestHurtTrigger : public Trigger
{
public:
    WolfFixateOnPriestHurtTrigger(PlayerbotAI* botAI) : Trigger(botAI, "wolf fixate on priest hurt") {}
    bool IsActive() override;
};

#endif
