/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HOSTRIGGERS_H
#define PLAYERBOTS_HOSTRIGGERS_H

#include <vector>

#include "DungeonStrategyUtils.h"
#include "G3D/Vector3.h"
#include "CleaveSpots.h"
#include "Trigger.h"

class Creature;
class Player;
class Unit;

enum HallsOfStoneIDs
{
    // Krystallus
    NPC_KRYSTALLUS = 27977,
    SPELL_GROUND_SLAM               = 50827,
    DEBUFF_GROUND_SLAM              = 50833,
    SPELL_KRYSTALLUS_SHATTER_N = 50810,
    SPELL_KRYSTALLUS_SHATTER_H = 61546,

    // Sjonnir The Ironshaper
    SPELL_LIGHTNING_RING_DAMAGE_N   = 50841,
    SPELL_LIGHTNING_RING_DAMAGE_H   = 59849,
    SPELL_LIGHTNING_SHIELD_N        = 50831,
    SPELL_LIGHTNING_SHIELD_H        = 59845,

    // Tribunal of Ages
    NPC_SEARING_GAZE_TRIGGER        = 28265,

    // Maiden of Grief
    NPC_MAIDEN_OF_GRIEF             = 27975,
    NPC_MAIDEN_OF_GRIEF_H           = 31384,
    SPELL_SHOCK_OF_SORROW_N         = 50760,
    SPELL_SHOCK_OF_SORROW_H         = 59726,
};

bool IsShatterPending(Player const* bot, Unit const* boss);
bool IsSjonnirCastingRing(Unit const* boss);

Unit* FindTribunalLosReacquireTarget(PlayerbotAI* botAI);
Unit* FindTribunalRangedLosRegainTarget(PlayerbotAI* botAI);

