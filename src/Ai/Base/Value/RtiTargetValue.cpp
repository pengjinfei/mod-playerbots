/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "RtiTargetValue.h"
#include "AttackersValue.h"
#include "Creature.h"
#include "Group.h"
#include "Playerbots.h"
#include "ServerFacade.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Timer.h"

#include <algorithm>
#include <map>
#include <set>

int32 RtiTargetValue::GetRtiIndex(std::string const rti)
{
    int32 index = -1;
    if (rti == "star")
        index = 0;
    else if (rti == "circle")
        index = 1;
    else if (rti == "diamond")
        index = 2;
    else if (rti == "triangle")
        index = 3;
    else if (rti == "moon")
        index = 4;
    else if (rti == "square")
        index = 5;
    else if (rti == "cross")
        index = 6;
    else if (rti == "skull")
        index = 7;

    return index;
}

// An opening Polymorph calls nearby mobs to the mage before the tank can pull (Gundrak, hn2 realm 6).
// Let the tank start the fight. Sap is the only pre-pull control that does not engage the pack.
static bool WaitForTankPull(PlayerbotAI* botAI, Unit* target, int32 icon)
{
    if (target->IsInCombat() ||
        (icon != TRASH_CC_ICON_MOON && icon != TRASH_CC_ICON_SQUARE && icon != TRASH_CC_ICON_TRIANGLE))
        return false;

    Player* bot = botAI->GetBot();
    Group* group = bot->GetGroup();
    if (!group)
        return false;

    // The tank leading the route can be the party's master without owning the group.
    auto runsRoute = [&](Player* leader)
    {
        if (!leader || leader->GetGroup() != group || !leader->IsInMap(bot))
            return false;
        PlayerbotAI* leaderAI = GET_PLAYERBOT_AI(leader);
        return leaderAI && (leaderAI->HasStrategy("dungeon run", BOT_STATE_NON_COMBAT) ||
                            leaderAI->HasStrategy("dungeon run", BOT_STATE_COMBAT));
    };
    return runsRoute(botAI->GetMaster()) || runsRoute(group->GetLeader());
}

Unit* RtiTargetValue::Calculate()
{
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;

    std::string const rti = AI_VALUE(std::string, type);
    int32 index = GetRtiIndex(rti);

    if (index == -1)
        return nullptr;

    ObjectGuid guid = group->GetTargetIcon(index);
    if (!guid)
        return nullptr;

    //////////////////////////////////////////////////////begin: delete below check
    // Some units that need to be killed in battle are not on the list of attackers,
    // such as the Kor'kron Battle-Mage in Icecrown Citadel.

    // GuidVector attackers = context->GetValue<GuidVector >("attackers")->Get();
    // if (find(attackers.begin(), attackers.end(), guid) == attackers.end())
    //     return nullptr;
    //
    //////////////////////////////////////////////////////end: delete below check

    Unit* unit = botAI->GetUnit(guid);
    if (!unit || unit->isDead() || !bot->IsWithinLOSInMap(unit) || !AttackersValue::IsValidTarget(unit, bot) ||
        ServerFacade::instance().IsDistanceGreaterThan(ServerFacade::instance().GetDistance2d(bot, unit),
                                             sPlayerbotAIConfig.SightDistance))
        return nullptr;

    if (type == "rti cc" && WaitForTankPull(botAI, unit, index))
        return nullptr;

    // Also prevent chasing raid icon targets that are too far away from the master,
    // even if they are technically visible to the bot.
    if (Player* master = botAI->GetMaster())
    {
        if (master->IsInWorld() && master->GetMapId() == unit->GetMapId() &&
            ServerFacade::instance().IsDistanceGreaterThan(ServerFacade::instance().GetDistance2d(master, unit),
                sPlayerbotAIConfig.SightDistance))
            return nullptr;
    }

    return unit;
}

// ---- 清怪控制链的共享判据（docs/testing/TRASH-CC-PULL-DESIGN.md）。原在 Ai/Dungeon/Nex，2026-09-12 归位。----

