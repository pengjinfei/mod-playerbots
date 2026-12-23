/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HOSTRIGGERCONTEXT_H
#define PLAYERBOTS_HOSTRIGGERCONTEXT_H

#include "HoSTriggers.h"
#include "NamedObjectContext.h"

class WotlkDungeonHoSTriggerContext : public NamedObjectContext<Trigger>
{
public:
    WotlkDungeonHoSTriggerContext()
    {
        creators["ground slam"] = &WotlkDungeonHoSTriggerContext::ground_slam;
        creators["krystallus healer reach tank"] = &WotlkDungeonHoSTriggerContext::krystallus_healer_reach_tank;
        creators["krystallus reach healer"] = &WotlkDungeonHoSTriggerContext::krystallus_reach_healer;
        creators["maiden self heal"] = &WotlkDungeonHoSTriggerContext::maiden_self_heal;
        creators["maiden melee in storm"] = &WotlkDungeonHoSTriggerContext::maiden_melee_in_storm;
        creators["maiden tank shock"] = &WotlkDungeonHoSTriggerContext::maiden_tank_shock;
        creators["theurgist cone"] = &WotlkDungeonHoSTriggerContext::theurgist_cone;
        creators["tribunal interrupt stormcaller"] = &WotlkDungeonHoSTriggerContext::tribunal_interrupt_stormcaller;
        creators["construct short circuit"] = &WotlkDungeonHoSTriggerContext::construct_short_circuit;
        creators["sjonnir lightning shield"] = &WotlkDungeonHoSTriggerContext::sjonnir_lightning_shield;
        creators["tribunal switch to protector"] = &WotlkDungeonHoSTriggerContext::tribunal_switch_to_protector;
        creators["tribunal pickup protector"] = &WotlkDungeonHoSTriggerContext::tribunal_pickup_protector;
        creators["lightning ring"] = &WotlkDungeonHoSTriggerContext::lightning_ring;
        creators["tribunal los reacquire"] = &WotlkDungeonHoSTriggerContext::tribunal_los_reacquire;
        creators["tribunal searing gaze"] = &WotlkDungeonHoSTriggerContext::tribunal_searing_gaze;
        creators["tribunal loose wave channel"] = &WotlkDungeonHoSTriggerContext::tribunal_loose_wave_channel;
        creators["tribunal melee front"] = &WotlkDungeonHoSTriggerContext::tribunal_melee_front;
        creators["tribunal dark matter"] = &WotlkDungeonHoSTriggerContext::tribunal_dark_matter;
        creators["tribunal tank anchor"] = &WotlkDungeonHoSTriggerContext::tribunal_tank_anchor;
        creators["tribunal ranged anchor"] = &WotlkDungeonHoSTriggerContext::tribunal_ranged_anchor;
        creators["tribunal ranged cleave"] = &WotlkDungeonHoSTriggerContext::tribunal_ranged_cleave;
        creators["tribunal ranged los regain"] = &WotlkDungeonHoSTriggerContext::tribunal_ranged_los_regain;
        creators["tribunal ranged idle probe"] = &WotlkDungeonHoSTriggerContext::tribunal_ranged_idle_probe;
        creators["tribunal healer reach tank"] = &WotlkDungeonHoSTriggerContext::tribunal_healer_reach_tank;
        creators["tribunal healer avoid smash"] = &WotlkDungeonHoSTriggerContext::tribunal_healer_avoid_smash;
    }
private:
    static Trigger* tribunal_switch_to_protector(PlayerbotAI* botAI)
    {
        return new TribunalSwitchToProtectorTrigger(botAI);
    }

    static Trigger* tribunal_pickup_protector(PlayerbotAI* botAI)
    {
        return new TribunalPickupProtectorTrigger(botAI);
    }

    static Trigger* tribunal_healer_avoid_smash(PlayerbotAI* botAI)
    {
        return new TribunalHealerAvoidSmashTrigger(botAI);
    }

    static Trigger* ground_slam(PlayerbotAI* botAI) { return new KrystallusGroundSlamTrigger(botAI); }
    static Trigger* krystallus_healer_reach_tank(PlayerbotAI* botAI)
    {
        return new KrystallusHealerReachTankTrigger(botAI);
    }
    static Trigger* krystallus_reach_healer(PlayerbotAI* botAI) { return new KrystallusReachHealerTrigger(botAI); }
    static Trigger* maiden_self_heal(PlayerbotAI* botAI) { return new MaidenSelfHealTrigger(botAI); }
    static Trigger* sjonnir_lightning_shield(PlayerbotAI* botAI) { return new SjonnirLightningShieldTrigger(botAI); }
    static Trigger* lightning_ring(PlayerbotAI* botAI) { return new SjonnirLightningRingTrigger(botAI); }
    static Trigger* tribunal_los_reacquire(PlayerbotAI* botAI) { return new TribunalLosReacquireTrigger(botAI); }
    static Trigger* tribunal_searing_gaze(PlayerbotAI* botAI) { return new TribunalSearingGazeTrigger(botAI); }
    static Trigger* tribunal_loose_wave_channel(PlayerbotAI* botAI)
    {
        return new TribunalLooseWaveChannelTrigger(botAI);
    }
    static Trigger* tribunal_melee_front(PlayerbotAI* botAI) { return new TribunalMeleeFrontTrigger(botAI); }
    static Trigger* maiden_melee_in_storm(PlayerbotAI* botAI) { return new MaidenMeleeInStormTrigger(botAI); }
    static Trigger* maiden_tank_shock(PlayerbotAI* botAI) { return new MaidenTankShockTrigger(botAI); }
    static Trigger* theurgist_cone(PlayerbotAI* botAI) { return new TheurgistConeTrigger(botAI); }
    static Trigger* construct_short_circuit(PlayerbotAI* botAI) { return new ConstructShortCircuitTrigger(botAI); }
    static Trigger* tribunal_interrupt_stormcaller(PlayerbotAI* botAI)
    {
        return new TribunalInterruptStormcallerTrigger(botAI);
    }
    static Trigger* tribunal_dark_matter(PlayerbotAI* botAI) { return new TribunalDarkMatterTrigger(botAI); }
    static Trigger* tribunal_tank_anchor(PlayerbotAI* botAI) { return new TribunalTankAnchorTrigger(botAI); }
    static Trigger* tribunal_ranged_anchor(PlayerbotAI* botAI) { return new TribunalRangedAnchorTrigger(botAI); }
    static Trigger* tribunal_ranged_cleave(PlayerbotAI* botAI) { return new TribunalRangedCleaveTrigger(botAI); }
    static Trigger* tribunal_ranged_los_regain(PlayerbotAI* botAI) { return new TribunalRangedLosRegainTrigger(botAI); }
    static Trigger* tribunal_ranged_idle_probe(PlayerbotAI* botAI) { return new TribunalRangedIdleProbeTrigger(botAI); }
    static Trigger* tribunal_healer_reach_tank(PlayerbotAI* botAI)
    {
        return new TribunalHealerReachTankTrigger(botAI);
    }
};

#endif