namespace HoSTribunal
{
constexpr uint32 NPC_CUSTODIAN = 27985;
constexpr float SMASH_EXPOSURE_DISTANCE = 12.0f;
constexpr float SMASH_CLEARANCE = 14.0f;
constexpr float LOCAL_SCAN_RANGE = 45.0f;

constexpr uint32 NPC_DARK_MATTER_TARGET = 28237;
constexpr uint32 SPELL_DARK_MATTER_VISUAL = 51000;  // on the orb from the moment it sets out for a player
constexpr float DARK_MATTER_DANGER = 12.0f;         // its explosions hit members up to 10.7 yd off (h2, h3)
constexpr float DARK_MATTER_CLEAR = 15.0f;
// The tank only steps out (its radius is 5 yd, Spell.dbc 59868) and stays where the waves come down: fleeing the
// full 15 yd it was 30 yd off when three protectors landed on the rogue, and the group wiped (h15 realm 5).
constexpr float DARK_MATTER_TANK_CLEAR = 9.0f;

// The room spot the route holds the group at between waves (summoned item 1665), 54 yd from where the protectors come
// down. In the fight the group drifted up to them: the tank spent 42% of Tribunal more than 35 yd off it (h5, h6),
// each wave then came down 17 yd from the fight, and a wave's first victim up there was hit for over 15k three times
// as often as one by the spot (21/125 waves against 10/180, h2-h6).
constexpr float ROOM_HOLD_X = 915.0f;
constexpr float ROOM_HOLD_Y = 355.0f;
constexpr float ROOM_HOLD_Z = 204.2f;
constexpr float WAVE_SPAWN_X = 943.1f;  // where the protectors' creature_engage rows start (h5-h8)
constexpr float WAVE_SPAWN_Y = 401.4f;
constexpr float TANK_LEASH = 20.0f;
// Warcraft Wiki "In the Room": "The tank stands close to the bottom of the stair. Other group members scatter in the
// room." The waves come down to the room at (925, 367) (median first point on the room's floor, h20-h22, n=818), 13 yd
// from the hold towards the protectors' spawn; the others 8 yd the other side of the hold, 21 yd off the tank and its
// Cleaves' 10 yd chain. Before, the tank spot was 6 yd out, the others 9.7-12.4 yd (p25) off the tank and 19-31% of the
// wave time within 11 yd of it (h21-h22).
constexpr float TANK_SPOT_ALONG = 13.0f;
constexpr float RANGED_SPOT_ALONG = -8.0f;
constexpr float TANK_SPOT_SLACK = 4.0f;
constexpr float RANGED_SPOT_LEASH = 10.0f;
// The bot's own spot: the stair's foot for the tank, a place behind the hold (4 yd apart by guid) for the others.
void TribunalSpot(Player* bot, float& x, float& y);
constexpr float MELEE_LEASH = 30.0f;  // the deaths up the stairs were at 32-44 yd
constexpr float RANGED_LEASH = 25.0f;  // with a 30 yd spell, the whole room is in reach from here

bool InTribunalFight(Player* bot);
// A stormcaller on the stairs the waves come down: 5 of 7 first deaths (h14-h18) were bots that went up after one and
// had the next wave land on them, the tank dragging its Cleaves over them when it came for it. They come down by
// themselves (h17 realm 4, h18 realm 5).
// But most stop at the stair's foot, 20-35 yd off the hold: 80% of their bolts on the others came from there (h30-h37)
// and four parked there bolted the shaman and the priest 38 yd off to death, untouched (h37 realm 3). The tank, whose
// spot is that foot, takes those; it leaves alone only the ones farther up (the deaths were at 32-44 yd).
bool StormcallerUpStairs(Unit const* target, float foot);
constexpr float STAIRS_FOOT = 20.0f;
constexpr float STAIRS_FOOT_TANK = 35.0f;
// Not at half health or less: it went there at 27%, 33 yd from the priest, and died with the waves on it (h38 realm 6).
float StairsFootForTank(PlayerbotAI* botAI);
// How far off the hold a damage dealer goes for a stormcaller. Most park at the stair's top, 34 yd off, out of a
// caster's reach from its spot (64 of the 71 s a run, 60 runs); a rogue stood 17 s 8 yd from one at 9% health while
// four of them bolted the tank to death (hos lpass70b realm 5). A caster stops at its spell's range, still in the
// room; a melee goes only with the tank beside the target.
float StairsFootForDps(PlayerbotAI* botAI, Unit const* target);
constexpr float STAIRS_FOOT_RANGED = 38.0f;
constexpr float RANGED_STEP_UP = 17.0f;  // off its spot, for that
constexpr float RANGED_REACHES = 36.0f;  // mage and shaman lost no damage up to here (60 runs)
// Protectors and custodians within `range` that are on the fight; `onOthers` keeps only those hitting someone else.
std::vector<Creature*> CleavingAdds(Player* bot, float range, bool onOthers);
// 10/12 yd (h17, h18) was tried: less on the mage and shaman, more on the priest and no fewer deaths; back at 8/10.
constexpr float CLEAVE_EXPOSURE = 8.0f;
constexpr float CLEAVE_CLEAR = 10.0f;
// A protector's Cleave chains to the units nearest its target, up to 10 yd from that target and in the protector's
// front half (core Spell::SearchChainTargets, melee class). Splashes off the tank landed p90 11.0 / p99 13.7 yd from
// it at 1 s sampling (h14-h20, n=402), not by the distance to the protector the rule measured before.
constexpr float CLEAVE_JUMP_EXPOSED = 11.0f;
constexpr float CLEAVE_JUMP_CLEAR = 13.0f;
// Whether (x, y) is where a Cleave of `add` (a protector) on its current victim can chain to; `jump` from the victim.
bool InCleaveChain(Creature const* add, float x, float y, float jump);
// The fight's protectors on somebody else than the bot; a custodian's Ground Smash is all round it. Eight in ten of the Cleaves on the rogue caught it
// on the move, half within a second of entering a front: it ran in with the wave, or across to its next target (n=191,
// hos rounds 62-69).
std::vector<Cleave> TribunalCleaves(Player* bot);
// Where Marnak's Dark Matter orb, once on its way, will explode (its flight's end); false before it sets out.
bool DarkMatterLanding(Player* bot, G3D::Vector3& landing);
bool IsHealerActive(PlayerbotAI* botAI);
bool IsSmashSource(Player const* bot, Creature const* source);
bool CalculateHealerSmashExposure(PlayerbotAI* botAI);
Unit* FindPickupProtectorTarget(PlayerbotAI* botAI);
}  // namespace HoSTribunal

class TribunalSwitchToProtectorTrigger : public Trigger
{
public:
    TribunalSwitchToProtectorTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal switch to protector") {}
    bool IsActive() override;
};

class TribunalPickupProtectorTrigger : public Trigger
{
public:
    TribunalPickupProtectorTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal pickup protector") {}
    bool IsActive() override;
};

class TribunalHealerAvoidSmashTrigger : public Trigger
{
public:
    TribunalHealerAvoidSmashTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal healer avoid smash") {}
    bool IsActive() override;
};

class KrystallusGroundSlamTrigger : public Trigger
{
public:
    KrystallusGroundSlamTrigger(PlayerbotAI* botAI) : Trigger(botAI, "krystallus ground slam") {}
    bool IsActive() override;
    std::vector<NextAction> getHandlers() override;
};

class KrystallusHealerReachTankTrigger : public Trigger
{
public:
    KrystallusHealerReachTankTrigger(PlayerbotAI* botAI) : Trigger(botAI, "krystallus healer reach tank") {}
    bool IsActive() override;
};

