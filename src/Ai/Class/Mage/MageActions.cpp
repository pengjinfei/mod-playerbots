/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "MageActions.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "ServerFacade.h"
#include "SharedDefines.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "UseItemAction.h"
#include <cmath>

std::vector<NextAction> CastMoltenArmorAction::getAlternatives()
{
    if (!botAI->HasSpell("molten armor"))
        return NextAction::merge({ NextAction("mage armor") }, CastBuffSpellAction::getAlternatives());

    return CastBuffSpellAction::getAlternatives();
}

std::vector<NextAction> CastMageArmorAction::getAlternatives()
{
    if (!botAI->HasSpell("mage armor"))
        return NextAction::merge({ NextAction("ice armor") }, CastBuffSpellAction::getAlternatives());

    return CastBuffSpellAction::getAlternatives();
}

bool UseManaSapphireAction::isUseful()
{
    Player* bot = botAI->GetBot();
    return AI_VALUE2(bool, "combat", "self target") && bot->GetItemCount(33312, false) > 0;  // Mana Sapphire
}

bool UseManaEmeraldAction::isUseful()
{
    Player* bot = botAI->GetBot();
    return AI_VALUE2(bool, "combat", "self target") && bot->GetItemCount(22044, false) > 0;  // Mana Emerald
}

bool UseManaRubyAction::isUseful()
{
    Player* bot = botAI->GetBot();
    return AI_VALUE2(bool, "combat", "self target") && bot->GetItemCount(8008, false) > 0;  // Mana Ruby
}

bool UseManaCitrineAction::isUseful()
{
    Player* bot = botAI->GetBot();
    return AI_VALUE2(bool, "combat", "self target") && bot->GetItemCount(8007, false) > 0;  // Mana Citrine
}

bool UseManaJadeAction::isUseful()
{
    Player* bot = botAI->GetBot();
    return AI_VALUE2(bool, "combat", "self target") && bot->GetItemCount(5513, false) > 0;  // Mana Jade
}

bool UseManaAgateAction::isUseful()
{
    Player* bot = botAI->GetBot();
    return AI_VALUE2(bool, "combat", "self target") && bot->GetItemCount(5514, false) > 0;  // Mana Agate
}

bool CastFrostNovaAction::isUseful()
{
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target || !target->IsInWorld() || target->isFrozen() ||
        (target->ToCreature() &&
         target->ToCreature()->HasMechanicTemplateImmunity(1 << (MECHANIC_FREEZE - 1))))
    {
        return false;
    }

    return ServerFacade::instance().IsDistanceLessOrEqualThan(
        AI_VALUE2(float, "distance", GetTargetName()), 10.f);
}

bool CastConeOfColdAction::isUseful()
{
    bool facingTarget = AI_VALUE2(bool, "facing", "current target");
    bool targetClose = ServerFacade::instance().IsDistanceLessOrEqualThan(
        AI_VALUE2(float, "distance", GetTargetName()), 10.f);

    return facingTarget && targetClose;
}

bool CastDragonsBreathAction::isUseful()
{
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target)
        return false;

    bool facingTarget = AI_VALUE2(bool, "facing", "current target");
    bool targetClose = bot->IsWithinCombatRange(target, 10.0f);
    return facingTarget && targetClose;
}

bool CastBlastWaveAction::isUseful()
{
    if (!CastKnockbackSpellAction::isUseful())
        return false;

    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target)
        return false;

    bool targetClose = bot->IsWithinCombatRange(target, 10.0f);
    return targetClose;
}

Unit* CastFocusMagicOnPartyAction::GetTarget()
{
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;

    Unit* casterDps = nullptr;
    Unit* healer = nullptr;
    Unit* target = nullptr;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == bot || !member->IsAlive() || member->GetMap() != bot->GetMap() ||
            bot->GetDistance(member) > sPlayerbotAIConfig.SpellDistance || member->HasAura(54646))  // Focus Magic
        {
            continue;
        }

        if (member->getClass() == CLASS_MAGE)
            return member;

        if (!casterDps && PlayerbotAI::IsCaster(member) && PlayerbotAI::IsDps(member))
            casterDps = member;

        if (!healer && PlayerbotAI::IsHeal(member))
            healer = member;

        if (!target)
            target = member;
    }

    if (casterDps)
        return casterDps;

    if (healer)
        return healer;

    return target;
}

// Only away from what is hitting the mage. Its target close by on the tank is nothing to escape, and blinking away
// from it took the mage 17 yd from the group, where he sat to drink alone (Azjol-Nerub, an_slip2 realm 5).
bool CastBlinkBackAction::isUseful()
{
    Unit* target = AI_VALUE(Unit*, "current target");
    return target && target->GetVictim() == bot && CastSpellAction::isUseful();
}

// Whether the floor goes on under all of a Blink that way, up to the first wall. The core lands it on the ground below
// whatever edge it crosses: twice the mage left Urom's platform for the bottom of the Oculus, 411 yd down, and the run
// stalled there.
bool CastBlinkBackAction::HasFloor(float angle)
{
    SpellInfo const* blink = sSpellMgr->GetSpellInfo(AI_VALUE2(uint32, "spell id", spell));
    if (!blink)
        return false;

    float const distance = blink->Effects[EFFECT_0].CalcRadius(bot);  // 25 yd with the glyph
    constexpr float STEP = 2.0f;
    constexpr float MAX_DROP = 3.0f;  // steeper than any stair or ramp
    float const eyes = bot->GetCollisionHeight();
    G3D::Vector3 at(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    for (float along = STEP; along <= distance; along += STEP)
    {
        G3D::Vector3 next(at.x + STEP * std::cos(angle), at.y + STEP * std::sin(angle), at.z);
        if (!bot->GetMap()->isInLineOfSight(at.x, at.y, at.z + eyes, next.x, next.y, next.z + eyes,
                                            bot->GetPhaseMask(), LINEOFSIGHT_ALL_CHECKS,
                                            VMAP::ModelIgnoreFlags::Nothing))
            return true;
        next.z = bot->GetMapHeight(next.x, next.y, next.z);
        if (at.z - next.z > MAX_DROP)
            return false;
        at = next;
    }
    return true;
}

// Towards the tank when it stands off, so what follows the mage comes to it; straight back from the target otherwise.
// Over an edge that way, to the side of it that has floor, and not at all without one.
bool CastBlinkBackAction::Execute(Event event)
{
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target)
        return false;

    float angle = bot->GetAngle(target) + float(M_PI);
    Unit* tank = AI_VALUE(Unit*, "main tank");
    if (tank && tank != bot && tank->IsAlive() && tank->GetMapId() == bot->GetMapId() && bot->GetDistance(tank) > 10.0f)
        angle = bot->GetAngle(tank);
    for (float const side : {0.0f, 0.25f, -0.25f, 0.5f, -0.5f})
    {
        float const way = Position::NormalizeOrientation(angle + side * float(M_PI));
        if (!HasFloor(way))
            continue;
        bot->SetOrientation(way);
        return CastSpellAction::Execute(event);
    }
    return false;
}
