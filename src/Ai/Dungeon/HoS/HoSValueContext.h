/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#ifndef PLAYERBOTS_HOSVALUECONTEXT_H
#define PLAYERBOTS_HOSVALUECONTEXT_H

#include "HoSTriggers.h"
#include "NamedObjectContext.h"
#include "Value.h"

class TribunalHealerSmashExposureValue : public CalculatedValue<bool>
{
public:
    TribunalHealerSmashExposureValue(PlayerbotAI* botAI)
        : CalculatedValue<bool>(botAI, "tribunal healer smash exposure", 250)
    {
    }

protected:
    bool Calculate() override { return HoSTribunal::CalculateHealerSmashExposure(botAI); }
};

class WotlkDungeonHoSValueContext : public NamedObjectContext<UntypedValue>
{
public:
    WotlkDungeonHoSValueContext()
    {
        creators["tribunal healer smash exposure"] = &WotlkDungeonHoSValueContext::healer_smash_exposure;
    }

private:
    static UntypedValue* healer_smash_exposure(PlayerbotAI* botAI)
    {
        return new TribunalHealerSmashExposureValue(botAI);
    }
};

#endif