// A member left hurt out of the healer's reach: a mage knocked below the ledge stood 58 yd from the priest at 17% for
// 15 s until a Shatter finished it (hos-run-2026-12-14 h7 realm 6; h6 realm 7 the same).
class KrystallusReachHealerTrigger : public Trigger
{
public:
    KrystallusReachHealerTrigger(PlayerbotAI* botAI) : Trigger(botAI, "krystallus reach healer") {}
    bool IsActive() override;
};

// Maiden of Grief puts a Storm of Grief (9 yd) under her victim every 16-20 s. The tank steps out; she does not follow
// while casting her 4 s Shock of Sorrow, and a melee standing behind her stood in it. Its damage breaks the Shock's
// stun, and creatures pass over the stunned ones: the one awake is her only target. The rogue took 1509 ticks in 128
// runs (the three ranged ~330 together) and was the first awake in 42 of 135 Shocks; dead once (h25 realm 3).
namespace HoSMaiden
{
struct Storm
{
    float x, y, r;
    int32 left;  // ms
};
std::vector<Storm> Storms(Player* bot);
bool InStorm(std::vector<Storm> const& storms, float x, float y, float margin);
// A melee damage dealer (not the tank) on the Maiden: she, else null.
Unit* MeleeMaiden(PlayerbotAI* botAI, Player* bot);
// The nearest spot in melee reach of her outside every storm, on the bot's floor; false if there is none.
bool MeleeSpotOutOfStorm(Player* bot, Unit* maiden, std::vector<Storm> const& storms, float& x, float& y, float& z);
// Her Shock of Sorrow stuns everyone for 10 s and breaks on damage: whoever a Pillar of Woe freed first was the only one
// she could hit (lpass69b realm 1, shaman dead; 6 of 54 shocks). Players' tanks stand in a storm as it lands and are
// free within a second. True for the tank from the moment it has to set off until the cast ends, (x, y) in the storm.
bool StormForShock(PlayerbotAI* botAI, Player* bot, float& x, float& y);
}  // namespace HoSMaiden

// Dark Rune Theurgists cast Forked Lightning (59152, ~7k heroic) at their victim every 9-12 s: 2 s cast, not
// interruptible (InterruptFlags 9), a 54 degree, 30 yd cone. The group stacked on the tank at the hold and each one hit
// up to four of them; 42-75 hits on non-tanks a batch (h22-h26), a mage dead to two (h26 realm 7).
// Dodged as players do: off its line while it is being cast, back after. Keeping out of the whole front for good found
// no spot in the entrance's corridors (285 of 338 tries, hpass64 realm 2) and left the rogue out, who took half the
// hits: 7.3 a run (29 runs), two at once took four of them to 15-20% in 3 runs.
namespace HoSTheurgist
{
constexpr uint32 NPC_DARK_RUNE_THEURGIST = 27963;
// Time left (ms) of the first Forked Lightning being cast at someone else over (x, y), margin added to its arc and
// reach; -1 if none.
int32 ConeCastLeft(Player* bot, float x, float y, float marginDeg, float marginYards);
// One is being cast at someone else, wherever.
bool Casting(Player* bot);
}  // namespace HoSTheurgist

class TheurgistConeTrigger : public Trigger
{
public:
    TheurgistConeTrigger(PlayerbotAI* ai) : Trigger(ai, "theurgist cone") {}
    bool IsActive() override;
};

// An Unrelenting Construct at 25% casts Short Circuit (61513 heroic: 3 s cast, ~8.8k in 10 yd, then dies). Two blew
// up within 0.3 s 8-9 yd from the shaman and killed it from 88% (h34 realm 7); 28-50 hits on non-tanks a batch.
namespace HoSConstruct
{
bool InShortCircuit(PlayerbotAI* botAI, float x, float y, float clear);
}

class ConstructShortCircuitTrigger : public Trigger
{
public:
    ConstructShortCircuitTrigger(PlayerbotAI* ai) : Trigger(ai, "construct short circuit") {}
    bool IsActive() override;
};

class MaidenTankShockTrigger : public Trigger
{
public:
    MaidenTankShockTrigger(PlayerbotAI* ai) : Trigger(ai, "maiden tank shock") {}
    bool IsActive() override;
};

class MaidenMeleeInStormTrigger : public Trigger
{
public:
    MaidenMeleeInStormTrigger(PlayerbotAI* ai) : Trigger(ai, "maiden melee in storm") {}
    bool IsActive() override;
};

class MaidenSelfHealTrigger : public Trigger
{
public:
    MaidenSelfHealTrigger(PlayerbotAI* botAI) : Trigger(botAI, "maiden self heal") {}
    bool IsActive() override;
};

