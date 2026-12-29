/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "UKActions.h"
#include "Creature.h"
#include "Log.h"
#include "Map.h"
#include "Playerbots.h"

#include <algorithm>
#include <cmath>
#include <list>
#include "ThreatHelpers.h"
#include "UKTriggers.h"

// Damage dealers only. The tank gathers the skeletons that are loose ("tank assist"): sent to the tomb each time as well,
// it switched between the two for 118 ticks in four runs and did next to nothing to the tomb, which lasts 0-4 s
// (heroic-unified-2026-12-16 round 98).
bool AttackFrostTombAction::isUseful() { return !PlayerbotAI::IsHeal(bot) && !PlayerbotAI::IsTank(bot); }
bool AttackFrostTombAction::Execute(Event /*event*/)
{
    Unit* frostTomb = nullptr;
    GuidVector targets = AI_VALUE(GuidVector, "possible targets no los");

    for (auto& target : targets)
    {
        Unit* unit = botAI->GetUnit(target);
        if (unit && unit->GetEntry() == NPC_FROST_TOMB)
        {
            frostTomb = unit;
            break;
        }
    }
    if (!frostTomb || AI_VALUE(Unit*, "current target") == frostTomb)
    {
        return false;
    }
    return Attack(frostTomb);
}

bool AttackDalronnAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "dalronn the controller");
    if (!boss) { return false; }

    if (AI_VALUE(Unit*, "current target") == boss)
    {
        return false;
    }
    return Attack(boss);
}

bool IngvarDodgeSmashAction::isUseful()
{
    constexpr float kIngvarSmashConeRadians = 1.04719755f;
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss)
        return false;

    // `behind` was the wrong criterion. `WorldObjectSpellConeTargetCheck` selects on
    // `IsWithinBoundaryRadius(target) || isInFront(target, coneAngle)`, and the boundary
    // radius (2.0 yd for a player) skips the angle check entirely, so a tank standing in
    // contact behind Ingvar is still picked by effect 0. Ask the two real conditions.
    float const distance = bot->GetExactDist2d(boss);
    bool const insideBypass = distance < kIngvarMeleeClearance;
    bool const insideCone = distance <= kIngvarSmashConeRadius && boss->HasInArc(kIngvarSmashConeRadians, bot);
    return insideBypass || insideCone;
}
bool IngvarDodgeSmashAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss) { return false; }

    // The script roots Ingvar for 3.75 s and disables its rotation for the whole 3 s cast,
    // and the raid-wide stun only lands on resolution, so the rear arc at the melee
    // stand-off satisfies both selection conditions and stays inside the 5.0 yd melee
    // range. The previous implementation walked through the boss to exactly 2.0 yd past
    // its centre, which is the boundary radius itself and left no margin at all.
    // Forced priority: this is a telegraphed lethal hit with a bounded window.
    return MoveBehind(boss, MovementPriority::MOVEMENT_FORCED);
}

bool IngvarGetBehindAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss || AI_VALUE(Unit*, "current target") != boss)
        return false;

    return MoveBehind(boss, MovementPriority::MOVEMENT_COMBAT);
}

