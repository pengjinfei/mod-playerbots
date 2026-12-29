/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "RtiAction.h"
#include "CellImpl.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "LastMovementValue.h"
#include "Event.h"
#include "Group.h"
#include "Log.h"
#include "PlayerbotAIConfig.h"
#include "PlayerbotRepository.h"
#include "Playerbots.h"
#include "RtiTargetValue.h"
#include "Strategy.h"

#include <algorithm>
#include <cmath>
#include <list>
#include <string>
#include <vector>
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
    PlayerbotRepository::instance().Save(botAI);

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
    constexpr float kSapAssignRange = 45.0f;  // 盗贼离目标超过这个距离或看不见它就不派闷棍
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
    if (icon == TRASH_CC_ICON_SKULL && !sPlayerbotAIConfig.LogInGroupOnly)
        LOG_DEBUG("playerbots", "cc skull: {} old={} new={} tankCombat={} targetCombat={}", bot->GetName(),
                  group->GetTargetIcon(icon).ToString(), guid.ToString(), bot->IsInCombat(),
                  target && target->IsInCombat());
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
    // What is marked already counts first: a cross dealt late (the rogue came into reach after the first tick) must not
    // take the mage's moon target or leave the tank with nothing.
    for (uint8 icon : kIconOrder)
        if (Unit* current = TrashCcIconUnit(botAI, icon))
            if (inPack(current))
                assigned.insert(current->GetGUID());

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
                // Held at a gathering point round a corner the rogue never sees its target, the sap never starts and
                // the leader waits out the whole gate: 10 of 40 saps assigned at a median 49 yd, 10 gates timed out at
                // 25 s (heroic-unified-2026-12-16 q1-x2). The casters have had their 30 yd rule all along.
                if (caster->GetDistance(creature) > kSapAssignRange || !caster->IsWithinLOSInMap(creature))
                    continue;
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
        // Combat can start before this gate opens. A skull from an earlier pack would block target changes.
        if (Unit* skull = TrashCcIconUnit(botAI, TRASH_CC_ICON_SKULL);
            changed && skull && !inPack(skull) && botAI->HasStrategy("dungeon run", BOT_STATE_NON_COMBAT))
        {
            SetIcon(group, TRASH_CC_ICON_SKULL, nullptr);
            context->GetValue<GuidVector>("attackers")->Reset();
        }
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

        // A cross on one awake in the fight means nothing any more, Sap only lands out of combat: the skull went to a
        // Ranger 21 yd out with a Berserker nobody had sapped in the tank's face (Nexus heroic, lfull841 realm 6).
        bool ccIcon = false;
        for (uint8 icon : { TRASH_CC_ICON_MOON, TRASH_CC_ICON_SQUARE, TRASH_CC_ICON_CROSS,
                            TRASH_CC_ICON_TRIANGLE })
            if (group->GetTargetIcon(icon) == guid && !(icon == TRASH_CC_ICON_CROSS && unit->IsInCombat()))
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

    // Finish engaged enemies before starting a fresh fight with a sapped bystander, and those the others may reach before
    // those past their leash to the tank: the skull went to one sapped 47 yd out with a shackled one 12 yd away, and the
    // group stood 22 to 41 s until the Shackle ran out (6 of 220 heroic runs, Pit of Saron and Utgarde Keep).
    auto const Rank = [&](Unit* unit)
    { return (unit->IsInCombat() ? 2 : 0) + (bot->GetExactDist(unit) <= botAI->GetRange("heal") ? 1 : 0); };
    for (uint8 icon : {TRASH_CC_ICON_CROSS, TRASH_CC_ICON_SQUARE, TRASH_CC_ICON_MOON, TRASH_CC_ICON_TRIANGLE})
    {
        Unit* unit = TrashCcIconUnit(botAI, icon);
        if (!unit)
            continue;

        if (unit->IsInCombat() && !TrashCcIncapacitated(unit, bot))
        {
            best = unit;
            break;
        }

        // Keep the release order (Sap, Hex, Polymorph, Shackle) among equals.
        if (!best || Rank(unit) > Rank(best))
            best = unit;
    }

    if (!best)
        return false;

    SetIcon(group, TRASH_CC_ICON_SKULL, best);
    return true;
}

