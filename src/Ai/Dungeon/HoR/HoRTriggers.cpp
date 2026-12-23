/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "HoRTriggers.h"
#include "InstanceScript.h"
#include "ObjectAccessor.h"
#include "Playerbots.h"

HoRWaveBossState GetHoRWaveBossState(Player* bot)
{
    HoRWaveBossState state = HoRWaveBossState::None;
    for (uint32 entry : { NPC_FALRIC, NPC_MARWYN })
    {
        Creature* boss = bot->FindNearestCreature(entry, 150.0f);
        if (!boss || !boss->IsAlive())
            continue;
        if (!boss->IsImmuneToPC() && boss->IsInCombat())
            return HoRWaveBossState::Engaged;
        state = HoRWaveBossState::Waiting;
    }
    return state;
}

Creature* GetHoRVolleyCaster(Player* bot)
{
    std::list<Creature*> doctors;
    bot->GetCreatureListWithEntryInGrid(doctors, NPC_RISEN_WITCH_DOCTOR, 30.0f);
    Creature* best = nullptr;
    for (Creature* doctor : doctors)
    {
        Spell* spell = doctor->IsAlive() ? doctor->GetCurrentSpell(CURRENT_GENERIC_SPELL) : nullptr;
        if (!spell || (spell->m_spellInfo->Id != SPELL_WD_VOLLEY && spell->m_spellInfo->Id != SPELL_WD_VOLLEY_H))
            continue;
        if (!best || bot->GetExactDist2d(doctor) < bot->GetExactDist2d(best))
            best = doctor;
    }
    return best;
}

HoREscape GetHoREscape(Player* bot)
{
    HoREscape escape;
    // The run starts at the gossip, which sets the Lich King's encounter in progress. Not his being in combat: he
    // fights the leader through the confrontation before it, and keeping up with her as she walked to her escape post
    // pulled the group's leader off the route's wait at the trigger, so no one ever talked to her (hor e219: 7 of 8).
    InstanceScript* instance = bot->GetInstanceScript();
    if (!instance || instance->GetBossState(HOR_BOSS_LICH_KING) != IN_PROGRESS)
        return escape;
    // By the instance's guid, not a 200 yd search: he trails the run and at the last wall was 200-220 yd from bots
    // up front, so they lost the escape, formation and keep-up with it, and stood 40 yd short of the leader for up to
    // 35 s (hor r219 realm 3). The boss-state index is also his ObjectData slot (DATA_LICH_KING).
    Creature* lichKing = ObjectAccessor::GetCreature(*bot, instance->GetGuidData(HOR_BOSS_LICH_KING));
    if (!lichKing || !lichKing->IsAlive())
        return escape;

    Creature* leader = bot->FindNearestCreature(NPC_ESCAPE_LEADER_JAINA, 250.0f);
    if (!leader)
        leader = bot->FindNearestCreature(NPC_ESCAPE_LEADER_SYLVANAS, 250.0f);
    if (!leader || !leader->IsAlive())
        return escape;

    escape.lichKing = lichKing;
    escape.leader = leader;
    return escape;
}

bool GetHoREscapeSpot(Player* bot, Creature* leader, float& x, float& y, float& z)
{
    if (!leader)
        return false;

    // Back along her way: she faces on towards the next wall.
    float const back = Position::NormalizeOrientation(leader->GetOrientation() + float(M_PI));
    float const across = Position::NormalizeOrientation(back + float(M_PI) / 2.0f);
    float behind = HOR_ESCAPE_PARTY_BACK;
    float side = 0.0f;
    if (PlayerbotAI::IsTank(bot))
        behind = HOR_ESCAPE_TANK_BACK;
    else if (!PlayerbotAI::IsHeal(bot))
    {
        int rank = 0;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->GetSource();
                if (member == bot)
                    break;
                if (member && !PlayerbotAI::IsTank(member) && !PlayerbotAI::IsHeal(member))
                    ++rank;
            }
        side = float(rank / 2 + 1) * (rank % 2 ? -1.0f : 1.0f) * HOR_ESCAPE_SPREAD;
    }

    x = leader->GetPositionX() + behind * std::cos(back) + side * std::cos(across);
    y = leader->GetPositionY() + behind * std::sin(back) + side * std::sin(across);
    z = leader->GetPositionZ();
    // Clip to the passage: a spot inside its walls would be walked at forever.
    leader->GetMap()->CheckCollisionAndGetValidCoords(leader, leader->GetPositionX(), leader->GetPositionY(),
                                                      leader->GetPositionZ(), x, y, z);
    return true;
}

