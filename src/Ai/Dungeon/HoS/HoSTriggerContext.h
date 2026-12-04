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
            creators["tribunal pickup protector"] = &WotlkDungeonHoSTriggerContext::tribunal_pickup_protector;
            creators["lightning ring"] = &WotlkDungeonHoSTriggerContext::lightning_ring;
            creators["tribunal los reacquire"] = &WotlkDungeonHoSTriggerContext::tribunal_los_reacquire;
            creators["tribunal searing gaze"] = &WotlkDungeonHoSTriggerContext::tribunal_searing_gaze;
            creators["tribunal ranged los regain"] = &WotlkDungeonHoSTriggerContext::tribunal_ranged_los_regain;
            creators["tribunal ranged idle probe"] = &WotlkDungeonHoSTriggerContext::tribunal_ranged_idle_probe;
            creators["tribunal healer reach tank"] = &WotlkDungeonHoSTriggerContext::tribunal_healer_reach_tank;
            creators["tribunal healer avoid smash"] = &WotlkDungeonHoSTriggerContext::tribunal_healer_avoid_smash;
        }
    private:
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
        static Trigger* lightning_ring(PlayerbotAI* botAI) { return new SjonnirLightningRingTrigger(botAI); }
        static Trigger* tribunal_los_reacquire(PlayerbotAI* botAI) { return new TribunalLosReacquireTrigger(botAI); }
        static Trigger* tribunal_searing_gaze(PlayerbotAI* botAI) { return new TribunalSearingGazeTrigger(botAI); }
        static Trigger* tribunal_ranged_los_regain(PlayerbotAI* botAI) { return new TribunalRangedLosRegainTrigger(botAI); }
        static Trigger* tribunal_ranged_idle_probe(PlayerbotAI* botAI) { return new TribunalRangedIdleProbeTrigger(botAI); }
        static Trigger* tribunal_healer_reach_tank(PlayerbotAI* botAI)
        {
            return new TribunalHealerReachTankTrigger(botAI);
        }
};

#endif