namespace
{
    TrashCcRole const kTrashCcRoles[] =
    {
        // 顺序即控制质量：变形术与束缚亡灵都可反复上，妖术 45 秒冷却，闷棍只能在脱战时用一次。
        // 指派时按这个顺序把最值得控的怪（治疗）分给最可靠的控制。
        // 末列是 Spell.dbc 的 TargetCreatureType 掩码，按法术数据填（见头文件注释）。
        { TRASH_CC_ICON_MOON,     "moon",     "polymorph",      CLASS_MAGE,   193 },  // 野兽+人形+小动物
        { TRASH_CC_ICON_TRIANGLE, "triangle", "shackle undead", CLASS_PRIEST,  32 },  // 只对亡灵
        { TRASH_CC_ICON_SQUARE,   "square",   "hex",            CLASS_SHAMAN,  65 },  // 野兽+人形
        { TRASH_CC_ICON_CROSS,    "cross",    "sap",            CLASS_ROGUE,   71 },  // 野兽+龙类+恶魔+人形
    };

    // 同一组怪的判定半径：拉怪目标周围这个距离内的敌人算一组。
    constexpr float kTrashPackRadius = 15.0f;
    // 只对成组的怪启用控制链；落单/两只直接 A 掉更快。
    constexpr size_t kTrashPackMinSize = 3;
    // 控制职业离坦克多远以内算「在场」。
    constexpr float kCasterPresenceRange = 60.0f;
    // 羊/妖术最多等闷棍先落地多久（盗贼潜行绕到目标背后约 30 码，6–9 秒）。
    constexpr uint32 kSapLeadMs = 12000;
    // 盗贼还潜行着、已经在目标附近时再多等一会儿；必须早于领队闸门的 25 秒上限，给读条留时间。
    constexpr uint32 kSapLeadUnderWayMs = 18000;
    constexpr float kSapUnderWayRange = 35.0f;

    bool IsCcablePackMember(Unit* unit, Player* bot)
    {
        Creature* creature = unit ? unit->ToCreature() : nullptr;
        if (!creature || !creature->IsAlive() || creature->IsDungeonBoss() || creature->isWorldBoss())
            return false;

        if (creature->IsPet() || creature->IsTotem())
            return false;

        // A summon is an encounter's add or someone's minion - except trash a script sends: Pit of Saron's ambushes
        // are summoned by an event creature standing out of combat, six elites at a time, and none was ever
        // controlled (run 2276, wipe).
        if (TempSummon const* summon = creature->ToTempSummon())
        {
            Unit* summoner = summon->GetSummonerUnit();
            Creature* summonerCreature = summoner ? summoner->ToCreature() : nullptr;
            if (!summonerCreature || summonerCreature->IsInCombat() || summonerCreature->IsDungeonBoss() ||
                summonerCreature->isWorldBoss())
                return false;
        }
        else if (creature->IsSummon())
            return false;

        return AttackersValue::IsPossibleTarget(creature, bot);
    }
}

namespace
{
    // 各副本登记的「治疗小怪」entry：优先分给控制。
    std::set<uint32>& TrashCcHealerEntries()
    {
        static std::set<uint32> entries;
        return entries;
    }

    std::map<uint32, std::set<uint8>>& TrashCcDisabledClasses()
    {
        static std::map<uint32, std::set<uint8>> classes;
        return classes;
    }

    bool TrashCcRoleEnabled(Player const* bot, TrashCcRole const& role)
    {
        if (!bot)
            return false;
        auto const it = TrashCcDisabledClasses().find(bot->GetMapId());
        return it == TrashCcDisabledClasses().end() || !it->second.count(role.casterClass);
    }
}

void TrashCcRegisterHealerEntries(std::initializer_list<uint32> entries)
{
    TrashCcHealerEntries().insert(entries.begin(), entries.end());
}

void TrashCcRegisterDisabledClasses(uint32 mapId, std::initializer_list<uint8> classes)
{
    auto& disabled = TrashCcDisabledClasses()[mapId];
    disabled.insert(classes.begin(), classes.end());
}

int TrashCcPreference(Creature* creature)
{
    if (TrashCcHealerEntries().count(creature->GetEntry()) || TrashCcHealerEntries().count(creature->GetOriginalEntry()))
        return 0;

    return creature->getPowerType() == POWER_MANA ? 1 : 2;
}