bool IngvarGetBehindAction::MoveBehind(Unit* boss, MovementPriority priority)
{
    // Effect 0 of Smash / Dark Smash is a 10 yd cone. Melee has to stay in contact and
    // therefore has to answer it by angle, from the rear arc. A member that does not
    // need contact answers it by range instead: leaving the 10 yd radius on its current
    // bearing is the shorter move and is safe at any angle, so ranged bots and healers
    // are no longer walked into the arc behind the boss.
    bool const tank = botAI->IsTank(bot);
    bool const keepsRange = !tank && (botAI->IsRanged(bot) || botAI->IsHeal(bot));
    // 近战落点改为 3.5 码：在 2.0 码 boundary 旁路之外、5.0 码近战射程之内。原来的
    // 7.0 码在射程之外，必然被 `reach melee` 再拉回来，这段往返正是近战反复越过
    // 旁路半径的来源。
    float const desiredRange = keepsRange ? kIngvarRangedClearance : kIngvarMeleeStandoff;
    if (keepsRange && bot->GetExactDist2d(boss) >= desiredRange)
        return false;

    float const distance = std::max(0.0f, desiredRange - boss->GetCombatReach());
    float const angle = keepsRange ? boss->GetAngle(bot)
                                   : Position::NormalizeOrientation(boss->GetOrientation() + M_PI);
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    // Ranged: straight out on its bearing first; a wall behind clips that point back onto the bot (b5 realm 3: the
    // priest stood at 9.7 yd, destination = its own spot, 152 such refusals in b5, Dark Smash 33k). Then turn the
    // bearing either way until a point clears the cone radius.
    // At the platform edge a clipped rear point can leave melee standing in the cone.
    bool const meleeDps = !tank && !keepsRange;
    bool const lockedSmash =
        meleeDps && priority == MovementPriority::MOVEMENT_FORCED && boss->HasUnitState(UNIT_STATE_ROOT) &&
        (boss->FindCurrentSpellBySpellId(SPELL_SMASH) || boss->FindCurrentSpellBySpellId(SPELL_DARK_SMASH));
    std::list<Creature*> axes;
    if (meleeDps)
        boss->GetCreatureListWithEntryInGrid(axes, NPC_THROW, bot->GetMeleeRange(boss) + kIngvarShadowAxeRadius);
    static constexpr float kTurns[] = {0.0f, 0.5236f, -0.5236f, 1.0472f, -1.0472f, 1.5708f, -1.5708f, 2.0944f, -2.0944f};
    bool found = false;
    for (float const turn : kTurns)
    {
        if (tank && turn != 0.0f)
            break;
        float const tryAngle = Position::NormalizeOrientation(angle + turn);
        boss->GetNearPoint(bot, x, y, z, 0.0f, distance, tryAngle);
        if (!bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                             bot->GetPositionZ(), x, y, z))
            continue;
        if (keepsRange && boss->GetExactDist2d(x, y) <= kIngvarSmashConeRadius + 0.5f)
            continue;
        if (meleeDps)
        {
            Position const spot(x, y, z);
            // If the rear is blocked during a locked cast, a sidestep outside the cone is enough.
            float const forbiddenArc = lockedSmash && std::fabs(turn) >= float(M_PI_2) ? float(M_PI / 3) : float(M_PI);
            if (std::fabs(z - bot->GetPositionZ()) > 4.0f || boss->GetExactDist2d(&spot) < kIngvarMeleeClearance ||
                boss->GetExactDist(&spot) > bot->GetMeleeRange(boss) || boss->HasInArc(forbiddenArc, &spot))
                continue;
            if (std::any_of(axes.begin(), axes.end(), [&](Creature const* axe)
                            { return axe && axe->IsAlive() && axe->GetExactDist2d(&spot) <= kIngvarShadowAxeRadius; }))
                continue;
        }
        found = true;
        break;
    }
    if (!found)
        return false;

    // The outward variant heads towards the open edges of the Keep platform. Ground and
    // collision already ran; refuse anything that also changes level.
    if (std::fabs(z - bot->GetPositionZ()) > 4.0f)
        return false;

    return MoveTo(bot->GetMapId(), x, y, z, false, false, false, true, priority, true);
}

bool IngvarEvadeDarkSmashAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss)
        return false;

    // This P2 front-cone response is deliberately independent of the bot's
    // attack target: healers and targetless members can still be in danger.
    return MoveBehind(boss, MovementPriority::MOVEMENT_FORCED);
}

bool IngvarEvadeDarkSmashAction::isUseful()
{
    constexpr float kIngvarDarkSmashConeRadians = 1.04719755f;
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    // HasInArc has no range term; effect 0 stops at 10 yd, so a member already outside
    // that radius must not be moved by this response.
    return boss && !botAI->IsTank(bot) && boss->GetDisplayId() == INGVAR_UNDEAD_DISPLAY_ID &&
        boss->HasUnitState(UNIT_STATE_ROOT) && boss->HasInArc(kIngvarDarkSmashConeRadians, bot) &&
        bot->GetExactDist2d(boss) <= kIngvarSmashConeRadius;
}

