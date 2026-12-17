/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "ChooseTargetActions.h"

#include "Battleground.h"
#include "ChooseRpgTargetAction.h"
#include "Event.h"
#include "LootObjectStack.h"
#include "Log.h"
#include "NewRpgStrategy.h"
#include "Playerbots.h"
#include "PossibleRpgTargetsValue.h"
#include "PvpTriggers.h"
#include "PvpValues.h"
#include "RtiTargetValue.h"
#include "ServerFacade.h"

bool AttackEnemyPlayerAction::isUseful()
{
    if (PlayerHasFlag::IsCapturingFlag(bot))
        return false;

    return !sPlayerbotAIConfig.IsPvpProhibited(bot->GetZoneId(), bot->GetAreaId());
}

bool AttackEnemyFlagCarrierAction::isUseful()
{
    Unit* target = context->GetValue<Unit*>("enemy flag carrier")->Get();
    Battleground* bg = bot->GetBattleground();
    if (bg && bg->GetBgTypeID(true) == BATTLEGROUND_WS)
    {
        if (botAI->GetState() == BOT_STATE_COMBAT && AI_VALUE(Unit*, "current target") == target)
            return false;
        // A queued action can outlive the trigger that selected the carrier.
        return CanRespondToWsgCarrier(botAI, target);
    }

    if (!target || !ServerFacade::instance().IsDistanceLessOrEqualThan(
                       ServerFacade::instance().GetDistance2d(bot, target), 100.0f))
        return false;

    return PlayerHasFlag::IsCapturingFlag(bot);
}

bool AggressiveTargetAction::isUseful()
{
    if (bot->IsInCombat())
        return false;

    return true;
}

bool DropTargetAction::isUseful()
{
    // Nothing to drop: useful only if we should also leave the combat engine, i.e. out of combat or in combat with no
    // reachable attacker (mirrors the engine-sync rule in PlayerbotAI::UpdateAIInternal, so the two never flap).
    if (context->GetValue<Unit*>("current target")->Get() != nullptr)
        return true;
    return !botAI->HasFight();
}

bool DropTargetAction::Execute(Event /*event*/)
{
    Unit* target = context->GetValue<Unit*>("current target")->Get();
    if (target && target->isDead())
    {
        ObjectGuid guid = target->GetGUID();
        if (guid)
            context->GetValue<LootObjectStack*>("available loot")->Get()->Add(guid);
    }

    // ObjectGuid pullTarget = context->GetValue<ObjectGuid>("pull target")->Get();
    // GuidVector possible = botAI->GetAiObjectContext()->GetValue<GuidVector>("possible targets no los")->Get();

    // if (pullTarget && find(possible.begin(), possible.end(), pullTarget) == possible.end())
    // {
    //     context->GetValue<ObjectGuid>("pull target")->Set(ObjectGuid::Empty);
    // }

    context->GetValue<Unit*>("current target")->Set(nullptr);

    bot->SetTarget(ObjectGuid::Empty);
    bot->SetSelection(ObjectGuid());
    // Dropping a target does not end the fight: stay in the combat engine while still in combat (the group is still
    // fighting), otherwise healers lose their heal strategies until something attacks again. PlayerbotAI::UpdateAIInternal
    // enforces the same invariant; this just avoids a one-tick flap.
    if (!botAI->HasFight())
        botAI->ChangeEngine(BOT_STATE_NON_COMBAT);
    if (bot->getClass() == CLASS_HUNTER) // Check for Hunter Class
    {
        Spell const* spell = bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL); // Get the current spell being cast by the bot
        if (spell && spell->m_spellInfo->Id == 75) //Check spell is not nullptr before accessing m_spellInfo
            bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL); // Interrupt Auto Shot
    }
    bot->AttackStop();

    // if (Pet* pet = bot->GetPet())
    // {
    //     if (CreatureAI* creatureAI = ((Creature*)pet)->AI())
    //     {
    //         pet->SetReactState(REACT_PASSIVE);
    //         pet->GetCharmInfo()->SetCommandState(COMMAND_FOLLOW);
    //         pet->GetCharmInfo()->SetIsCommandFollow(true);
    //         pet->AttackStop();
    //         pet->GetCharmInfo()->IsReturning();
    //         pet->GetMotionMaster()->MoveFollow(bot, PET_FOLLOW_DIST, pet->GetFollowAngle());
    //     }
    // }

    // 同一个 tick 里接管下一个目标。原来目标一死要连走四个 tick：
    // drop target(99) -> dps assist(50) -> reach melee(21) -> set facing(37)，实测每 tick 0.69 秒，
    // 一次换目标约 2.8 秒不出手；阿努巴拉克一场要死约 20 只小怪 = 约 56 秒空转。
    // 盗贼那边的表现是主输出技能 303 次推入只有 17% 轮得到，抢占者里
    // dps assist/reach melee/drop target 合计占 46%。真人是死一个立刻 tab 下一个，这里对齐这个反应。
    // 只在「还在战斗、且确实有敌人」时接管；脱战交接给非战斗引擎的分支保持不变。
    if (bot->IsInCombat() && !context->GetValue<GuidVector>("attackers")->Get().empty())
    {
        std::string const nextTargetValue = PlayerbotAI::IsTank(bot) ? "tank target" : "dps target";
        Unit* next = context->GetValue<Unit*>(nextTargetValue)->Get();
        // Not the one just dropped: selection and "invalid target" disagreeing on a unit made this the only action
        // of every tick (see InvalidTargetValue).
        if (next && next != target && next->IsInWorld() && next->IsAlive() && !bot->IsFriendlyTo(next))
            Attack(next);  // 失败（视线/距离等）就退回原来的流程，下一 tick 仍会走 dps assist
        else if (next && next == target)
            LOG_DEBUG("playerbots", "drop target bot={} kept off entry={} polymorphed={} fear={} los={}",
                      bot->GetName(), target->GetEntry(), target->IsPolymorphed(), target->HasFearAura(),
                      bot->IsWithinLOSInMap(target));
    }

    return true;
}