// 这只怪是不是正在打我们队伍里的治疗。2026-10-11 安卡赫特整本实证：治疗者（队伍里唯一的奶）被
// 30111 Twilight Worshipper 单点 23,359 打死（run2437，22–25 分钟段），随后 2 分钟内全队崩盘 ——
// 而前 20 分钟承伤与治疗一直是平衡的。所以"谁在打奶"必须是**最高优先**的控制候选，
// 排在"治疗怪/有法力"之前：控住它 = 保住唯一的奶源。
bool TrashCcAttackingHealer(Creature* creature, Player* bot)
{
    if (!creature || !bot)
        return false;
    for (Unit* attacker : creature->getAttackers())
    {
        Player* player = attacker ? attacker->ToPlayer() : nullptr;
        if (!player || !player->IsAlive())
            continue;
        if (player->GetMapId() != bot->GetMapId())
            continue;
        PlayerbotAI* playerAI = GET_PLAYERBOT_AI(player);
        if (playerAI && playerAI->IsHeal(player))
            return true;
    }
    return false;
}

TrashCcRole const* TrashCcRoleForClass(uint8 playerClass)
{
    for (TrashCcRole const& role : kTrashCcRoles)
        if (role.casterClass == playerClass)
            return &role;

    return nullptr;
}

TrashCcRole const* TrashCcRoleForIcon(uint8 icon)
{
    for (TrashCcRole const& role : kTrashCcRoles)
        if (role.icon == icon)
            return &role;

    return nullptr;
}

bool TrashCcSpellFits(Player* caster, TrashCcRole const& role, Creature* creature)
{
    if (!caster || !creature)
        return false;

    // 第一关：生物类型。直接用法术自己的 TargetCreatureType 掩码判，不再手写清单——
    // 手写那版把妖术记成「没有生物类型限制」，实际它是 65（野兽+人形），对元素和亡灵都无效。
    if (role.targetTypeMask)
    {
        uint32 const type = creature->GetCreatureType();
        if (!type || type > 32 || !(role.targetTypeMask & (1u << (type - 1))))
            return false;
    }

    // 第二关：机制免疫。类型合法不代表控得住。艾卓-尼鲁布门厅的三个守望者
    // （creature_immunities -361）MechanicsMask = 0x26CB3F7F，含
    // POLYMORPH|BANISH|SHACKLE|SAPPED|STUN|FEAR|ROOT…，对全部控制免疫；
    // 同组的蛛魔小怪（-93）只免疫 FEAR|HORROR，束缚亡灵能落。不查这一关就会把唯一的控制
    // 分给那只永远控不住的：run439 实测三角分到 Watcher Narjil，牧师每 tick 都是
    // "target is immuned to spell"，整条控制链空转。
    PlayerbotAI* casterAI = GET_PLAYERBOT_AI(caster);
    uint32 const spellId =
        casterAI ? casterAI->GetAiObjectContext()->GetValue<uint32>("spell id", role.spell)->Get() : 0;
    if (!spellId)
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
    if (!spellInfo)
        return false;

    // 经 Unit* 调用：Creature 覆写了 IsImmunedToSpell(SpellInfo const*, Spell const*) 这个虚函数，
    // 会把基类那个取 Unit const* 施法者的重载名字隐藏掉。
    Unit* const target = creature;
    return !target->IsImmunedToSpell(spellInfo, static_cast<Unit const*>(caster));
}

bool TrashCcIncapacitated(Unit* unit, Player* bot)
{
    for (auto const& applied : unit->GetAppliedAuras())
    {
        AuraApplication const* application = applied.second;
        Aura* aura = application ? application->GetBase() : nullptr;
        SpellInfo const* auraInfo = aura ? aura->GetSpellInfo() : nullptr;
        if (!auraInfo)
            continue;

        // 只认友方施加的控制。怪自己身上的变形/潜行不是我们要护着的东西。
        Unit* caster = aura->GetCaster();
        if (!caster || !bot->IsFriendlyTo(caster))
            continue;

        for (uint8 effect = EFFECT_0; effect <= EFFECT_2; ++effect)
        {
            switch (auraInfo->Effects[effect].ApplyAuraName)
            {
                case SPELL_AURA_MOD_CONFUSE:          // 变形术、致盲
                case SPELL_AURA_MOD_FEAR:             // 恐惧类
                case SPELL_AURA_MOD_PACIFY_SILENCE:   // 妖术
                case SPELL_AURA_TRANSFORM:            // 变形术、妖术的变形部分
                    return true;
                case SPELL_AURA_MOD_STUN:
                    // 闷棍与束缚亡灵都是昏迷类光环，但制裁之锤/肾击也是昏迷——那些是输出手段，
                    // 不是控制链的一部分。所以只认这两个机制。
                    for (uint32 mechanic : { uint32(MECHANIC_SAPPED), uint32(MECHANIC_SHACKLE) })
                        if (auraInfo->Mechanic == mechanic || auraInfo->Effects[effect].Mechanic == mechanic)
                            return true;
                    break;
                default:
                    break;
            }
        }
    }

    return false;
}