bool IngvarEvadeDarkSmashAction::isPossible()
{
    // Do not use CanMove as a gate here: MoveTo refuses temporary control states itself.
    return bot->IsAlive() && bot->IsInWorld();
}

bool IngvarClearContactAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss || botAI->IsTank(bot) || bot->GetExactDist2d(boss) >= kIngvarMeleeClearance)
        return false;

    return MoveBehind(boss, MovementPriority::MOVEMENT_FORCED);
}

bool IngvarClearContactAction::isUseful()
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    return boss && !botAI->IsTank(bot) && bot->GetExactDist2d(boss) < kIngvarMeleeClearance;
}

bool IngvarKeepRangeAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss)
        return false;

    return MoveBehind(boss, MovementPriority::MOVEMENT_COMBAT);
}

bool IngvarKeepRangeAction::isUseful()
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    return boss && !botAI->IsTank(bot) && (botAI->IsRanged(bot) || botAI->IsHeal(bot)) &&
        bot->IsInCombat() && boss->IsInCombat() && bot->GetExactDist2d(boss) < kIngvarRangedClearance;
}

namespace
{
// 点到线段的 2D 距离。散开只校验落点是不够的：bot 走的是直线，途中可以贴到 boss。
float SegmentDistance2d(float ax, float ay, float bx, float by, float px, float py)
{
    float const dx = bx - ax;
    float const dy = by - ay;
    float const lengthSq = dx * dx + dy * dy;
    if (lengthSq <= 0.0f)
        return std::hypot(px - ax, py - ay);

    float t = ((px - ax) * dx + (py - ay) * dy) / lengthSq;
    t = std::clamp(t, 0.0f, 1.0f);
    return std::hypot(px - (ax + t * dx), py - (ay + t * dy));
}
}  // namespace

bool IngvarSpreadAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    Unit* crowd = FindIngvarCrowdingMember(botAI, bot);
    if (!boss || !crowd)
        return false;

    float const distance = bot->GetExactDist2d(crowd);
    // One step that clears the axe radius with a margin, rather than repeated nudges.
    float const step = std::max(3.0f, kIngvarSpreadRadius + 2.0f - distance);
    // 两名成员完全重叠时 `crowd->GetAngle(bot)` 是 `atan2(0, 0)`，恒为 0——散开方向
    // 退化成「正东」，与 boss 在哪无关。run317/seq4 的治疗正是这样：与法师重叠
    // （日志 `distance=0.00 step=10.00`）后朝正东走，而 boss 就在正东。重叠时改用
    // 「背离 boss」作为基准方向，这个方向任何时候都是安全的。
    constexpr float kDegenerateOverlap = 0.5f;
    float const angle = distance > kDegenerateOverlap ? crowd->GetAngle(bot) : boss->GetAngle(bot);
    // Away from the crowding member first. On a platform with open edges and four other
    // members that candidate can be invalid, so fan out through the same validation.
    static constexpr float kOffsets[] = { 0.0f, float(M_PI_4), -float(M_PI_4), float(M_PI_2), -float(M_PI_2) };

    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    bool selected = false;
    Unit* const losAnchor = FindIngvarLosAnchor(botAI, bot);
    for (float offset : kOffsets)
    {
        float const candidateAngle = angle + offset;
        float candidateX = bot->GetPositionX() + cos(candidateAngle) * step;
        float candidateY = bot->GetPositionY() + sin(candidateAngle) * step;
        float candidateZ = bot->GetMapWaterOrGroundLevel(candidateX, candidateY, bot->GetPositionZ());
        bool const validGround = candidateZ != INVALID_HEIGHT && candidateZ != -100000.0f &&
            candidateZ != -200000.0f && std::fabs(candidateZ - bot->GetPositionZ()) <= 4.0f;
        if (!validGround || !bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(),
                                                                            bot->GetPositionY(), bot->GetPositionZ(),
                                                                            candidateX, candidateY, candidateZ))
            continue;

        float const crowdDistance = crowd->GetExactDist2d(candidateX, candidateY);
        float const bossDistance = boss->GetExactDist2d(candidateX, candidateY);
        // Separation must actually improve, the candidate must stay outside the smash
        // cone, and it must not push the bot past its own working range: spreading is
        // not allowed to buy safety by dropping out of the fight. A bot already beyond
        // that range keeps its current distance as the ceiling instead of being pulled in.
        float const rangeCeiling = std::max(bot->GetExactDist2d(boss),
            (botAI->IsHeal(bot) ? sPlayerbotAIConfig.HealDistance : sPlayerbotAIConfig.SpellDistance) - 2.0f);
        if (crowdDistance <= distance || bossDistance < kIngvarRangedClearance || bossDistance > rangeCeiling)
            continue;

        // 落点合格不代表路上合格：提交的是 direct route，bot 走直线。run317/seq4 的
        // 治疗落点 boss 距离达标，却在途中贴到 boss 1.38 码——穿过了 2.0 码 boundary
        // 旁路（`IsWithinBoundaryRadius` 用纯 3D 中心距，角度判定被完全绕过），随后
        // 被磨到 1,670/16,500 并被 Dreadful Roar 收掉，是那一场唯一的团灭起点。
        // 散开是站位调整，不该让人在途中比出发时更靠近 boss。
        float const pathClearance = std::min(bot->GetExactDist2d(boss), kIngvarRangedClearance);
        if (SegmentDistance2d(bot->GetPositionX(), bot->GetPositionY(), candidateX, candidateY,
                              boss->GetPositionX(), boss->GetPositionY()) < pathClearance)
            continue;

        // 散开不得把自己挪进柱子影里。落点几何合法不等于还能"看见"主坦：
        // `PartyMemberValue::Check` / `PartyMemberToHeal::Check` 用 `IsWithinLOS` 过滤候选，
        // 看不见主坦时治疗的 `party member to heal`、法师的 `party member to dispel`
        // 都静默返回空——不治、不解，连"走过去"的动作也拿不到目标（run528/seq4）。
        if (!IngvarPointHasLosTo(bot, losAnchor, candidateX, candidateY, candidateZ))
            continue;

        x = candidateX;
        y = candidateY;
        z = candidateZ;
        selected = true;
        break;
    }

    // Standing formation, not an emergency: combat priority so the axe evade and the
    // front-cone response can still preempt it.
    return selected &&
        MoveTo(bot->GetMapId(), x, y, z, false, false, true, true, MovementPriority::MOVEMENT_COMBAT, true);
}