bool TrashCcSapAction::isUseful()
{
    TrashCcRole const* role = TrashCcRoleForClass(CLASS_ROGUE);
    return role && TrashCcCastTarget(botAI, bot, *role) != nullptr;
}

namespace
{
constexpr float kSapAlertMargin = 2.0f;  // facing drift and the overshoot of a move
constexpr float kSapPathStep = 1.5f;
constexpr float kSapFoeRangeTarget = 40.0f;
constexpr float kSapFoeRangeBot = 30.0f;
// From the first tick without a way in. Not less: 7 of 54 landed saps took 33 to 38 s to their Distract (Utgarde Keep).
constexpr uint32 kSapWaitMs = 45 * IN_MILLISECONDS;
constexpr float kSapStageDist = 19.0f;   // waiting spot short of the pack: Distract (29 yd) still lands 9 yd past the target
constexpr float kDistractRange = 29.0f;
constexpr float kDistractRadius = 10.0f;            // Spell.dbc 1725 effect radius
constexpr uint32 kDistractMs = 10 * IN_MILLISECONDS;  // Spell.dbc 1725 effect 69 base points
constexpr uint32 kDistractSlackMs = 1500;

// A creature notices a stealthed player in its front half out to this distance (core CanDetectStealthOf with
// checkAlert, from the live stealth and detection values); behind it, only inside its combat reach. The alert turns
// it to face the player (CreatureAI::TriggerAlert), which puts the player in its front: about 11 yd for a level 81
// mob against a level 80 rogue, detection itself about 9 yd.
float SapAlertRadius(Unit* foe, Player* bot)
{
    // Sees through stealth at any range, but only goes for what is within its attack distance.
    if (foe->HasAuraTypeWithMiscvalue(SPELL_AURA_DETECT_STEALTH, STEALTH_GENERAL))
        return foe->ToCreature() ? foe->ToCreature()->GetAttackDistance(bot) + foe->GetCombatReach() : 30.0f;

    int32 const detection = 30 + int32(foe->getLevelForTarget(bot) - 1) * 5 +
                            foe->m_stealthDetect.GetValue(STEALTH_GENERAL) - bot->m_stealth.GetValue(STEALTH_GENERAL);
    float const radius = float(detection) * 0.3f + foe->GetCombatReach();
    return radius + radius * 0.08f + 1.5f;
}

struct SapFoe
{
    Unit* unit;
    float x, y, reach, radius, facing, homeFacing;
    bool moving, distracted;
};

std::vector<SapFoe> SapFoes(Player* bot, Unit* target)
{
    std::list<Unit*> units;
    for (std::pair<WorldObject*, float> const around : { std::pair<WorldObject*, float>(target, kSapFoeRangeTarget),
                                                         std::pair<WorldObject*, float>(bot, kSapFoeRangeBot) })
    {
        Acore::AnyUnfriendlyUnitInObjectRangeCheck check(around.first, bot, around.second);
        Acore::UnitListSearcher<Acore::AnyUnfriendlyUnitInObjectRangeCheck> searcher(around.first, units, check);
        Cell::VisitObjects(around.first, searcher, around.second);
    }

    // The same creatures TriggerAlert would turn: hostile, out of combat, not civilian, passive or immune to players.
    std::set<Unit*> seen;
    std::vector<SapFoe> foes;
    for (Unit* unit : units)
    {
        Creature* creature = unit->ToCreature();
        if (!creature || !seen.insert(unit).second || creature->IsInCombat() || creature->IsCivilian() ||
            creature->HasReactState(REACT_PASSIVE) || creature->IsImmuneToPC() || !creature->IsHostileTo(bot))
            continue;
        foes.push_back({ unit, unit->GetPositionX(), unit->GetPositionY(), unit->GetCombatReach(),
                         SapAlertRadius(unit, bot), unit->GetOrientation(), creature->GetHomePosition().GetOrientation(),
                         unit->isMoving(), unit->HasUnitState(UNIT_STATE_DISTRACTED) });
    }
    return foes;
}

// Same test as Position::HasInArc(M_PI, spot).
bool SapFacesSpot(SapFoe const& foe, float facing, float x, float y)
{
    float const angle = Position::NormalizeOrientation(std::atan2(y - foe.y, x - foe.x) - facing);
    return angle <= float(M_PI) / 2.0f || angle >= 3.0f * float(M_PI) / 2.0f;
}

// trustDistract: the distracted facings last for the whole walk (our own Distract, inside its time budget). Otherwise a
// distracted creature (someone else's Distract, an alert, ours running out) may turn back to its home facing any moment.
bool SapSpotHidden(std::vector<SapFoe> const& foes, float x, float y, bool trustDistract)
{
    for (SapFoe const& foe : foes)
    {
        float const dist = std::hypot(x - foe.x, y - foe.y);
        if (dist <= foe.reach + 0.5f)
            return false;
        if (dist >= foe.radius + kSapAlertMargin)
            continue;
        // A walking creature turns on its way: count it as facing everywhere.
        if (foe.moving || SapFacesSpot(foe, foe.facing, x, y))
            return false;
        if (foe.distracted && !trustDistract && SapFacesSpot(foe, foe.homeFacing, x, y))
            return false;
    }
    return true;
}

// shortcut: samples the straight line, while MoveTo follows the navmesh path; good enough on the open floors packs
// stand on, sample the real path if a rogue is still spotted on the way in.
bool SapPathHidden(std::vector<SapFoe> const& foes, float fromX, float fromY, float toX, float toY, bool trustDistract)
{
    float const dx = toX - fromX;
    float const dy = toY - fromY;
    int const steps = std::max(1, int(std::ceil(std::hypot(dx, dy) / kSapPathStep)));
    for (int i = 1; i <= steps; ++i)
    {
        float const f = float(i) / float(steps);
        if (!SapSpotHidden(foes, fromX + dx * f, fromY + dy * f, trustDistract))
            return false;
    }
    return true;
}

// A spot behind the target in melee range, hidden, reached by a hidden walk. msLeft (0: none) is what is left of a
// Distract: distracted creatures turn back to their home facing when it ends (DistractMovementGenerator::Finalize),
// so the walk in and the walk back out (the rogue follows the group after the sap) both fit in it.
bool SapBackSpot(Player* bot, Unit* target, std::vector<SapFoe> const& foes, float targetFacing, uint32 msLeft,
                 float& x, float& y, float& z)
{
    float const backDist = target->GetCombatReach() + 1.0f;
    for (float const turn : { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f })
    {
        float const angle = Position::NormalizeOrientation(targetFacing + float(M_PI) + turn);
        x = target->GetPositionX() + backDist * std::cos(angle);
        y = target->GetPositionY() + backDist * std::sin(angle);
        z = target->GetPositionZ();
        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(target, target->GetPositionX(), target->GetPositionY(),
                                                             target->GetPositionZ(), x, y, z))
            continue;
        if (target->GetExactDist2d(x, y) < backDist - 0.5f)
            continue;
        if (!SapSpotHidden(foes, x, y, msLeft != 0) ||
            !SapPathHidden(foes, bot->GetPositionX(), bot->GetPositionY(), x, y, msLeft != 0))
            continue;
        if (msLeft)
        {
            float const speed = std::max(bot->GetSpeed(MOVE_RUN), 1.0f);
            if (2.0f * bot->GetExactDist2d(x, y) / speed * IN_MILLISECONDS + kDistractSlackMs > msLeft)
                continue;
        }
        return true;
    }
    return false;
}
}  // namespace