Unit* TrashCcIconUnit(PlayerbotAI* botAI, uint8 icon)
{
    Player* bot = botAI->GetBot();
    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;

    ObjectGuid const guid = group->GetTargetIcon(icon);
    if (!guid || !guid.IsCreatureOrVehicle())
        return nullptr;

    Unit* unit = botAI->GetUnit(guid);
    if (!unit || !unit->IsAlive() || unit->IsFriendlyTo(bot))
        return nullptr;

    return unit;
}

bool TrashCcPullInProgress(PlayerbotAI* botAI)
{
    for (TrashCcRole const& role : kTrashCcRoles)
        if (TrashCcIconUnit(botAI, role.icon))
            return true;

    return false;
}

Player* TrashCcFindCaster(Player* bot, TrashCcRole const& role)
{
    if (!TrashCcRoleEnabled(bot, role))
        return nullptr;

    Group* group = bot->GetGroup();
    if (!group)
        return nullptr;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || !member->IsAlive() || member->getClass() != role.casterClass ||
            member->GetMapId() != bot->GetMapId() || bot->GetDistance(member) > kCasterPresenceRange)
            continue;

        PlayerbotAI* memberAI = GET_PLAYERBOT_AI(member);
        if (!memberAI || !memberAI->HasSpell(role.spell))
            continue;

        return member;
    }

    return nullptr;
}

bool TrashCcCasterReaches(Player* caster, TrashCcRole const& role, Unit* target)
{
    PlayerbotAI* casterAI = GET_PLAYERBOT_AI(caster);
    SpellInfo const* spell = casterAI ? sSpellMgr->GetSpellInfo(
        casterAI->GetAiObjectContext()->GetValue<uint32>("spell id", role.spell)->Get()) : nullptr;
    return spell && caster->GetDistance(target) <= spell->GetMaxRange(false, caster) &&
           caster->IsWithinLOSInMap(target);
}

std::vector<Creature*> TrashCcCollectPack(PlayerbotAI* botAI, Player* bot, Unit* pull)
{
    std::vector<Creature*> pack;
    if (!IsCcablePackMember(pull, bot))
        return pack;

    pack.push_back(pull->ToCreature());

    GuidVector const candidates = botAI->GetAiObjectContext()->GetValue<GuidVector>("possible targets")->Get();
    for (ObjectGuid const& guid : candidates)
    {
        Unit* unit = botAI->GetUnit(guid);
        if (!unit || unit == pull || !IsCcablePackMember(unit, bot) || unit->GetDistance(pull) > kTrashPackRadius)
            continue;

        // A neutral bystander can be attacked but will not assist the pull (Gundrak's pit vipers).
        if (!unit->IsInCombat() && unit->IsNeutralToAll() &&
            (!pull->ToCreature()->GetFormation() ||
             pull->ToCreature()->GetFormation() != unit->ToCreature()->GetFormation()))
            continue;

        pack.push_back(unit->ToCreature());
    }

    if (pack.size() < kTrashPackMinSize)
        pack.clear();

    std::sort(pack.begin(), pack.end(),
              [](Creature* a, Creature* b) { return a->GetGUID() < b->GetGUID(); });
    return pack;
}

