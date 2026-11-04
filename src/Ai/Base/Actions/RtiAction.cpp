/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "RtiAction.h"
#include "Event.h"
#include "Group.h"
#include "Log.h"
#include "PlayerbotAIConfig.h"
#include "Playerbots.h"
#include "RtiTargetValue.h"
#include "Strategy.h"

#include <algorithm>
#include <cmath>
#include <set>

bool RtiAction::Execute(Event event)
{
    std::string text = event.getParam();
    std::string type = "rti";
    if (text.find("cc ") == 0)
    {
        type = "rti cc";
        text = text.substr(3);
    }

    if (text.empty() || text == "?")
    {
        std::ostringstream outRti;
        outRti << "rti"
               << ": ";
        AppendRti(outRti, "rti");
        botAI->TellMaster(outRti);

        std::ostringstream outRtiCc;
        outRtiCc << "rti cc"
                 << ": ";
        AppendRti(outRtiCc, "rti cc");
        botAI->TellMaster(outRtiCc);
        return true;
    }

    context->GetValue<std::string>(type)->Set(text);

    std::ostringstream out;
    out << type << " set to: ";
    AppendRti(out, type);
    botAI->TellMaster(out);
    return true;
}

void RtiAction::AppendRti(std::ostringstream& out, std::string const type)
{
    out << AI_VALUE(std::string, type);

    std::ostringstream n;
    n << type << " target";

    if (Unit* target = AI_VALUE(Unit*, n.str()))
        out << " (" << target->GetName() << ")";
}

bool MarkRtiAction::Execute(Event /*event*/)
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;

    if (bot->InBattleground())
        return false;

    Unit* target = nullptr;
    GuidVector attackers = botAI->GetAiObjectContext()->GetValue<GuidVector>("attackers")->Get();
    GuidSet const exclusions = GatherStrategyTargetExclusions(botAI, TargetValueExclusionType::DpsTarget);
    for (ObjectGuid const guid : attackers)
    {
        if (exclusions.find(guid) != exclusions.end())
            continue;

        Unit* unit = botAI->GetUnit(guid);
        if (!unit)
            continue;

        // do not mark players
        if (unit->IsPlayer())
            continue;

        bool marked = false;
        for (uint8 i = 0; i < 8; i++)
        {
            ObjectGuid iconGUID = group->GetTargetIcon(i);
            if (iconGUID == unit->GetGUID())
            {
                marked = true;
                break;
            }
        }

        if (marked)
            continue;

        if (!target || target->GetHealth() > unit->GetHealth())
            target = unit;
    }

    if (!target)
        return false;

    std::string const rti = AI_VALUE(std::string, "rti");
    uint8 index = RtiTargetValue::GetRtiIndex(rti);
    group->SetTargetIcon(index, bot->GetGUID(), target->GetGUID());
    return true;
}

// ---- 清怪控制链的动作（docs/testing/TRASH-CC-PULL-DESIGN.md）。原在 Ai/Dungeon/Nex，2026-09-12 归位。----

namespace
{
    // 指派控制时的距离上限：施法者此刻够得着（变形术 / 妖术施法距离，不含 combat reach）才分给它。
    // 10-11 曾放宽到 60 码并让动作自己走过去，2026-10-13 还原：走过去会把怪开了（见 TrashCcCastAction）。
    constexpr float kCcAssignRange = 30.0f;
    constexpr float kSapStandOff = 11.0f;   // TrashCcSapAction 停步距离
    constexpr float kSapClearance = 12.0f;  // 站位离同组其他怪至少这么远才派闷棍
    // 控制迟迟不落地时，第一个控制图标打上多久后照样标骷髅（要小于编排层的等待上限）。
    constexpr uint32 kSkullDeadlineMs = 12000;
}

void TrashCcMarkAction::SetIcon(Group* group, uint8 icon, Unit* target)
{
    ObjectGuid const guid = target ? target->GetGUID() : ObjectGuid::Empty;
    if (group->GetTargetIcon(icon) == guid)
        return;

    // 核心的 SetTargetIcon 会顺手清掉同一目标上的其它图标，所以把骷髅挪到被控的怪上
    // 就等于解除了它的控制图标——控制职业随之停止补控，DPS 随之可以打它。
    group->SetTargetIcon(icon, bot->GetGUID(), guid);
}