bool HoRWallSummonsEngaged(Player* bot)
{
    for (uint32 entry : { NPC_RISEN_WITCH_DOCTOR, NPC_LUMBERING_ABOMINATION, NPC_RAGING_GHOUL })
        if (Creature* add = bot->FindNearestCreature(entry, 40.0f, true))
            if (add->IsInCombat())
                return true;
    return false;
}

Creature* GetHoRAbominationFacing(Player* bot)
{
    if (PlayerbotAI::IsTank(bot))
        return nullptr;
    std::list<Creature*> abominations;
    // Its victim within HOR_CLEAVE_JUMP_CLEAR, and the victim within its melee reach. Melee used "within 10 yd of
    // the abomination" and ran 7-16 yd round one into the next one's front every second (hor z219 realm 1).
    bot->GetCreatureListWithEntryInGrid(abominations, NPC_LUMBERING_ABOMINATION, HOR_CLEAVE_JUMP_CLEAR + 10.0f);
    Creature* best = nullptr;
    float bestDist = 0.0f;
    for (Creature* abomination : abominations)
    {
        Unit* victim = abomination->GetVictim();
        if (!abomination->IsAlive() || !abomination->IsInCombat() || !victim || victim == bot ||
            !abomination->HasInArc(float(M_PI), bot))
            continue;
        float const dist = bot->GetExactDist2d(victim);
        if (dist > HOR_CLEAVE_JUMP_CLEAR)
            continue;
        if (!best || dist < bestDist)
        {
            best = abomination;
            bestDist = dist;
        }
    }
    return best;
}

std::vector<HoRCleave> GetHoRCleaves(Player* bot)
{
    std::vector<HoRCleave> cleaves;
    std::list<Creature*> abominations;
    bot->GetCreatureListWithEntryInGrid(abominations, NPC_LUMBERING_ABOMINATION, 40.0f);
    for (Creature* abomination : abominations)
    {
        Unit* victim = abomination->GetVictim();
        if (!abomination->IsAlive() || !abomination->IsInCombat() || !victim || victim == bot)
            continue;
        Position stance = abomination->GetPosition();
        if (!abomination->IsWithinMeleeRange(victim))
        {
            float const facing = abomination->GetAngle(victim);
            float const contact = abomination->GetCombatReach() + victim->GetCombatReach();
            stance.Relocate(victim->GetPositionX() - contact * std::cos(facing),
                            victim->GetPositionY() - contact * std::sin(facing), victim->GetPositionZ(), facing);
        }
        cleaves.push_back({ abomination, victim, stance });
    }
    return cleaves;
}

bool HoRInCleaveJump(std::vector<HoRCleave> const& cleaves, Position const& point)
{
    for (HoRCleave const& cleave : cleaves)
        if (point.GetExactDist2d(cleave.victim) < HOR_CLEAVE_JUMP_CLEAR &&
            cleave.stance.HasInArc(float(M_PI), &point))
            return true;
    return false;
}

bool HoRMeleeMustReposition(Player* bot, Unit* target, std::vector<HoRCleave> const& cleaves)
{
    if (HoRInCleaveJump(cleaves, *bot))
        return true;
    return target && !bot->IsWithinMeleeRange(target) &&
           std::any_of(cleaves.begin(), cleaves.end(),
                       [&](HoRCleave const& cleave) { return cleave.abomination == target; });
}

std::vector<Creature*> GetHoRAbominationsOn(Player* tank)
{
    std::list<Creature*> nearby;
    tank->GetCreatureListWithEntryInGrid(nearby, NPC_LUMBERING_ABOMINATION, 40.0f);
    std::vector<Creature*> abominations;
    for (Creature* abomination : nearby)
        if (abomination->IsAlive() && abomination->IsInCombat() && abomination->GetVictim() == tank)
            abominations.push_back(abomination);
    return abominations;
}

float GetHoRArc(Position const& at, std::vector<Creature*> const& abominations)
{
    std::vector<float> angles;
    for (Creature* abomination : abominations)
        angles.push_back(at.GetAngle(abomination));
    std::sort(angles.begin(), angles.end());
    // All round but for the widest gap between two neighbours.
    float gap = 0.0f;
    for (size_t i = 0; i < angles.size(); ++i)
        gap = std::max(gap, i ? angles[i] - angles[i - 1] : angles.front() + 2.0f * float(M_PI) - angles.back());
    return 2.0f * float(M_PI) - gap;
}