// Sap is a melee spell (Spell.dbc range index 2: 5 yd plus combat reach). A rogue saps from behind: in front the
// target notices the rogue long before melee range. So, like a player: Distract the pack so it faces away (all
// creatures within 10 yd of the spot turn to it for 10 s, no threat, stealth kept), walk in from behind outside
// every creature's front alert radius, sap. With no hidden way in, no sap: the pack is pulled with the target awake.
// Replaces a straight walk to 11 yd that never reached melee range (b1-b7: 5 saps in 109 assignments) and stood
// in the front of whatever faced it (2026-12-13 UK b7 realm 2 death).
bool TrashCcSapAction::Execute(Event /*event*/)
{
    TrashCcRole const* role = TrashCcRoleForClass(CLASS_ROGUE);
    Unit* target = role ? TrashCcCastTarget(botAI, bot, *role) : nullptr;
    if (!target)
        return false;

    // Stealth cooling down (10 s after it was last left) is waited for: a false here handed the tick to follow and the
    // attempt was over before it began (6 of 40).
    if (!bot->HasStealthAura())
        return botAI->CastSpell("stealth", bot) ||
               bot->GetSpellHistory()->HasCooldown(AI_VALUE2(uint32, "spell id", "stealth"));

    auto trace = [&](char const* step, size_t foes, std::string const& extra = "")
    {
        LOG_DEBUG("playerbots", "trash cc sap: {} {} on {} ({}) dist={:.1f} foes={} distracted={}{}", bot->GetName(),
                  step, target->GetName(), target->GetGUID().GetCounter(), bot->GetExactDist2d(target), foes,
                  target->HasUnitState(UNIT_STATE_DISTRACTED), extra);
    };

    // Waiting (out of energy, Distract cooling down, no hidden way yet) holds the rogue where it is: a false return
    // hands the tick to follow / return-to-stay, which walks it back to the group and wastes the Distract window.
    // Only before the pull, and only on a spot no creature can see.
    bool const beforePull = !target->IsInCombat() && !TrashCcGroupInCombat(bot);

    // In melee range the target sees the rogue unless its back is turned; sap either way, it is the last chance.
    if (bot->IsWithinMeleeRange(target))
    {
        trace("sap", 0);
        // 先走 CanCastSpell：失败原因会进 Playerbots.log（LogInGroupOnly = 0 时），直接 CastSpell 失败是静默的。
        if (botAI->CanCastSpell("sap", target))
            return botAI->CastSpell("sap", target);
        return beforePull;
    }

    // A walk already under way is refused as a duplicate move, and that false handed the tick away mid-approach: to the
    // out-of-combat "unstealth" (the rogue stood up 8-18 yd from the pack) or to follow (it walked back). Of 111 traced
    // attempts in 200 heroic runs 61 ended while still walking in and 33 reached the target; all 33 saps landed.
    auto const Walk = [&](float wx, float wy, float wz)
    {
        // Its own walk only: one issued by follow would be kept going, away from the target.
        return MoveTo(bot->GetMapId(), wx, wy, wz, false, false, false, true) ||
               (bot->isMoving() && AI_VALUE(LastMovement&, "last movement").issuer == getName());
    };
    std::vector<SapFoe> const foes = SapFoes(bot, target);

    uint32 const now = getMSTime();
    uint32 const sinceDistract = distractMs ? getMSTimeDiff(distractMs, now) : kDistractMs;
    bool const ownDistract = sinceDistract < kDistractMs && target->HasUnitState(UNIT_STATE_DISTRACTED);

    // A walk under way that is no longer hidden (Distract wore off, a creature turned) stops before it gets seen.
    if (bot->isMoving())
    {
        LastMovement const& last = AI_VALUE(LastMovement&, "last movement");
        if (!SapPathHidden(foes, bot->GetPositionX(), bot->GetPositionY(), last.lastMoveToX, last.lastMoveToY,
                           ownDistract))
        {
            bot->StopMoving();
            trace("stop", foes.size());
            return true;
        }
    }

    float x, y, z;
    if (SapBackSpot(bot, target, foes, target->GetOrientation(), ownDistract ? kDistractMs - sinceDistract : 0, x, y,
                    z))
    {
        trace("approach", foes.size());
        return Walk(x, y, z);
    }

    float const dx = target->GetPositionX() - bot->GetPositionX();
    float const dy = target->GetPositionY() - bot->GetPositionY();
    float const dist = std::max(std::hypot(dx, dy), 0.1f);

    // Distract a spot past the target so the pack turns its back to us. A creature beyond the spot would turn to face
    // us, so try spots further out until the predicted facings open a hidden way in.
    uint32 const distractId = AI_VALUE2(uint32, "spell id", "distract");
    // Why no Distract went out, for the trace: the waits below ran 10-18 s with nothing in the log to say which.
    char const* noDistract = !distractId ? "unknown"
                             : sinceDistract < kDistractMs || target->HasUnitState(UNIT_STATE_DISTRACTED) ? "running"
                                                                                                          : "cooldown";
    if (distractId && sinceDistract >= kDistractMs && !target->HasUnitState(UNIT_STATE_DISTRACTED) &&
        !bot->GetSpellHistory()->HasCooldown(distractId))
    {
        noDistract = "range";
        for (float const past : { 4.0f, 6.0f, 8.0f, 9.0f })
        {
            float const px = target->GetPositionX() + dx / dist * past;
            float const py = target->GetPositionY() + dy / dist * past;
            float const pz = target->GetPositionZ();
            if (bot->GetExactDist2d(px, py) > kDistractRange)
                break;
            if (!bot->IsWithinLOS(px, py, pz + 1.0f))
            {
                noDistract = "sight";
                continue;
            }
            std::vector<SapFoe> turned = foes;
            std::string hit;
            for (SapFoe& foe : turned)
            {
                if (std::hypot(px - foe.x, py - foe.y) > kDistractRadius - 0.5f)
                    continue;
                foe.facing = std::atan2(py - foe.y, px - foe.x);
                foe.moving = false;  // MoveDistract stops a walker too
                foe.distracted = true;
                hit += " " + std::to_string(foe.unit->GetGUID().GetCounter());
            }
            if (!SapBackSpot(bot, target, turned, std::atan2(py - target->GetPositionY(), px - target->GetPositionX()),
                             kDistractMs, x, y, z))
            {
                noDistract = "no-way-after";
                continue;
            }
            if (botAI->CanCastSpell(distractId, px, py, pz) && botAI->CastSpell(distractId, px, py, pz))
            {
                distractMs = now;
                trace("distract", foes.size(), " past=" + std::to_string(int(past)) + " turned=" + hit);
                return true;
            }
            noDistract = "refused";
            break;
        }
    }

    // Still no way in: back to the group. The leader gives a control up after 25 s, but counts only once everyone is at
    // the gathering point; held here 37 yd off it, the two waited for each other until the run was aborted (Ahn'kahet
    // heroic, hfull841 realm 8).
    if (beforePull && TrashCcIconAgeMs(botAI, TRASH_CC_ICON_CROSS) >= kSapWaitMs)
    {
        trace("gave-up", foes.size(), std::string(" distract=") + noDistract);
        return false;
    }

    // Too far to Distract past the target: close in to a hidden spot short of the pack - on the line to it, or a
    // little to either side, nearest first.
    if (dist > kSapStageDist + 3.0f)
    {
        float const toBot = std::atan2(-dy, -dx);
        for (float const stage : { kSapStageDist, kSapStageDist + 3.0f, kSapStageDist + 6.0f })
        {
            if (stage > dist - 1.0f)
                break;
            for (float const turn : { 0.0f, 0.5f, -0.5f })
            {
                float const sx = target->GetPositionX() + stage * std::cos(toBot + turn);
                float const sy = target->GetPositionY() + stage * std::sin(toBot + turn);
                x = sx;
                y = sy;
                z = bot->GetPositionZ();
                // A wall cut the line short: the same clipped spot would come back every tick (clamped-move livelock).
                if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                                     bot->GetPositionZ(), x, y, z) ||
                    std::hypot(x - sx, y - sy) >= 1.0f || !SapSpotHidden(foes, x, y, false) ||
                    !SapPathHidden(foes, bot->GetPositionX(), bot->GetPositionY(), x, y, false))
                    continue;
                trace("stage", foes.size());
                return Walk(x, y, z);
            }
        }
    }

    if (beforePull && SapSpotHidden(foes, bot->GetPositionX(), bot->GetPositionY(), ownDistract))
    {
        trace("hold", foes.size(), std::string(" distract=") + noDistract);
        return true;
    }

    trace("no-hidden-way", foes.size(), std::string(" distract=") + noDistract);
    return false;
}