bool IngvarSpreadAction::isUseful()
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    return boss && !botAI->IsTank(bot) && bot->IsInCombat() && boss->IsInCombat() &&
        (botAI->IsRanged(bot) || botAI->IsHeal(bot)) && FindIngvarCrowdingMember(botAI, bot) != nullptr;
}

bool IngvarRegainLosAction::isUseful()
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    if (!boss || botAI->IsTank(bot) || (!botAI->IsRanged(bot) && !botAI->IsHeal(bot)))
        return false;
    if (!bot->IsInCombat() || !boss->IsInCombat())
        return false;

    Unit* anchor = FindIngvarLosAnchor(botAI, bot);
    return anchor && anchor != bot && !IngvarHasLosTo(bot, anchor);
}

bool IngvarRegainLosAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    Unit* anchor = FindIngvarLosAnchor(botAI, bot);
    if (!boss || !anchor)
        return false;

    // 侧移绕开遮挡，而不是朝主坦直线跑：主坦就站在 boss 身上，直线接近等于把治疗
    // 送进猛击锥。先试小半径的八个方向，再放大——取第一个"位移最小且能看见锚点"的点。
    static constexpr float kRadii[] = { 6.0f, 10.0f, 15.0f };
    static constexpr int kDirections = 8;

    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    bool selected = false;

    for (float radius : kRadii)
    {
        for (int direction = 0; direction != kDirections && !selected; ++direction)
        {
            float const angle = bot->GetOrientation() + direction * (2.0f * float(M_PI) / kDirections);
            float candidateX = bot->GetPositionX() + cos(angle) * radius;
            float candidateY = bot->GetPositionY() + sin(angle) * radius;
            float candidateZ = bot->GetMapWaterOrGroundLevel(candidateX, candidateY, bot->GetPositionZ());
            bool const validGround = candidateZ != INVALID_HEIGHT && candidateZ != -100000.0f &&
                candidateZ != -200000.0f && std::fabs(candidateZ - bot->GetPositionZ()) <= 4.0f;
            if (!validGround || !bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(),
                                                                                bot->GetPositionY(),
                                                                                bot->GetPositionZ(),
                                                                                candidateX, candidateY, candidateZ))
                continue;

            // 恢复视线不能以走进猛击锥为代价，路径同样不许比出发时更贴近 boss。
            float const bossDistance = boss->GetExactDist2d(candidateX, candidateY);
            float const pathClearance = std::min(bot->GetExactDist2d(boss), kIngvarRangedClearance);
            if (bossDistance < kIngvarRangedClearance ||
                SegmentDistance2d(bot->GetPositionX(), bot->GetPositionY(), candidateX, candidateY,
                                  boss->GetPositionX(), boss->GetPositionY()) < pathClearance)
                continue;

            if (!IngvarPointHasLosTo(bot, anchor, candidateX, candidateY, candidateZ))
                continue;

            x = candidateX;
            y = candidateY;
            z = candidateZ;
            selected = true;
        }
        if (selected)
            break;
    }

    return selected &&
        MoveTo(bot->GetMapId(), x, y, z, false, false, true, true, MovementPriority::MOVEMENT_COMBAT, true);
}