bool TrashCcMarkAction::Execute(Event /*event*/)
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;

    return TrashCcGroupInCombat(bot) ? AdvanceKillOrder(group) : AssignPrePull(group);
}

bool TrashCcMarkAction::AssignPrePull(Group* group)
{
    Unit* pull = botAI->GetUnit(AI_VALUE(ObjectGuid, "pull target"));
    std::vector<Creature*> pack = TrashCcCollectPack(botAI, bot, pull);
    if (pack.empty())
        return false;

    // 治疗 → 施法者 → 其它。前面的分给控制，最后剩下的（最像近战的那只）给坦克。
    // 正在打我方的治疗的那只排最前（2026-10-11）：唯一的奶被单点打死 → 全队 2 分钟内崩，
    // 而前 20 分钟承伤与治疗一直是平衡的（见 TrashCcAttackingHealer 的注释）。
    std::stable_sort(pack.begin(), pack.end(),
                     [&](Creature* a, Creature* b)
                     {
                         int const rankA = TrashCcAttackingHealer(a, bot) ? -1 : TrashCcPreference(a);
                         int const rankB = TrashCcAttackingHealer(b, bot) ? -1 : TrashCcPreference(b);
                         return rankA < rankB;
                     });

    auto inPack = [&](Unit* unit) { return unit && std::find(pack.begin(), pack.end(), unit->ToCreature()) != pack.end(); };

    // 至少留一只给坦克。
    size_t const maxCc = pack.size() - 1;
    std::set<ObjectGuid> assigned;
    bool changed = false;

    // 十字（闷棍）先分：盗贼要潜行走过去，只能闷离它最近的那只，否则要穿过整组怪
    //（run405 attempt1/3：闷棍目标在怪堆深处，盗贼走到一半被发现，整组直接进战斗）。
    static uint8 const kIconOrder[] = { TRASH_CC_ICON_CROSS, TRASH_CC_ICON_MOON, TRASH_CC_ICON_TRIANGLE,
                                       TRASH_CC_ICON_SQUARE };
    for (uint8 icon : kIconOrder)
    {
        TrashCcRole const* role = TrashCcRoleForIcon(icon);

        Player* caster = role ? TrashCcFindCaster(bot, *role) : nullptr;
        if (!caster)
            continue;

        // 已经有合法目标的图标原样保留——控制职业可能已经在读条了，别把它的目标换掉。
        Unit* current = TrashCcIconUnit(botAI, icon);
        if (inPack(current) && TrashCcSpellFits(caster, *role, current->ToCreature()))
        {
            assigned.insert(current->GetGUID());
            continue;
        }

        if (assigned.size() >= maxCc)
            continue;

        // 闷棍：离盗贼最近的那只。羊/妖术：按优先级取第一只在 30 码施法距离内的；一只都不在距离内
        // 就**不分**（准备点必须离怪 >23 码，两只治疗未必都在 30 码内——(509,62) 到两只治疗是
        // 29.4 / 33.3 码；分一只够不着的等于让全队白等 15 秒）。10-11 曾改成"在场就分、自己走过去"，
        // 2026-10-13 还原：施法者走到 18 码会进仇恨半径把怪开了（见 TrashCcCastAction）。
        Creature* pick = nullptr;
        for (Creature* creature : pack)
        {
            if (assigned.count(creature->GetGUID()) || !TrashCcSpellFits(caster, *role, creature))
                continue;

            if (icon == TRASH_CC_ICON_CROSS)
            {
                // 盗贼要站到目标 11 码处才闷得到；那个位置离同组别的怪不到 12 码就会先被它看穿：
                // 魔枢英雄紧凑的怪组闷棍 4 场只落地 1 次，每次被发现都是整组冲上来（run 1929 科卢尔格、run 1933 水晶守护者）。
                float const angle = creature->GetAngle(caster);
                float const standX = creature->GetPositionX() + kSapStandOff * std::cos(angle);
                float const standY = creature->GetPositionY() + kSapStandOff * std::sin(angle);
                bool seen = false;
                for (Creature* other : pack)
                    if (other != creature && other->GetExactDist2d(standX, standY) < kSapClearance)
                    {
                        seen = true;
                        break;
                    }
                if (seen)
                    continue;
                if (!pick || caster->GetDistance(creature) < caster->GetDistance(pick))
                    pick = creature;
                continue;
            }

            if (caster->GetDistance(creature) <= kCcAssignRange)
            {
                pick = creature;
                break;
            }
        }
        if (!pick)
            continue;

        SetIcon(group, icon, pick);
        assigned.insert(pick->GetGUID());
        if (PlayerbotAI* casterAI = GET_PLAYERBOT_AI(caster))
            casterAI->GetAiObjectContext()->GetValue<std::string>("rti cc")->Set(role->iconName);
        if (!sPlayerbotAIConfig.LogInGroupOnly)
            LOG_DEBUG("playerbots", "trash cc mark: {} -> {} on {} ({}) for {} dist={:.1f}", bot->GetName(),
                      role->iconName, pick->GetName(), pick->GetGUID().GetCounter(), caster->GetName(),
                      caster->GetDistance(pick));
        changed = true;
    }

    // 骷髅：没分给控制的里最靠后的那只（最像近战）。**等分出去的控制全部落地再标**——
    // 骷髅一出现，上游 AttackersValue 就把它当成攻击者，DPS/治疗会在开怪前先动手（run402）。
    // 但也不能等太久：控制放不出来（被沉默、冷却、盗贼被发现）时编排层到点照样开怪，
    // 骷髅缺席会让战斗中的「挪骷髅」把还没被控住的怪当成"都控着了"而放出一只真被控的
    //（run406：门禁超时开怪时骷髅未标，坦克把骷髅挪到了被闷棍的那只上）。
    // 所以：全部落地、或有没被控的怪已进战斗、或第一个控制图标已经打了 12 秒，就标骷髅。
    // 一只都没分给控制时不标：没有控制要等，「全部落地」空成立，骷髅一挂上开怪前的排除（只在有控制图标时生效）
    // 就不管它，而编排层的门禁还要等 no_plan 才开怪——这段空档里 DPS 把骷髅打了，达克萨隆要塞第一大厅 14 只
    // 被萨满的烈焰震击整片拉起（my-mac run100070：控制职业在 45 码外的退守点，30 码内一只都分不出去）。
    // 开怪后由 AdvanceKillOrder 从攻击者里标骷髅；没有被控的怪，也就不会误放。
    if (assigned.empty())
    {
        context->GetValue<std::string>("rti")->Set("skull");
        return changed;
    }
    bool allLanded = true;
    bool engaged = false;
    uint32 oldestIconMs = 0;
    for (ObjectGuid const& guid : assigned)
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsAlive())
            continue;
        if (!TrashCcIncapacitated(unit, bot))
        {
            allLanded = false;
            if (unit->IsInCombat())
                engaged = true;
        }
    }
    for (uint8 icon : kIconOrder)
        oldestIconMs = std::max(oldestIconMs, TrashCcIconAgeMs(botAI, icon));
    if (!allLanded && !engaged && oldestIconMs < kSkullDeadlineMs)
    {
        context->GetValue<std::string>("rti")->Set("skull");
        return changed;
    }

    Unit* skull = TrashCcIconUnit(botAI, TRASH_CC_ICON_SKULL);
    if (!inPack(skull) || assigned.count(skull->GetGUID()) || TrashCcIncapacitated(skull, bot))
    {
        skull = nullptr;
        for (auto it = pack.rbegin(); it != pack.rend(); ++it)
            if (!assigned.count((*it)->GetGUID()) && !TrashCcIncapacitated(*it, bot))
            {
                skull = *it;
                break;
            }

        if (skull)
        {
            SetIcon(group, TRASH_CC_ICON_SKULL, skull);
            changed = true;
        }
    }

    context->GetValue<std::string>("rti")->Set("skull");
    return changed;
}

