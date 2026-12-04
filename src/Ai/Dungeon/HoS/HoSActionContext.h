/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HOSACTIONCONTEXT_H
#define PLAYERBOTS_HOSACTIONCONTEXT_H

#include "Action.h"
#include "HoSActions.h"
#include "NamedObjectContext.h"

class WotlkDungeonHoSActionContext : public NamedObjectContext<Action>
{
    public:
        WotlkDungeonHoSActionContext() {
            creators["flee"] = &WotlkDungeonHoSActionContext::healer_flee;
            creators["reach party member to heal"] = &WotlkDungeonHoSActionContext::healer_reach_to_heal;
            creators["shatter spread"] = &WotlkDungeonHoSActionContext::shatter_spread;
            creators["krystallus healer reach tank"] = &WotlkDungeonHoSActionContext::krystallus_healer_reach_tank;
            creators["avoid lightning ring"] = &WotlkDungeonHoSActionContext::avoid_lightning_ring;
            creators["tribunal los reacquire"] = &WotlkDungeonHoSActionContext::tribunal_los_reacquire;
            creators["tribunal ranged los regain"] = &WotlkDungeonHoSActionContext::tribunal_ranged_los_regain;
            creators["tribunal flee searing gaze"] = &WotlkDungeonHoSActionContext::tribunal_flee_searing_gaze;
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
        static Action* avoid_lightning_ring(PlayerbotAI* botAI) { return new AvoidLightningRingAction(botAI); }
        static Action* tribunal_los_reacquire(PlayerbotAI* botAI) { return new TribunalLosReacquireAction(botAI); }
        static Action* tribunal_ranged_los_regain(PlayerbotAI* botAI) { return new TribunalRangedLosRegainAction(botAI); }
        static Action* tribunal_flee_searing_gaze(PlayerbotAI* botAI) { return new TribunalFleeSearingGazeAction(botAI); }
};

#endif