Unit* TrashCcCastTarget(PlayerbotAI* botAI, Player* bot, TrashCcRole const& role)
{
    if (!TrashCcRoleEnabled(bot, role) || bot->getClass() != role.casterClass)
        return nullptr;

    // 名字解析失败（没学会/不在 spellmap）就别让触发器每 tick 空转。
    uint32 const spellId = botAI->GetAiObjectContext()->GetValue<uint32>("spell id", role.spell)->Get();
    if (!spellId)
        return nullptr;

    Unit* unit = TrashCcIconUnit(botAI, role.icon);
    if (!unit || !AttackersValue::IsValidTarget(unit, bot) || WaitForTankPull(botAI, unit, role.icon))
        return nullptr;

    // 图标可能是上一场留下的或别处设的：真要施法前再确认这只控得住，别每 tick 空转。
    if (Creature* creature = unit->ToCreature())
        if (!TrashCcSpellFits(bot, role, creature))
            return nullptr;

    // 已经控住就不重复上（run390 实测这条判据让妖术每场只放 1 次、不重复）。
    if (TrashCcIncapacitated(unit, bot))
        return nullptr;

    // The next tick of a dot or of the Consecration it stands in would wake it: none of 99 Shackles cast on such a mob
    // held for 5 s, 75% of those on a clean one did. Hex is not broken by any damage and is cast all the same.
    SpellInfo const* spell = sSpellMgr->GetSpellInfo(spellId);
    if (spell && (spell->AuraInterruptFlags & AURA_INTERRUPT_FLAG_TAKE_DAMAGE) &&
        unit->HasAuraType(SPELL_AURA_PERIODIC_DAMAGE))
        return nullptr;

    if (bot->IsInCombat())
    {
        // 闷棍只能在脱战、目标未进战斗时用；战斗中掉了就交给坦克。
        if (role.icon == TRASH_CC_ICON_CROSS)
            return nullptr;

        // 它已经是当前击杀目标：坦克把骷髅挪过来时控制图标会被顶掉，这里是兜底。
        AiObjectContext* context = botAI->GetAiObjectContext();
        if (context->GetValue<Unit*>("current target")->Get() == unit)
            return nullptr;

        if (Unit* tank = context->GetValue<Unit*>("main tank")->Get())
            if (tank->GetVictim() == unit)
                return nullptr;

        // 它是最后一只活着的怪：别再控，直接打。
        bool othersAlive = false;
        for (ObjectGuid const& guid : context->GetValue<GuidVector>("attackers")->Get())
        {
            Unit* other = botAI->GetUnit(guid);
            if (other && other != unit && other->IsAlive())
            {
                othersAlive = true;
                break;
            }
        }
        if (!othersAlive)
            return nullptr;
    }
    else if (role.icon == TRASH_CC_ICON_CROSS)
    {
        if (unit->IsInCombat())
            return nullptr;
    }
    else
    {
        // 顺序是真人打法的顺序：**闷棍先**（不进战斗），羊/妖术后。羊一落地这组就会进战斗
        // （run403：变形术命中的同一秒 pack_engaged，其它怪冲上来），之后闷棍就不可能了。
        // 盗贼要潜行走过去，给它最多 kSapLeadMs；超时或它已进战斗就不再等。
        // 12 秒一到羊就放，整组进战斗，走到一半的闷棍作废：起步了却没放出的闷棍里 13 次有 7 次、此前 30 次有 18 次
        // 是这样断掉的（heroic-unified-2026-12-16）。盗贼还潜行着、在目标附近时多等到 18 秒。
        if (Unit* sapTarget = TrashCcIconUnit(botAI, TRASH_CC_ICON_CROSS))
            if (!TrashCcIncapacitated(sapTarget, bot) && !sapTarget->IsInCombat())
            {
                uint32 const age = TrashCcIconAgeMs(botAI, TRASH_CC_ICON_CROSS);
                // Under way: the rogue the cross belongs to is in stealth near its target.
                TrashCcRole const* sapRole = TrashCcRoleForIcon(TRASH_CC_ICON_CROSS);
                Player* rogue = sapRole ? TrashCcFindCaster(bot, *sapRole) : nullptr;
                bool const underWay = rogue && rogue->HasStealthAura() &&
                                      rogue->GetDistance(sapTarget) < kSapUnderWayRange;
                if (age < kSapLeadMs || (age < kSapLeadUnderWayMs && underWay))
                    return nullptr;
            }
    }

    return unit;
}

uint32 TrashCcIconAgeMs(PlayerbotAI* botAI, uint8 icon)
{
    // 每个 bot 各记一份「这个图标当前指向的目标是什么时候第一次看到的」。
    // 同一 spawn 的怪在每个实例里 GUID 相同，所以按 (bot, icon) 记目标 + 首见时刻，目标一换就重置。
    // 同一 spawn 在每个实例里 GUID 相同（run405：上一场的十字目标 GUID 与这一场一样，年龄直接
    // 算成了上一场的），所以还要连实例 id 一起记。
    struct Seen { ObjectGuid target; uint32 instance; uint32 firstSeen; };
    static std::map<std::pair<ObjectGuid, uint8>, Seen> seen;

    Player* bot = botAI->GetBot();
    Group* group = bot->GetGroup();
    ObjectGuid const target = group ? group->GetTargetIcon(icon) : ObjectGuid::Empty;
    uint32 const instance = bot->GetInstanceId();
    uint32 const now = getMSTime();

    Seen& entry = seen[{bot->GetGUID(), icon}];
    if (entry.target != target || entry.instance != instance || getMSTimeDiff(entry.firstSeen, now) > 120000)
    {
        entry.target = target;
        entry.instance = instance;
        entry.firstSeen = now;
    }

    return target ? getMSTimeDiff(entry.firstSeen, now) : 0;
}