// A melee damage dealer while Sjonnir's Lightning Shield is on him: every swing and poison proc is a 2.9-7.3k hit back.
bool SjonnirShieldedMelee(PlayerbotAI* botAI);

class SjonnirLightningShieldTrigger : public Trigger
{
public:
    SjonnirLightningShieldTrigger(PlayerbotAI* botAI) : Trigger(botAI, "sjonnir lightning shield") {}
    bool IsActive() override;
};

class SjonnirLightningRingTrigger : public Trigger
{
public:
    SjonnirLightningRingTrigger(PlayerbotAI* botAI) : Trigger(botAI, "sjonnir lightning ring") {}
    bool IsActive() override;
};

class TribunalLosReacquireTrigger : public Trigger
{
public:
    TribunalLosReacquireTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal los reacquire") {}
    bool IsActive() override;
};

// Telemetry only: never active. Once per second, logs a ranged DPS bot's target and
// LOS state so idle stretches can be split into "no target" vs "target not castable".
class TribunalRangedIdleProbeTrigger : public Trigger
{
public:
    TribunalRangedIdleProbeTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal ranged idle probe") {}
    bool IsActive() override;

private:
    uint32 lastLogMs = 0;
};

// Ranged DPS with an empty (LOS-filtered) attacker list while a Tribunal add hits the group
// out of its sight: move back toward the main tank to regain LOS.
class TribunalRangedLosRegainTrigger : public Trigger
{
public:
    TribunalRangedLosRegainTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal ranged los regain") {}
    bool IsActive() override;
};

class TribunalSearingGazeTrigger : public Trigger
{
public:
    TribunalSearingGazeTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal searing gaze") {}
    bool IsActive() override;
};

// A melee member in front of the Tribunal add it hits while that add hits someone else: three protectors cleave the
// tank together and whoever stands beside him in front of them takes 22k at once.
namespace HoSTribunal
{
// A protector or custodian in the fight that the tank has hardly touched yet: no area damage until he has, as players
// wait for him. A Blizzard over a wave just landing turned two of three on the mage, who channelled on until they
// killed her, and the group wiped a minute later (hos hpass72 realm 2). It holds for some 3.5 s
// a wave, 44 s a fight, and before 1.46 of the 1.51 such turns a run (37 runs).
bool LooseWave(PlayerbotAI* botAI);
constexpr float LOOSE_THREAT = 2000.0f;
}

class TribunalLooseWaveChannelTrigger : public Trigger
{
public:
    TribunalLooseWaveChannelTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal loose wave channel") {}
    bool IsActive() override;
};

class TribunalMeleeFrontTrigger : public Trigger
{
public:
    TribunalMeleeFrontTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal melee front") {}
    bool IsActive() override;
};

// Stormcallers bolt whoever they hold, the priest from its heals: two of them cast ten Lightning Bolts at it in 20 s,
// none interrupted, and it died first in a wipe (h33 realm 5; also h29 realms 5/8, h32 realm 8). Players kick, shear
// and counterspell the casters on the healer.
namespace HoSTribunal
{
Unit* StormcallerToInterrupt(PlayerbotAI* botAI, Player* bot, std::string& spell);
}

class TribunalInterruptStormcallerTrigger : public Trigger
{
public:
    TribunalInterruptStormcallerTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal interrupt stormcaller") {}
    bool IsActive() override;
};

// Marnak's Dark Matter flies to where one member stood and explodes 3-4.5 s after it sets out: +100% damage taken
// for everyone near (heroic). The group stood together waiting for the waves and it hit 1-4 of them each time (55 hits
// in 15 runs); a shaman under it died to two Lightning Bolts, 16.5k (hos-run-2026-12-14 h3 realms 5, 7).
class TribunalDarkMatterTrigger : public Trigger
{
public:
    TribunalDarkMatterTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal dark matter") {}
    bool IsActive() override;
};

// The tank brings what it holds back to the room spot: a protector or golem on the tank follows it there.
class TribunalTankAnchorTrigger : public Trigger
{
public:
    TribunalTankAnchorTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal tank anchor") {}
    bool IsActive() override;
};

// Ranged and healer stay within reach of the room spot instead of walking up to the waves.
class TribunalRangedAnchorTrigger : public Trigger
{
public:
    TribunalRangedAnchorTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal ranged anchor") {}
    bool IsActive() override;
};

class TribunalRangedCleaveTrigger : public Trigger
{
public:
    TribunalRangedCleaveTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal ranged cleave") {}
    bool IsActive() override;
};

class TribunalHealerReachTankTrigger : public Trigger
{
public:
    TribunalHealerReachTankTrigger(PlayerbotAI* ai) : Trigger(ai, "tribunal healer reach tank", 1) {}
    bool IsActive() override;
};

#endif
