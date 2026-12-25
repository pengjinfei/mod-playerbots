/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "ANMultipliers.h"
#include "ANActions.h"
#include "ANTriggers.h"
#include "ChooseTargetActions.h"
#include "GenericSpellActions.h"
#include "MovementActions.h"
#include "Playerbots.h"
#include "ReachTargetActions.h"
#include "ThreatHelpers.h"

float KrikthirMultiplier::GetValue(Action* action)
{
    if (!PlayerbotAI::IsDps(bot)) { return 1.0f; }

    // Freeing someone from a web: "attack web wrap" takes the target back on the next tick, so no switch away from it.
    Unit* const current = AI_VALUE(Unit*, "current target");
    if (current && current->IsAlive() && current->GetEntry() == NPC_WEB_WRAP && dynamic_cast<DpsAssistAction*>(action))
        return 0.0f;

    Unit* boss = nullptr;
    Unit* watcher = nullptr;

    GuidVector targets = AI_VALUE(GuidVector, "possible targets no los");
    for (auto& target : targets)
    {
        Unit* unit = botAI->GetUnit(target);
        if (!unit) { continue; }

        switch (unit->GetEntry())
        {
            case NPC_KRIKTHIR:
                // 只在克里克希尔的门厅里生效（同层且 60 码内）。楼下哈多诺克斯平台也能在
                // 「possible targets no los」里看到楼上活着的克里克希尔与守望者，原逻辑因此把
                // 整场哈多诺克斯的 dps assist 与群攻归零（盗贼 30/31 场零输出）。
                if (unit->IsAlive() && bot->GetExactDist2d(unit) <= 110.0f &&
                    std::fabs(unit->GetPositionZ() - bot->GetPositionZ()) <= 15.0f)
                boss = unit;
                continue;
            case NPC_WATCHER_SILTHIK:
            case NPC_WATCHER_GASHRA:
            case NPC_WATCHER_NARJIL:
            case NPC_WATCHER_SKIRMISHER:
            case NPC_WATCHER_SHADOWCASTER:
            case NPC_WATCHER_WARRIOR:
                watcher = unit;
                continue;
        }
    }

    if (boss && watcher)
    {
        // Do not target swap
        if (dynamic_cast<DpsAssistAction*>(action))
        {
            return 0.0f;
        }

        if (action->getThreatType() == Action::ActionThreatType::Aoe)
        {
            return 0.0f;
        }
    }
    return 1.0f;
}

float AnubarakMageManaMultiplier::GetValue(Action* action)
{
    if (!action || bot->getClass() != CLASS_MAGE)
        return 1.0f;

    // 注意动作实例名是 "living bomb on attacker"（CastDebuffSpellOnAttackerAction 拼的单数），
    // 策略节点/注册名才是 "living bomb on attackers"。run 469 之前按复数匹配一次都没压住：32 次炸弹里 24 次铺在小怪上，约 17k 蓝。
    std::string const& name = action->getName();
    bool const aoe = name == "blizzard" || name == "flamestrike" || name == "living bomb on attacker" ||
                     name == "living bomb on attackers";
    bool const singleBomb = name == "living bomb";
    if (!aoe && !singleBomb)
        return 1.0f;

    Unit* boss = FindThreatTarget(bot, "anub'arak");
    if (!boss)
        return 1.0f;

    if (singleBomb)
    {
        // 单体炸弹只留给 boss：run 462 仍每场 22–34 次，跟着当前目标换到哪只小怪就往哪只上，约 720 蓝一个。
        Unit* target = action->GetTarget();
        return (target && target->GetEntry() == kAnubarakEntry) ? 1.0f : 0.0f;
    }

    // 第十九轮：群攻不再一律归零。run 489–492 法师 135 个 AOE tick（≥3 小怪聚在目标 8 码内）里烈焰风暴/暴风雪 0 次，
    // 旧 boss 里同一法师烈焰风暴 10 次。条件放行：boss 潜地（不可选中，只有小怪可打）、目标 8 码内 ≥3 只活着的小怪、法师蓝 >50%。
    // 铺炸弹（living bomb on attacker）仍归零——它是单体 DoT 逐只铺，run 469 之前每场约 17k 蓝。
    if (name == "living bomb on attacker" || name == "living bomb on attackers")
        return 0.0f;
    if (!boss->HasUnitFlag(UNIT_FLAG_NOT_SELECTABLE))
        return 0.0f;
    if (bot->GetPowerPct(POWER_MANA) <= 50.0f)
        return 0.0f;
    Unit* target = action->GetTarget();
    if (!target)
        return 0.0f;
    uint32 clustered = 0;
    for (ObjectGuid const& guid : botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get())
    {
        Unit* unit = botAI->GetUnit(guid);
        if (unit && unit->IsAlive() && unit->GetDistance(target) <= 8.0f)
            ++clustered;
    }
    return clustered >= 3 ? 1.0f : 0.0f;
}

float AnubarakHeroismMultiplier::GetValue(Action* action)
{
    if (!action || bot->getClass() != CLASS_SHAMAN)
        return 1.0f;

    std::string const& name = action->getName();
    if (name != "heroism" && name != "bloodlust")
        return 1.0f;

    // 本策略也覆盖克里克塞尔/哈德诺克斯：那两战找不到阿努巴拉克，不干预。
    Creature* boss = bot->FindNearestCreature(kAnubarakEntry, 200.0f);
    if (!boss || !boss->IsAlive())
        return 1.0f;

    // 第三次出土之前一律不许放（判据与 AnubarakHeroismTrigger 完全一致）
    return AnubarakAfterThirdEmerge(botAI, bot) ? 1.0f : 0.0f;
}

float AnubarakMovementMultiplier::GetValue(Action* action)
{
    if (!action)
        return 1.0f;

    // Once clear, Dodge Pound yields. Do not chase or follow back into the cone before impact.
    std::string const& name = action->getName();
    // Near the entrance, backing away from a scarab can cross the web. Keep the arena-aware moves instead.
    if (name == "flee" && bot->GetPositionY() >= kArenaCenterY + kArenaGuardRadius)
    {
        Unit* target = AI_VALUE(Unit*, "current target");
        if (target && target->GetPositionY() < bot->GetPositionY() && FindThreatTarget(bot, "anub'arak"))
            return 0.0f;
    }

    if (name != "follow" && name != "anub'arak keep range" && !dynamic_cast<ReachTargetAction*>(action))
        return 1.0f;

    Trigger* pound = botAI->GetAiObjectContext()->GetTrigger("anub'arak pound");
    return !botAI->IsTank(bot) && pound && pound->IsActive() ? 0.0f : 1.0f;
}

float HadronoxWalkMultiplier::GetValue(Action* action)
{
    if (!action)
        return 1.0f;
    std::string const& name = action->getName();
    // The upper landing pull reaches farther than splash. Let her finish the walk and web the doors first.
    bool const advance = name == "dungeon run advance";
    if (!advance && action->getThreatType() != Action::ActionThreatType::Aoe && name != "consecration" &&
        name != "fan of knives" && name != "living bomb" && name != "living bomb on attacker")
        return 1.0f;
    constexpr uint32 kHadronox = 28921;
    Creature* boss = bot->FindNearestCreature(kHadronox, advance ? 40.0f : 30.0f);
    return boss && boss->HasReactState(REACT_PASSIVE) ? 0.0f : 1.0f;
}
