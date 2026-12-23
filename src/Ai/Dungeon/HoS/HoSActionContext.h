/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HOSACTIONCONTEXT_H
#define PLAYERBOTS_HOSACTIONCONTEXT_H

#include "HoSActions.h"
#include "NamedObjectContext.h"

class WotlkDungeonHoSActionContext : public NamedObjectContext<Action>
{
public:
    WotlkDungeonHoSActionContext()
    {
        creators["flee"] = &WotlkDungeonHoSActionContext::healer_flee;
        creators["reach party member to heal"] = &WotlkDungeonHoSActionContext::healer_reach_to_heal;
        creators["shatter spread"] = &WotlkDungeonHoSActionContext::shatter_spread;
        creators["krystallus healer reach tank"] = &WotlkDungeonHoSActionContext::krystallus_healer_reach_tank;
        creators["krystallus reach healer"] = &WotlkDungeonHoSActionContext::krystallus_reach_healer;
        creators["stop for lightning shield"] = &WotlkDungeonHoSActionContext::stop_for_lightning_shield;
        creators["tribunal step out of cleave"] = &WotlkDungeonHoSActionContext::tribunal_step_out_of_cleave;
        creators["tribunal melee out of cleave"] = &WotlkDungeonHoSActionContext::tribunal_melee_out_of_cleave;
        creators["maiden melee out of storm"] = &WotlkDungeonHoSActionContext::maiden_melee_out_of_storm;
        creators["maiden tank into storm"] = &WotlkDungeonHoSActionContext::maiden_tank_into_storm;
        creators["theurgist cone step aside"] = &WotlkDungeonHoSActionContext::theurgist_cone_step_aside;
        creators["tribunal interrupt stormcaller"] = &WotlkDungeonHoSActionContext::tribunal_interrupt_stormcaller;
        creators["construct short circuit step"] = &WotlkDungeonHoSActionContext::construct_short_circuit_step;
        creators["avoid lightning ring"] = &WotlkDungeonHoSActionContext::avoid_lightning_ring;
        creators["tribunal los reacquire"] = &WotlkDungeonHoSActionContext::tribunal_los_reacquire;
        creators["tribunal ranged los regain"] = &WotlkDungeonHoSActionContext::tribunal_ranged_los_regain;
        creators["tribunal flee searing gaze"] = &WotlkDungeonHoSActionContext::tribunal_flee_searing_gaze;
        creators["tribunal flee dark matter"] = &WotlkDungeonHoSActionContext::tribunal_flee_dark_matter;
        creators["tribunal return to hold"] = &WotlkDungeonHoSActionContext::tribunal_return_to_hold;
        creators["tribunal pickup protector"] = &WotlkDungeonHoSActionContext::pickup_protector;
    }
private:
    static Action* pickup_protector(PlayerbotAI* botAI) { return new TribunalPickupProtectorAction(botAI); }

    static Action* healer_flee(PlayerbotAI* botAI) { return new TribunalHealerFleeAction(botAI); }
    static Action* healer_reach_to_heal(PlayerbotAI* botAI) { return new TribunalHealerReachToHealAction(botAI); }

    static Action* shatter_spread(PlayerbotAI* botAI) { return new ShatterSpreadAction(botAI); }
    static Action* krystallus_healer_reach_tank(PlayerbotAI* botAI)
    {
        return new KrystallusHealerReachTankAction(botAI);
    }
    static Action* krystallus_reach_healer(PlayerbotAI* botAI) { return new KrystallusReachHealerAction(botAI); }
    static Action* stop_for_lightning_shield(PlayerbotAI* botAI) { return new SjonnirStopAttackAction(botAI); }
    static Action* tribunal_step_out_of_cleave(PlayerbotAI* botAI)
    {
        return new TribunalStepOutOfCleaveAction(botAI);
    }
    static Action* maiden_melee_out_of_storm(PlayerbotAI* botAI) { return new MaidenMeleeOutOfStormAction(botAI); }
    static Action* maiden_tank_into_storm(PlayerbotAI* botAI) { return new MaidenTankIntoStormAction(botAI); }
    static Action* theurgist_cone_step_aside(PlayerbotAI* botAI) { return new TheurgistConeStepAsideAction(botAI); }
    static Action* construct_short_circuit_step(PlayerbotAI* botAI)
    {
        return new ConstructShortCircuitStepAction(botAI);
    }
    static Action* tribunal_interrupt_stormcaller(PlayerbotAI* botAI)
    {
        return new TribunalInterruptStormcallerAction(botAI);
    }
    static Action* tribunal_melee_out_of_cleave(PlayerbotAI* botAI)
    {
        return new TribunalMeleeOutOfCleaveAction(botAI);
    }
    static Action* avoid_lightning_ring(PlayerbotAI* botAI) { return new AvoidLightningRingAction(botAI); }
    static Action* tribunal_los_reacquire(PlayerbotAI* botAI) { return new TribunalLosReacquireAction(botAI); }
    static Action* tribunal_ranged_los_regain(PlayerbotAI* botAI) { return new TribunalRangedLosRegainAction(botAI); }
    static Action* tribunal_flee_searing_gaze(PlayerbotAI* botAI) { return new TribunalFleeSearingGazeAction(botAI); }
    static Action* tribunal_flee_dark_matter(PlayerbotAI* botAI) { return new TribunalFleeDarkMatterAction(botAI); }
    static Action* tribunal_return_to_hold(PlayerbotAI* botAI) { return new TribunalReturnToHoldAction(botAI); }
};

#endif