bool TargetRequesterAction::Execute(Event event)
{
    Player* requester = event.getOwner();

    if (!requester)
        return false;

    bot->SetSelection(requester->GetGUID());

    botAI->TellMasterNoFacing(
        PlayerbotTextMgr::instance().GetBotTextOrDefault(
            "target_requester_success",
            "Targeting %target",
            {{"%target", requester->GetName()}}));

    return true;
}

bool AttackAnythingAction::Execute(Event event)
{
    bool result = AttackAction::Execute(event);
    if (result)
    {
        if (Unit* grindTarget = GetTarget())
        {
            context->GetValue<ObjectGuid>("pull target")->Set(grindTarget->GetGUID());
            bot->GetMotionMaster()->Clear();
            // bot->StopMoving();
        }
    }

    return result;
}

bool AttackAnythingAction::isUseful()
{
    if (!bot || !botAI)  // Prevents invalid accesses
        return false;

    if (!botAI->AllowActivity(GRIND_ACTIVITY))  // Bot cannot be active
        return false;

    if (botAI->HasStrategy("stay", BOT_STATE_NON_COMBAT))
        return false;

    if (bot->IsInCombat())
        return false;

    Unit* target = GetTarget();
    if (!target || !target->IsInWorld())  // Checks if the target is valid and in the world
        return false;

    std::string const name = std::string(target->GetName());
    if (!name.empty() &&
        (name.find("Dummy") != std::string::npos ||
         name.find("Charge Target") != std::string::npos ||
         name.find("Melee Target") != std::string::npos ||
         name.find("Ranged Target") != std::string::npos))
    {
        return false;
    }

    return true;
}

bool AttackAnythingAction::isPossible() { return GetTarget() && AttackAction::isPossible(); }

bool DpsAssistAction::isUseful()
{
    if (PlayerHasFlag::IsCapturingFlag(bot))
        return false;

    return true;
}

bool TankAssistAction::Execute(Event event)
{
    Unit* target = GetTarget();
    bool const los = target && target->IsInWorld() && bot->IsWithinLOSInMap(target);
    bool const result = AttackAction::Execute(event);

    if (bot->GetMapId() == 599 && PlayerbotAI::IsTank(bot) && bot->IsInCombat())
    {
        LOG_DEBUG("playerbots", "tribunal-tank-assist-action bot={} target={} los={} result={}", bot->GetName(),
                  target ? target->GetEntry() : 0, los, result);
    }

    return result;
}

bool AttackRtiTargetAction::Execute(Event /*event*/)
{
    Unit* rtiTarget = AI_VALUE(Unit*, "rti target");

    // Fallback: if the "rti target" value did not resolve a valid unit yet,
    // try to resolve the raid icon directly from the group.
    if (!rtiTarget)
    {
        if (Group* group = bot->GetGroup())
        {
            std::string const rti = AI_VALUE(std::string, "rti");
            int32 const index = RtiTargetValue::GetRtiIndex(rti);
            if (index >= 0)
            {
                ObjectGuid const guid = group->GetTargetIcon(index);
                if (!guid.IsEmpty())
                    rtiTarget = botAI->GetUnit(guid);
            }
        }
    }

    if (rtiTarget && rtiTarget->IsInWorld() && rtiTarget->GetMapId() == bot->GetMapId())
    {
        botAI->GetAiObjectContext()->GetValue<GuidVector>("prioritized targets")->Set({rtiTarget->GetGUID()});
        bool result = Attack(botAI->GetUnit(rtiTarget->GetGUID()));
        if (result)
        {
            context->GetValue<ObjectGuid>("pull target")->Set(rtiTarget->GetGUID());
            return true;
        }
    }
    else
        botAI->TellError("I dont see my rti attack target");

    return false;
}

bool AttackRtiTargetAction::isUseful()
{
    if (botAI->ContainsStrategy(STRATEGY_TYPE_HEAL))
        return false;

    return true;
}
