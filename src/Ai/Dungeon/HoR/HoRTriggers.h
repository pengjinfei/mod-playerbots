/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HORTRIGGERS_H
#define PLAYERBOTS_HORTRIGGERS_H

#include "Trigger.h"

class Player;

enum HoRWaveBosses
{
    NPC_FALRIC = 38112,
    NPC_MARWYN = 38113,
    NPC_WAVE_MAGE = 38172,      // Frostbolt on a random player in 40 yd
    NPC_WAVE_FOOTMAN = 38173,
    NPC_WAVE_PRIEST = 38175,
    NPC_WAVE_RIFLEMAN = 38176,  // Ice Shot on a random player in 40 yd
    NPC_WAVE_MERCENARY = 38177,
};

// Falric and Marwyn wait in the hall, immune to players, until their own wave (5th and 10th).
enum class HoRWaveBossState
{
    None,     // neither is around (Frostsworn General, the escape)
    Waiting,  // at least one is still waiting for his wave: the fight is spirits only
    Engaged,  // one of them is attackable and fighting
};

HoRWaveBossState GetHoRWaveBossState(Player* bot);

// Wave spirits engage the farthest player (SelectTargetMethod::MaxDistance) and chase in melee, so a spread group
// drags them, and the tank after them, across the hall; the centre plinth and Frostmourne altar then block the
// healer's sight. Players stack on the door side and let the waves come. 35 yd from the centre: inside the 40 yd
// restart check.
constexpr float HOR_WAVE_STACK_X = 5285.6f;
constexpr float HOR_WAVE_STACK_Y = 1980.8f;
constexpr float HOR_WAVE_STACK_LEAVE = 8.0f;  // back to the stack once this far out
constexpr float HOR_WAVE_STACK_RING = 3.0f;   // melee on a ring around the tank's spot
// Ranged and healers stand back in the door corridor, away from the centre: the spirits fight on the tank, and the
// ghostly priests' Circle of Destruction (72323) hits 10 yd around its target (2.8 members a cast when all stacked, hor
// h219), as do the frost traps and Flamestrikes dropped on the pile. Spots 5 yd apart, the healer in the middle.
constexpr float HOR_WAVE_CENTRE_X = 5309.5f;  // the spirits' circle (route "summoned" entry)
constexpr float HOR_WAVE_CENTRE_Y = 2006.5f;
constexpr float HOR_WAVE_RANGED_BACK = 12.0f;
constexpr float HOR_WAVE_RANGED_SPREAD = 5.0f;

// Where this bot stands during the waves.
void GetHoRWaveStackSpot(Player* bot, float& x, float& y);

class HoRWaveStackTrigger : public Trigger
{
public:
    HoRWaveStackTrigger(PlayerbotAI* ai) : Trigger(ai, "hor wave stack") {}

    bool IsActive() override;
};

// Lich King escape: the Lich King (36954, unkillable, heals back to 75%) walks after the leader, who runs from ice
// wall to ice wall while the walls' summons are killed. Remorseless Winter (69780) is up for the whole run.
enum HoREscapeIds
{
    NPC_ESCAPE_LICH_KING         = 36954,
    NPC_ESCAPE_LEADER_JAINA      = 36955,
    NPC_ESCAPE_LEADER_SYLVANAS   = 37554,
    NPC_RISEN_WITCH_DOCTOR       = 36941,
    NPC_LUMBERING_ABOMINATION    = 37069,
    NPC_RAGING_GHOUL             = 36940,
    SPELL_REMORSELESS_WINTER     = 69780,
    SPELL_WD_VOLLEY              = 70145,  // Shadow Bolt Volley, every 9 s per witch doctor
    SPELL_WD_VOLLEY_H            = 70184,
    HOR_BOSS_LICH_KING           = 2,      // DATA_LICH_KING, the escape's encounter
};

// Every 2 s the Lich King zaps (10k) anyone with (x - lkX) + (y - lkY) > 20: the run heads towards -x/-y.
constexpr float HOR_ESCAPE_ZAP_BEHIND = 20.0f;

struct HoREscape
{
    Creature* lichKing = nullptr;
    Creature* leader = nullptr;
};

// Both are set only while the escape runs (the Lich King's encounter is in progress).
HoREscape GetHoREscape(Player* bot);

// Keep up with the leader and stay clear of the Lich King's back: behind him, or a wall cleared and the leader gone
// on while the bot still stands at the last one.
class HoREscapeKeepUpTrigger : public Trigger
{
public:
    HoREscapeKeepUpTrigger(PlayerbotAI* ai) : Trigger(ai, "hor escape keep up") {}