bool HoRTankSurroundedTrigger::IsActive()
{
    if (!PlayerbotAI::IsTank(bot) || !bot->IsInCombat() || !GetHoREscape(bot).leader)
        return false;
    std::vector<Creature*> standing = GetHoRAbominationsOn(bot);
    std::erase_if(standing, [&](Creature* abomination)
                  { return abomination->isMoving() || !abomination->IsWithinMeleeRange(bot); });
    return standing.size() > 1 && GetHoRArc(*bot, standing) > HOR_GATHER_ARC;
}

Player* GetHoRMeleedRangedTank(Player* bot)
{
    if ((!PlayerbotAI::IsRanged(bot) && !PlayerbotAI::IsHeal(bot)) || PlayerbotAI::IsTank(bot) || !bot->IsInCombat())
        return nullptr;
    // Waves only: in the escape the tank stands in abomination Cleave, and walking to him put them in it (ab219).
    if (GetHoRWaveBossState(bot) == HoRWaveBossState::None)
        return nullptr;

    bool meleed = false;
    for (Unit* attacker : bot->getAttackers())
        if (attacker->IsAlive() && attacker->GetVictim() == bot && attacker->IsWithinMeleeRange(bot))
        {
            meleed = true;
            break;
        }
    if (!meleed)
        return nullptr;

    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (member && member != bot && member->IsAlive() && PlayerbotAI::IsTank(member) &&
            member->IsInMap(bot) && bot->GetExactDist2d(member) > HOR_TO_TANK_NEAR &&
            bot->GetExactDist2d(member) < 40.0f)
            return member;
    }
    return nullptr;
}

bool HoRMeleedRangedTrigger::IsActive() { return GetHoRMeleedRangedTank(bot) != nullptr; }

Creature* GetHoRCasterToMark(Player* bot)
{
    if (!PlayerbotAI::IsTank(bot) || !bot->IsInCombat())
        return nullptr;
    std::vector<uint32> entries;
    if (GetHoREscape(bot).leader)
        entries = { NPC_RISEN_WITCH_DOCTOR };
    else if (GetHoRWaveBossState(bot) != HoRWaveBossState::None)
        entries = { NPC_WAVE_RIFLEMAN, NPC_WAVE_MAGE };
    else
        return nullptr;
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;
    // Keep the skull where it is while that caster lives: no switching between them.
    if (Creature* marked = ObjectAccessor::GetCreature(*bot, group->GetTargetIcon(7)))
        if (marked->IsAlive() && std::find(entries.begin(), entries.end(), marked->GetEntry()) != entries.end())
            return nullptr;

    Creature* best = nullptr;
    for (uint32 entry : entries)
    {
        std::list<Creature*> casters;
        bot->GetCreatureListWithEntryInGrid(casters, entry, 40.0f);
        for (Creature* caster : casters)
            // Wave spirits stand immune to players in the hall until their wave.
            if (caster->IsAlive() && caster->IsInCombat() && !caster->IsImmuneToPC() &&
                (!best || caster->GetHealthPct() < best->GetHealthPct()))
                best = caster;
    }
    return best;
}

bool HoRCasterUnmarkedTrigger::IsActive() { return GetHoRCasterToMark(bot) != nullptr; }

bool HoRAbominationFrontTrigger::IsActive()
{
    if (PlayerbotAI::IsTank(bot) || PlayerbotAI::IsRanged(bot) || PlayerbotAI::IsHeal(bot))
        return GetHoRAbominationFacing(bot) != nullptr;
    return bot->IsInCombat() && GetHoREscape(bot).leader &&
           HoRMeleeMustReposition(bot, AI_VALUE(Unit*, "current target"), GetHoRCleaves(bot));
}

bool HoREscapeFormationTrigger::IsActive()
{
    HoREscape const escape = GetHoREscape(bot);
    float x, y, z;
    if (!escape.leader || !GetHoREscapeSpot(bot, escape.leader, x, y, z))
        return false;

    float slack = HOR_ESCAPE_SPOT_SLACK;
    if (HoRWallSummonsEngaged(bot))
    {
        // Once they are here the tank and melee fight them; ranged and healers keep their distance.
        if (PlayerbotAI::IsTank(bot) || (!PlayerbotAI::IsRanged(bot) && !PlayerbotAI::IsHeal(bot)))
            return false;
        slack = HOR_ESCAPE_FIGHT_LEAVE;
    }
    return bot->GetExactDist2d(x, y) > slack;
}