bool IngvarAvoidShadowAxeAction::Execute(Event /*event*/)
{
    constexpr float kIngvarBossClearance = 7.0f;
    Unit* boss = FindThreatTarget(bot, "ingvar the plunderer");
    std::list<Creature*> axes;
    bot->GetCreatureListWithEntryInGrid(axes, NPC_THROW, 20.0f);

    Creature* nearest = nullptr;
    for (Creature* axe : axes)
        if (axe && axe->IsAlive() && (!nearest || bot->GetExactDist2d(axe) < bot->GetExactDist2d(nearest)))
            nearest = axe;

    if (!nearest)
        return false;

    float const distance = bot->GetExactDist2d(nearest);
    // A thrown axe can cross the same bot's path more than once while travelling
    // out and back. Do not remember a GUID as "handled": that suppresses every
    // later evade from that still-dangerous axe. Unlike the generic MoveAway,
    // resolve a ground height before committing the combat movement: the Keep
    // platform has open edges where a horizontal-only candidate makes a bot fall.
    float const angle = nearest->GetAngle(bot);
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    int selectedDirection = -1;

    // Directly fleeing from the axe is preferred. On the uneven platform Detour
    // can validly raycast that vector back to the bot's own point, which is not a
    // movement at all. In that narrow case try either perpendicular point using
    // the exact same ground and collision validation; both still increase the
    // distance from a nearby axe and never bypass normal movement.
    for (int direction = 0; direction != 3 && selectedDirection == -1; ++direction)
    {
        float const candidateAngle = angle + (direction == 1 ? M_PI_2 : direction == 2 ? -M_PI_2 : 0.0f);
        float candidateX = bot->GetPositionX() + cos(candidateAngle) * 8.0f;
        float candidateY = bot->GetPositionY() + sin(candidateAngle) * 8.0f;
        float candidateZ = bot->GetMapWaterOrGroundLevel(candidateX, candidateY, bot->GetPositionZ());
        bool const validGround = candidateZ != INVALID_HEIGHT && candidateZ != -100000.0f && candidateZ != -200000.0f;
        bool const validCollision = validGround &&
            bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                            bot->GetPositionZ(), candidateX, candidateY, candidateZ);
        float const displacement = validCollision ? bot->GetExactDist(candidateX, candidateY, candidateZ) : 0.0f;

        float const axeDistanceAtCandidate = nearest->GetExactDist2d(candidateX, candidateY);
        float const bossDistanceAtCandidate = boss ? boss->GetExactDist2d(candidateX, candidateY) : kIngvarBossClearance;
        if (validCollision && displacement > 0.25f && axeDistanceAtCandidate > distance &&
            bossDistanceAtCandidate >= kIngvarBossClearance)
        {
            x = candidateX;
            y = candidateY;
            z = candidateZ;
            selectedDirection = direction;
        }
    }

    return selectedDirection != -1 &&
        // The axe is a short-lived lethal hazard. Combat-priority movement can be held behind
        // an earlier chase/positioning command while the axe reaches its random target; forced
        // priority is limited to this validated evade and may preempt that stale movement.
        MoveTo(bot->GetMapId(), x, y, z, false, false, true, true, MovementPriority::MOVEMENT_FORCED, true);
}