bool TrashCcMarkAction::AdvanceKillOrder(Group* group)
{
    auto const preference = [](Unit* unit)
    { return unit->ToCreature() ? TrashCcPreference(unit->ToCreature()) == 0 ? 0 : 1 : 1; };
    auto const Ranks = [&](Unit* a, Unit* b)
    {
        int const pa = preference(a);
        int const pb = preference(b);
        return pa != pb ? pa < pb : bot->GetDistance(a) < bot->GetDistance(b);
    };

    // 先找活着的、没有控制图标的攻击者，离坦克最近的优先。
    Unit* best = nullptr;
    for (ObjectGuid const& guid : AI_VALUE(GuidVector, "attackers"))
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || !unit->IsAlive() || !unit->IsCreature() || TrashCcIncapacitated(unit, bot))
            continue;

        bool ccIcon = false;
        for (uint8 icon : { TRASH_CC_ICON_MOON, TRASH_CC_ICON_SQUARE, TRASH_CC_ICON_CROSS,
                            TRASH_CC_ICON_TRIANGLE })
            if (group->GetTargetIcon(icon) == guid)
                ccIcon = true;
        if (ccIcon)
            continue;

        // Healers first, as players kill them (a cleric's shields and flash heals keep the rest alive), then by
        // distance to the tank.
        if (!best || Ranks(unit, best))
            best = unit;
    }

    // Sheep puts its caster in combat before the loose pack enters "attackers". Do not release that sheep while
    // the tank still has an unengaged member to pull (Ahn'kahet pack 1745, runs 2454/2459).
    if (!best && !bot->IsInCombat())
    {
        Unit* pull = botAI->GetUnit(AI_VALUE(ObjectGuid, "pull target"));
        for (Creature* creature : TrashCcCollectPack(botAI, bot, pull))
        {
            if (TrashCcIncapacitated(creature, bot))
                continue;
            bool ccIcon = false;
            for (uint8 icon : {TRASH_CC_ICON_MOON, TRASH_CC_ICON_SQUARE, TRASH_CC_ICON_CROSS, TRASH_CC_ICON_TRIANGLE})
                if (group->GetTargetIcon(icon) == creature->GetGUID())
                    ccIcon = true;
            if (!ccIcon && (!best || Ranks(creature, best)))
                best = creature;
        }
    }

    if (best)
    {
        SetIcon(group, TRASH_CC_ICON_SKULL, best);
        return true;
    }

    // 其次：有控制图标但**此刻没被控住**、而且在打我们的（控制没放出来/被打掉了还没补上）。
    // 它本来就在战斗里，先杀它不破坏任何控制。
    for (uint8 icon : { TRASH_CC_ICON_CROSS, TRASH_CC_ICON_SQUARE, TRASH_CC_ICON_MOON,
                        TRASH_CC_ICON_TRIANGLE })
    {
        Unit* unit = TrashCcIconUnit(botAI, icon);
        if (unit && unit->IsInCombat() && !TrashCcIncapacitated(unit, bot))
        {
            SetIcon(group, TRASH_CC_ICON_SKULL, unit);
            return true;
        }
    }

    // 只剩被控的：闷棍（只能用一次）→ 妖术（45 秒冷却）→ 变形术 / 束缚亡灵（都可反复）依次放出来打。
    for (uint8 icon : { TRASH_CC_ICON_CROSS, TRASH_CC_ICON_SQUARE, TRASH_CC_ICON_MOON,
                        TRASH_CC_ICON_TRIANGLE })
    {
        if (Unit* unit = TrashCcIconUnit(botAI, icon))
        {
            SetIcon(group, TRASH_CC_ICON_SKULL, unit);
            return true;
        }
    }

    return false;
}

