/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "GDTriggers.h"
#include "AiObjectContext.h"
#include "AttackersValue.h"
#include "Creature.h"
#include "EncounterHelpers.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"
#include <algorithm>
#include <list>
#include <tuple>
#include <vector>

using namespace EncounterHelpers;

namespace GundrakSladran
{

bool IsAdd(Unit* unit)
{
    if (!unit) { return false; }

    uint32 entry = unit->GetEntry();
    return entry == NPC_SLADRAN_VIPER || entry == NPC_SLADRAN_CONSTRICTOR;
}

// One damage dealer to each wrap, nearest pairs first, whoever is at one already keeping it. Given only to the dealer
// nearest of all, the tank's wrap stood untouched for ten seconds: the shaman was nearest to it and to the mage's, took
// the mage's, and the rogue 8 yd off was given neither (Slad'ran, hpass971 realm 8, wipe).
ObjectGuid CalculateAssignedSnakeWrap(PlayerbotAI* botAI)
{
    Player* bot = botAI->GetBot();
    Group* group = bot->GetGroup();
    if (!bot->IsAlive() || !bot->IsInCombat() || !PlayerbotAI::IsDps(bot) || bot->HasAura(SPELL_SNAKE_WRAP) || !group)
        return ObjectGuid::Empty;

    std::list<Creature*> wraps;
    bot->GetCreatureListWithEntryInGrid(wraps, NPC_SNAKE_WRAP, sPlayerbotAIConfig.SightDistance);
    // The wrapped player summons its wrap; one whose player got out otherwise (Hand of Protection) holds nobody.
    auto const empty = [](Creature* wrap)
    {
        Unit* const held = wrap->IsSummon() ? wrap->ToTempSummon()->GetSummonerUnit() : nullptr;
        return held && !held->HasAura(SPELL_SNAKE_WRAP);
    };
    wraps.remove_if([&](Creature* wrap)
                    { return !wrap->IsAlive() || empty(wrap) || !AttackersValue::IsPossibleTarget(wrap, bot); });
    if (wraps.empty())
        return ObjectGuid::Empty;

    // During Poison Nova melee are kept from the wraps (SladranMultiplier): leave them to the ranged on the rim.
    Unit* const boss = FindThreatTarget(bot, "slad'ran");
    bool const nova = boss && boss->FindCurrentSpellBySpellId(SPELL_POISON_NOVA);

    // Not at it already, distance, freer, wrap: the same order whichever bot works it out.
    std::vector<std::tuple<bool, float, ObjectGuid, ObjectGuid>> pairs;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || !member->IsAlive() || !member->IsInCombat() || !GET_PLAYERBOT_AI(member) ||
            member->GetMap() != bot->GetMap() || !PlayerbotAI::IsDps(member) || member->HasAura(SPELL_SNAKE_WRAP) ||
            (nova && !PlayerbotAI::IsRanged(member)))
            continue;
        for (Creature* wrap : wraps)
            if (member->IsWithinLOSInMap(wrap))
                pairs.emplace_back(member->GetTarget() != wrap->GetGUID(), member->GetExactDist2d(wrap),
                                   member->GetGUID(), wrap->GetGUID());
    }
    std::sort(pairs.begin(), pairs.end());

    GuidSet assigned;
    for (auto const& [idle, distance, freer, wrap] : pairs)
    {
        if (assigned.count(freer) || assigned.count(wrap))
            continue;
        if (freer == bot->GetGUID())
            return wrap;
        assigned.insert(freer);
        assigned.insert(wrap);
    }
    return ObjectGuid::Empty;
}

Unit* GetAssignedSnakeWrap(PlayerbotAI* botAI)
{
    ObjectGuid guid =
        botAI->GetAiObjectContext()->GetValue<ObjectGuid>("slad'ran snake wrap target")->Get();
    if (guid.IsEmpty()) { return nullptr; }

    Unit* snakeWrap = botAI->GetUnit(guid);
    if (!snakeWrap || !snakeWrap->IsAlive() || snakeWrap->GetEntry() != NPC_SNAKE_WRAP)
    {
        return nullptr;
    }

    return snakeWrap;
}