bool HoREscapeKeepUpTrigger::IsActive()
{
    HoREscape const escape = GetHoREscape(bot);
    if (!escape.lichKing)
        return false;

    float const behind = (bot->GetPositionX() - escape.lichKing->GetPositionX()) +
                         (bot->GetPositionY() - escape.lichKing->GetPositionY());
    if (behind > HOR_ESCAPE_ZAP_BEHIND - 8.0f)
        return true;

    float const leaderDist = bot->GetExactDist2d(escape.leader);
    // Fight each wall's summons at the leader's wall, as players do: they follow whoever they fight. Meeting them on
    // the way left the group 40-135 yd behind her, split, and in the Lich King's Remorseless Winter (hor f219 realms
    // 1, 6).
    bool const melee = !PlayerbotAI::IsTank(bot) && !PlayerbotAI::IsRanged(bot) && !PlayerbotAI::IsHeal(bot);
    if (leaderDist > (melee && HoRWallSummonsEngaged(bot) ? HOR_ESCAPE_MELEE_LEASH : HOR_ESCAPE_LEASH))
        return true;

    // Summons of the current wall still up nearby: fight them here.
    for (uint32 entry : { NPC_RISEN_WITCH_DOCTOR, NPC_LUMBERING_ABOMINATION, NPC_RAGING_GHOUL })
        if (Creature* add = bot->FindNearestCreature(entry, 30.0f, true))
            if (add->IsInCombat())
                return false;

    return leaderDist > 15.0f;
}

bool HoRWaveStackTrigger::IsActive()
{
    if (!bot->IsInCombat() || !bot->IsAlive() || GetHoRWaveBossState(bot) == HoRWaveBossState::None)
        return false;
    float x, y;
    GetHoRWaveStackSpot(bot, x, y);
    return bot->GetExactDist2d(x, y) > HOR_WAVE_STACK_LEAVE;
}

void GetHoRWaveStackSpot(Player* bot, float& x, float& y)
{
    x = HOR_WAVE_STACK_X;
    y = HOR_WAVE_STACK_Y;
    if (PlayerbotAI::IsTank(bot))
        return;
    if (!PlayerbotAI::IsRanged(bot) && !PlayerbotAI::IsHeal(bot))
    {
        PlayerbotAI* botAI = GET_PLAYERBOT_AI(bot);
        float const angle = float(botAI ? botAI->GetGroupSlotIndex(bot) : 0) * 1.256637f;
        x += HOR_WAVE_STACK_RING * std::cos(angle);
        y += HOR_WAVE_STACK_RING * std::sin(angle);
        return;
    }

    // Away from the hall's centre, then across: the healer in the middle, other ranged alternating sides.
    float const dx = HOR_WAVE_STACK_X - HOR_WAVE_CENTRE_X, dy = HOR_WAVE_STACK_Y - HOR_WAVE_CENTRE_Y;
    float const len = std::sqrt(dx * dx + dy * dy);
    float const ux = dx / len, uy = dy / len;
    float side = 0.0f;
    if (!PlayerbotAI::IsHeal(bot))
    {
        int rank = 0;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->GetSource();
                if (member == bot)
                    break;
                if (member && !PlayerbotAI::IsTank(member) && !PlayerbotAI::IsHeal(member) &&
                    PlayerbotAI::IsRanged(member))
                    ++rank;
            }
        side = float(rank / 2 + 1) * (rank % 2 ? -1.0f : 1.0f);
    }
    x += ux * HOR_WAVE_RANGED_BACK - uy * side * HOR_WAVE_RANGED_SPREAD;
    y += uy * HOR_WAVE_RANGED_BACK + ux * side * HOR_WAVE_RANGED_SPREAD;
}

bool HoRWaveBossBoostTrigger::IsActive()
{
    if (bot->getClass() != CLASS_SHAMAN || !bot->IsInCombat())
        return false;
    if (bot->HasAura(57723) || bot->HasAura(57724))  // Exhaustion / Sated
        return false;
    return GetHoRWaveBossState(bot) == HoRWaveBossState::Engaged;
}