bool TrashCcSapAction::isUseful()
{
    TrashCcRole const* role = TrashCcRoleForClass(CLASS_ROGUE);
    return role && TrashCcCastTarget(botAI, bot, *role) != nullptr;
}

bool TrashCcSapAction::Execute(Event /*event*/)
{
    TrashCcRole const* role = TrashCcRoleForClass(CLASS_ROGUE);
    Unit* target = role ? TrashCcCastTarget(botAI, bot, *role) : nullptr;
    if (!target)
        return false;

    if (!bot->HasStealthAura())
        return botAI->CastSpell("stealth", bot);

    // 闷棍射程 10 码，核心 CheckRange 还会加上双方的 combat reach（约 +3 码）；同级怪正面约 10.5 码
    // 就能看穿潜行，所以停在 11 码。曾试过「绕到目标背后 10 码」（run412/413 共 4 场闷棍 0 次落地，
    // 此前径直走是 5 场 4 次），绕行路线反而穿过怪堆，已退回径直接近。
    if (bot->GetExactDist2d(target) > 11.5f)
        return MoveNear(target, 11.0f);

    // 先走 CanCastSpell：失败原因会进 Playerbots.log（LogInGroupOnly = 0 时），直接 CastSpell 失败是静默的。
    if (!botAI->CanCastSpell("sap", target))
        return false;

    return botAI->CastSpell("sap", target);
}