Player* GetStackTank(PlayerbotAI* botAI)
{
    Player* bot = botAI->GetBot();
    if (!bot->IsAlive() || PlayerbotAI::IsTank(bot))
    {
        return nullptr;
    }

    if (!FindThreatTarget(bot, "slad'ran"))
    {
        return nullptr;
    }

    if (GetAssignedSnakeWrap(botAI))
    {
        return nullptr;
    }

    Unit* currentTarget = botAI->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    if (currentTarget && currentTarget->IsAlive() && currentTarget->GetEntry() == NPC_SNAKE_WRAP)
    {
        return nullptr;
    }

    Player* tank = GetGroupMainTank(bot);
    if (!tank || tank == bot || tank->GetMap() != bot->GetMap())
    {
        return nullptr;
    }

    if (bot->GetExactDist2d(tank) <= STACK_LEASH_YD)
    {
        return nullptr;
    }

    return tank;
}

Unit* GetTankHoldTarget(PlayerbotAI* botAI)
{
    Player* bot = botAI->GetBot();
    if (!bot->IsAlive() || !PlayerbotAI::IsTank(bot))
    {
        return nullptr;
    }

    Unit* boss = FindThreatTarget(bot, "slad'ran");
    if (!boss || !boss->IsAlive())
    {
        return nullptr;
    }

    Unit* currentTarget = botAI->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
    if (currentTarget && currentTarget->IsAlive())
    {
        if (currentTarget == boss)
        {
            return nullptr;
        }

        if (IsAdd(currentTarget) && bot->GetExactDist2d(currentTarget) <= TANK_PICKUP_YD)
        {
            return nullptr;
        }
    }

    return boss;
}

}

bool SladranPoisonNovaTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "slad'ran");
    if (!boss) { return false; }

    return bool(boss->FindCurrentSpellBySpellId(SPELL_POISON_NOVA));
}

bool SladranSnakeWrapTrigger::IsActive()
{
    return GundrakSladran::GetAssignedSnakeWrap(botAI) != nullptr;
}

bool SladranStackOnTankTrigger::IsActive()
{
    return GundrakSladran::GetStackTank(botAI) != nullptr;
}

bool SladranTankHoldTrigger::IsActive()
{
    return GundrakSladran::GetTankHoldTarget(botAI) != nullptr;
}

bool SladranFocusBossTrigger::IsActive()
{
    if (!botAI->IsDps(bot)) { return false; }

    Unit* boss = FindThreatTarget(bot, "slad'ran");
    if (!boss || !boss->IsAlive()) { return false; }

    Unit* current = AI_VALUE(Unit*, "current target");
    if (current == boss) { return false; }

    // 正在打包裹就别打断——第二刀的 A/B 已经证明「半路丢下包裹」是净负面
    // （包裹被打死 3.9 → 0.8 只/场，场次时长 −19%，击杀 2/10 → 0/5）。
    if (current && current->GetEntry() == NPC_SNAKE_WRAP && current->IsAlive()) { return false; }

    return true;
}

bool GaldarahWhirlingSlashTrigger::IsActive()
{
    Unit* boss = FindThreatTarget(bot, "gal'darah");
    return boss && boss->HasAura(SPELL_WHIRLING_SLASH);
}

bool MoorabiLancerRetaliationTrigger::IsActive()
{
    if (bot->getClass() != CLASS_ROGUE)
        return false;

    Unit* target = bot->GetVictim();
    if (!target)
        target = AI_VALUE(Unit*, "current target");
    return target && target->GetEntry() == NPC_DRAKKARI_LANCER && target->HasAura(SPELL_LANCER_RETALIATION);
}