// Something that hits and cannot be fought is not a fight: a Collapsing Icicle that fell on the tank put it in combat
// between two packs, the kill order set the skull on the next pack and the priest went to help kill it, alone (Pit of
// Saron tunnel, r79 lfull793 realm 7). A boss out of reach for a phase still is one.
static bool InFight(Player* member)
{
    if (!member->IsInCombat())
        return false;
    auto const& refs = member->GetCombatManager().GetPvECombatRefs();
    return refs.empty() || member->GetCombatManager().HasPvPCombat() || std::any_of(refs.begin(), refs.end(), [member](auto const& ref)
    {
        Creature* other = ref.second->GetOther(member)->ToCreature();
        return !other || other->IsDungeonBoss() || !other->HasUnitFlag(UNIT_FLAG_NOT_SELECTABLE) ||
               !other->HasUnitFlag(UNIT_FLAG_DISABLE_MOVE);
    });
}

bool TrashCcGroupInCombat(Player* bot)
{
    if (InFight(bot))
        return true;
    Group* group = bot->GetGroup();
    if (!group)
        return false;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (member && member != bot && member->IsAlive() && member->IsInMap(bot) &&
            bot->GetDistance(member) < 100.0f && InFight(member))
            return true;
    }
    return false;
}

bool TrashCcMarkNeeded(PlayerbotAI* botAI, Player* bot)
{
    if (!PlayerbotAI::IsTank(bot) || !bot->GetGroup())
        return false;

    // The group's fight, not the tank's: a polymorphed Strategist whose threat sat on the mage kept the mage and
    // priest in combat for minutes after the tank had dropped out - the tank kept the pre-pull marks, the mage kept
    // re-sheeping it, and no one ever killed it (normal Utgarde Keep, runs 1902 and 1904).
    if (TrashCcGroupInCombat(bot))
    {
        // 战斗中：控制链拉怪进行中、骷髅目标已死/失效 → 该挪骷髅了。
        return TrashCcPullInProgress(botAI) && !TrashCcIconUnit(botAI, TRASH_CC_ICON_SKULL);
    }

    // 开怪前：编排层把本次拉怪目标钉在 "pull target" 上作为「准备开这组」的信号。
    // 没有信号就不打标记——boss 房间准备点周围也可能看得见一组小怪，别乱标。
    Unit* pull = botAI->GetUnit(botAI->GetAiObjectContext()->GetValue<ObjectGuid>("pull target")->Get());
    if (!pull)
        return false;

    std::vector<Creature*> const pack = TrashCcCollectPack(botAI, bot, pull);
    if (pack.empty())
        return false;

    auto inPack = [&](Unit* unit) { return unit && std::find(pack.begin(), pack.end(), unit->ToCreature()) != pack.end(); };

    if (!inPack(TrashCcIconUnit(botAI, TRASH_CC_ICON_SKULL)))
        return true;

    // 最多控 pack.size()-1 只，至少留一只给坦克；控制职业比可控的怪多时不算「没配齐」。
    size_t assigned = 0;
    size_t casters = 0;
    for (TrashCcRole const& role : kTrashCcRoles)
    {
        Player* const caster = TrashCcFindCaster(bot, role);
        if (!caster)
            continue;

        // 控制职业在场，但它的控制对这一组没有任何一只落得下去（整组亡灵时的变形/妖术/闷棍、
        // 或整组机制免疫）就不该算进「分工」——否则 assigned 永远追不上 casters，
        // 坦克会每个 tick 重标、永不开怪。
        if (std::none_of(pack.begin(), pack.end(),
                [caster, &role](Creature* creature) { return TrashCcSpellFits(caster, role, creature); }))
            continue;

        ++casters;
        if (inPack(TrashCcIconUnit(botAI, role.icon)))
            ++assigned;
    }

    return assigned < std::min(casters, pack.size() - 1);
}