    bool IsActive() override;
};

// Wall formation. Each wall's summons rise behind the group and each attacks the player nearest to it (JustSummoned:
// SelectNearestPlayer, 1000 threat), which on a ring around the leader was whoever stood furthest back: the priest,
// mage or rogue, the tank 3-10 yd further (hor j219). So while the leader stands at a wall the tank waits 12 yd back
// along her way, the others 2 yd back: out of the summons' first pick, and out of the abominations' 10 yd Vomit Spray
// cone and Cleave once the tank holds them. Spread across the passage; the healer in the middle. Kept while she runs
// too: the last wall's summons rise 1-5 s after she stops, and the group, trailing her by 22 yd (the keep-up's 15/25 yd
// leash), was still on its way in, between them and her (hor l219: first hit on the tank at 2 of 8 last walls).
constexpr float HOR_ESCAPE_TANK_BACK = 12.0f;
// Ahead of her (negative): 2 yd behind put them 10-12.8 yd from the tank's spot, inside the abominations' Cleave jump
// (10 yd off their victim, in their front half, which faces her): 18-25 back-row hits a batch (hor ad219, ad219b).
constexpr float HOR_ESCAPE_PARTY_BACK = -3.0f;
constexpr float HOR_ESCAPE_SPREAD = 4.0f;
constexpr float HOR_ESCAPE_SPOT_SLACK = 3.0f;  // before the summons engage
constexpr float HOR_ESCAPE_FIGHT_LEAVE = 8.0f; // ranged and healers while fighting

// False without a leader; x/y are this bot's spot behind her, clipped to what she can walk to.
bool GetHoREscapeSpot(Player* bot, Creature* leader, float& x, float& y, float& z);
// A wall summon in combat within 40 yd.
bool HoRWallSummonsEngaged(Player* bot);

// An abomination within 10 yd facing a melee non-tank it is not attacking: its Cleave and Vomit Spray hit its front
// half.
// At the escape's last walls they killed the rogue in 6 of 8 runs (hor s219b), 92% of the hits with him within 90 deg
// of its facing; "set behind" only watches the bot's own target, a ghoul or doctor beside it.
// Ranged and healers keep off its victim instead: Cleave (40505, melee, 2 targets) jumps to anyone within 10 yd of
// its victim in its front half (Spell::SearchChainTargets), however far from the abomination. The formation put them
// 10 yd from the tank: of the Cleave hits on them (hor t219-w219b), 96% in its front half, at 5-12 yd from its victim.
constexpr float HOR_CLEAVE_JUMP_CLEAR = 12.5f;  // 10 yd jump, plus their size and the 1 s samples
constexpr float HOR_CLEAVE_JUMP_STEP = 14.0f;   // where they step to, from its victim
Creature* GetHoRAbominationFacing(Player* bot);
// Where an abomination in combat within 40 yd stands and faces to swing at its victim: now, or once it has run there.
struct HoRCleave
{
    Creature* abomination;
    Unit* victim;
    Position stance;
};
// Those on somebody else than the bot.
std::vector<HoRCleave> GetHoRCleaves(Player* bot);
// Whether a point is where some abomination's Cleave would jump to (its victim within HOR_CLEAVE_JUMP_CLEAR, the
// point in its front half).
bool HoRInCleaveJump(std::vector<HoRCleave> const& cleaves, Position const& point);
// Escape: a melee non-tank stands in some abomination's front, or its target is an abomination it cannot reach yet.
// It then picks its own way to a back: judged by where the abominations stood, the rogue was sent to the back of one
// still running in, across its front, and could not turn round for 2 s (hor lpass66 realm 8).
bool HoRMeleeMustReposition(Player* bot, Unit* target, std::vector<HoRCleave> const& cleaves);
constexpr float HOR_FRONT_YARD_COST = 4.0f;      // a yard walked through a front, in yards of detour
constexpr float HOR_OTHER_BACK_COST = 5.0f;     // the back of an abomination that is not the bot's target
constexpr float HOR_OPEN_GROUND_COST = 10.0f;   // a safe spot at nobody's back
constexpr float HOR_FRONT_YARDS_MAX = 2.0f;     // from safe ground it goes round rather than through more than this
constexpr float HOR_THROUGH_HEALTH = 70.0f;     // a Cleave takes a fifth of the rogue, and up to three swing
constexpr float HOR_ROUND_RADIUS = 13.5f;       // the way round the victim, its 30 degree chords 13 yd off him
constexpr float HOR_REPOSITION_RANGE = 25.0f;   // from the bot
// The melee's leash to the leader in a wall fight. The tank's is 25, and a back is up to 9 yd beyond him: at 25 for
// both no back was allowed 8.5 s a run (65 runs), at 32 0.7 s.
constexpr float HOR_ESCAPE_MELEE_LEASH = 32.0f;

