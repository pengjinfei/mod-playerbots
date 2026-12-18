/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "AKStrategy.h"
#include "AKMultipliers.h"

void WotlkDungeonOKStrategy::InitTriggers(std::vector<TriggerNode*>& triggers)
{
    // The shared trash crowd-control chain first, as the other dungeon strategies do: assign kill/cc icons, cast the
    // cc out of combat, and hold the AoE while any of it stands. Without this the full-run leader pulls whole packs.
    TrashCcPullStrategy::InitTriggers(triggers);

    // Elder Nadox
    triggers.push_back(new TriggerNode("nadox guardian",
        { NextAction("attack nadox guardian", ACTION_RAID + 5) }));

    // Prince Taldaram
    // Flame spheres spawn on him and move out 25 yd in three directions; on heroic three of them killed four of five
    // standing in them (runs 1970/1971). Step out of their way, before anything else: at ACTION_MOVE + 5, flee (too
    // close for spells) and reach-to-heal took the priest's moves tick by tick and held her in the burn (gd r2 realm4).
    triggers.push_back(new TriggerNode("taldaram flame sphere",
        { NextAction("avoid flame sphere", ACTION_EMERGENCY + 1) }));
    // His Embrace of the Vampyr breaks after enough damage: everyone back on him the moment he starts it.
    triggers.push_back(new TriggerNode("taldaram embrace",
        { NextAction("attack taldaram embracing", ACTION_RAID + 4) }));
    // As players do before an Eye dies next to them: Cloak, or Feint (half the area damage) while Cloak is cooling down.
    // The priest shields itself.
    triggers.push_back(new TriggerNode("eye of taldaram dying",
        { NextAction("cloak of shadows", ACTION_EMERGENCY + 2), NextAction("feint", ACTION_EMERGENCY + 1),
          NextAction("power word: shield", ACTION_EMERGENCY + 2) }));

    // Jedoga Shadowseeker
    triggers.push_back(new TriggerNode("jedoga volunteer",
        { NextAction("attack jedoga volunteer", ACTION_RAID + 5) }));
    // Her worshippers join the fight casting Fireball round the room: the casters first.
    triggers.push_back(new TriggerNode("jedoga worshipper",
        { NextAction("attack jedoga worshipper", ACTION_RAID + 3) }));

    // Shadow Crash and Cyclone Strike: out of where they land, before healing or attacking (as the flame spheres).
    triggers.push_back(new TriggerNode("ak area cast",
        { NextAction("ak dodge area cast", ACTION_EMERGENCY + 1) }));

    // Ahn'kahar Spell Flinger: its Shadow Blast, 10-15k on the tank, landed whenever the tank's Avenger's Shield
    // happened to come after the 6 s cast - 8 of 27 runs, the tank left at 1.7k-8.8k of 28.9k in six of them
    // (pack 245, heroic-unified 2026-12-16 and ak-run b18-b20). As players do: whoever can stops the cast.
    triggers.push_back(new TriggerNode("ak flinger blast",
        { NextAction("ak interrupt flinger blast", ACTION_RAID + 7) }));

    // Twilight hall: a Darkcaster left casting from its place - the tank backs out of its sight to the hold point.
    triggers.push_back(new TriggerNode("twilight darkcaster standoff",
        { NextAction("twilight back to hold", ACTION_MOVE + 6) }));

    // Herald Volazj
    // Trash mobs before him have a big telegraphed shadow crash spell,
    // this can be avoided and is intended to be dodged
    triggers.push_back(new TriggerNode("shadow crash",
        { NextAction("avoid shadow crash", ACTION_MOVE + 5) }));
    // Volazj is not implemented properly in AC, insanity phase does nothing.
}

void WotlkDungeonOKStrategy::InitMultipliers(std::vector<Multiplier*>& multipliers)
{
    multipliers.push_back(new ElderNadoxMultiplier(botAI));
    multipliers.push_back(new JedogaShadowseekerMultiplier(botAI));
    multipliers.push_back(new JedogaKneelingWorshippersMultiplier(botAI));
    multipliers.push_back(new TwilightLedgeMultiplier(botAI));
    multipliers.push_back(new ForgottenOneMultiplier(botAI));
    multipliers.push_back(new EyeCounterspellMultiplier(botAI));
}