bool IngvarAvoidShadowAxeAction::isUseful()
{
    std::list<Creature*> axes;
    bot->GetCreatureListWithEntryInGrid(axes, NPC_THROW, 20.0f);

    Creature* nearest = nullptr;
    for (Creature* axe : axes)
        if (axe && axe->IsAlive() && (!nearest || bot->GetExactDist2d(axe) < bot->GetExactDist2d(nearest)))
            nearest = axe;

    return nearest && bot->GetExactDist2d(nearest) <= kIngvarShadowAxeActionRadius;
}

Unit* UkProtoDrakeRearFlankAction::GetTarget() { return UkEngagedProtoDrake(botAI, bot); }

bool UkProtoDrakeRearFlankAction::Execute(Event /*event*/)
{
    Unit* drake = GetTarget();
    if (!drake)
        return false;

    // Same radius as RearFlankAction (half the melee range, plus the Knock Away ring for ranged), but every candidate
    // and the walk to it must stay on this floor: the 1729 drake fights on a ledge, and a random flank point past its
    // edge dropped the shaman 60 yd (b11 realm 8, run aborted).
    float const radius = bot->GetMeleeRange(drake) * 0.5f +
                         (PlayerbotAI::IsMelee(bot) ? 0.0f
                                                    : kProtoDrakeKnockRadius + drake->GetCombatReach() + kProtoDrakeMargin -
                                                          bot->GetMeleeRange(drake) * 0.5f);
    auto onFloor = [this](float x, float y)
    {
        float const z = bot->GetMapWaterOrGroundLevel(x, y, bot->GetPositionZ());
        return z != INVALID_HEIGHT && z > -100000.0f && std::fabs(z - bot->GetPositionZ()) <= 4.0f;
    };

    float bestX = 0.0f, bestY = 0.0f, bestZ = 0.0f, bestDist = 0.0f;
    bool found = false;
    for (float const deg : { 90.0f, 105.0f, 120.0f, 135.0f, 150.0f })
        for (float const side : { 1.0f, -1.0f })
        {
            float const angle = drake->GetOrientation() + side * deg * float(M_PI) / 180.0f;
            float x = drake->GetPositionX() + radius * std::cos(angle);
            float y = drake->GetPositionY() + radius * std::sin(angle);
            float const dist = bot->GetExactDist2d(x, y);
            if (found && dist >= bestDist)
                continue;
            bool clear = onFloor(x, y);
            for (float f = 2.0f; clear && f < dist; f += 2.0f)
                clear = onFloor(bot->GetPositionX() + (x - bot->GetPositionX()) * f / dist,
                                bot->GetPositionY() + (y - bot->GetPositionY()) * f / dist);
            float z = bot->GetMapWaterOrGroundLevel(x, y, bot->GetPositionZ());
            float const wantX = x, wantY = y;
            if (!clear ||
                !bot->GetMap()->CheckCollisionAndGetValidCoords(bot, bot->GetPositionX(), bot->GetPositionY(),
                                                                bot->GetPositionZ(), x, y, z) ||
                std::hypot(x - wantX, y - wantY) > 1.0f)
                continue;
            found = true;
            bestX = x;
            bestY = y;
            bestZ = z;
            bestDist = dist;
        }

    LOG_DEBUG("playerbots", "uk proto-drake: {} rear flank dist={:.1f} front={} radius={:.1f} found={}", bot->GetName(),
              bot->GetExactDist2d(drake), drake->HasInArc(M_PI, bot), radius, found);
    if (!found)
        return false;
    return MoveTo(bot->GetMapId(), bestX, bestY, bestZ, false, false, false, true, MovementPriority::MOVEMENT_COMBAT);
}