// Escape: the tank steps out from between his abominations, so that they all face one way and have their backs free.
// With them on both sides of him each one's back was in the other's front, and the rogue stood outside for up to 28 s
// (hor lpass67, wpass67: 8 s a run).
std::vector<Creature*> GetHoRAbominationsOn(Player* tank);
// The arc they take up as seen from a point.
float GetHoRArc(Position const& at, std::vector<Creature*> const& abominations);
constexpr float HOR_GATHER_ARC = 1.4f;         // two in contact leave no back free from here on
constexpr float HOR_GATHERED_ARC = 1.2f;       // the most to settle for
constexpr float HOR_GATHER_STEP = 8.0f;
constexpr float HOR_ESCAPE_LEASH = 25.0f;      // to the leader, but for the melee in a wall fight

// A ranged or healer meleed by a wave add walks to the tank so it follows into his reach (the user's call):
// in the waves a Phantom Footman stood on the mage 7 s while both taunts went elsewhere (hor aa219 realms 2, 6).
constexpr float HOR_TO_TANK_NEAR = 5.0f;   // already at the tank
constexpr float HOR_TO_TANK_SPOT = 2.5f;   // where they stand, on their side of him
Player* GetHoRMeleedRangedTank(Player* bot);

class HoRMeleedRangedTrigger : public Trigger
{
public:
    HoRMeleedRangedTrigger(PlayerbotAI* ai) : Trigger(ai, "hor meleed ranged") {}

    bool IsActive() override;
};

// The tank keeps the skull on the weakest caster no tank can hold, so damage dealers ("dps target" takes the skull)
// kill them first, as players do. Escape: Witch Doctors, whose Shadow Bolt Volley, Curse of Doom and Shadow Bolt were
// 2.1M of the 3.6M the adds dealt the group (hor aa219), a median 31 s alive (16 s marked). Waves: riflemen and Phantom
// Mages, whose Ice Shot and Frostbolt pick a random player: the largest damage on ranged in Marwyn's waves (hor
// ae219b).
Creature* GetHoRCasterToMark(Player* bot);

class HoRCasterUnmarkedTrigger : public Trigger
{
public:
    HoRCasterUnmarkedTrigger(PlayerbotAI* ai) : Trigger(ai, "hor caster unmarked") {}

    bool IsActive() override;
};

class HoRAbominationFrontTrigger : public Trigger
{
public:
    HoRAbominationFrontTrigger(PlayerbotAI* ai) : Trigger(ai, "hor abomination front") {}

    bool IsActive() override;
};

class HoRTankSurroundedTrigger : public Trigger
{
public:
    HoRTankSurroundedTrigger(PlayerbotAI* ai) : Trigger(ai, "hor tank surrounded") {}

    bool IsActive() override;
};

class HoREscapeFormationTrigger : public Trigger
{
public:
    HoREscapeFormationTrigger(PlayerbotAI* ai) : Trigger(ai, "hor escape formation") {}

    bool IsActive() override;
};

// A witch doctor within 30 yd casting Shadow Bolt Volley, the escape's largest source of group damage.
Creature* GetHoRVolleyCaster(Player* bot);

class HoRWitchDoctorVolleyTrigger : public Trigger
{
public:
    HoRWitchDoctorVolleyTrigger(PlayerbotAI* ai) : Trigger(ai, "hor witch doctor volley") {}

    bool IsActive() override { return GetHoRVolleyCaster(bot); }
};

// Heroism/Bloodlust once Falric or Marwyn engages. The generic boost trigger fires on "balance", which
// against a single 5-man boss never drops to its 50% threshold (Falric: 5x80 against 3x82), so on the
// boss itself it never casts.
class HoRWaveBossBoostTrigger : public Trigger
{
public:
    HoRWaveBossBoostTrigger(PlayerbotAI* ai) : Trigger(ai, "hor wave boss boost") {}

    bool IsActive() override;
};

#endif
