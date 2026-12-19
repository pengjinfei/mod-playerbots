/*
 * This file is part of the mod-playerbots module for AzerothCore. See AUTHORS file for Copyright
 * information; released under GNU GPL v2 license, redistribute/modify under version 2 of the License,
 * or (at your option) any later version.
 */

#include "UPActions.h"
#include "EncounterHelpers.h"
#include "GameObject.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "Spell.h"
#include "Playerbots.h"
#include "ThreatHelpers.h"
#include "UPTriggers.h"

bool YmironBaneStopAttackAction::isUseful()
{
    Unit* boss = FindThreatTarget(bot, "king ymiron");
    if (!boss)
        return false;

    Spell* spell = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    return bot->GetVictim() == boss || AI_VALUE(Unit*, "current target") == boss ||
        (spell && spell->m_targets.GetUnitTarget() == boss);
}

bool YmironBaneStopAttackAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "king ymiron");
    if (!boss)
        return false;

    if (bot->GetVictim() == boss)
        bot->AttackStop();

    for (CurrentSpellTypes type : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL })
        if (Spell* spell = bot->GetCurrentSpell(type))
            if (spell->m_targets.GetUnitTarget() == boss)
                bot->InterruptSpell(type);

    if (AI_VALUE(Unit*, "current target") == boss)
    {
        context->GetValue<Unit*>("current target")->Set(nullptr);
        bot->SetTarget(ObjectGuid::Empty);
    }
    return true;
}

bool YmironBaneStepOutAction::Execute(Event /*event*/)
{
    float clear = 0.0f;
    Unit* boss = StepOutBoss(botAI, bot, clear);
    if (!boss)
        return false;

    // Straight out from the boss first, then turning off that line, to 2 yd past the edge of what it does.
    float const out = boss->GetAngle(bot);
    std::string refused;
    for (float turn : { 0.0f, 0.785f, -0.785f, 1.571f, -1.571f })
    {
        float const x = boss->GetPositionX() + (clear + 2.0f) * std::cos(out + turn);
        float const y = boss->GetPositionY() + (clear + 2.0f) * std::sin(out + turn);
        float stepX, stepY, stepZ;
        if (!EncounterHelpers::CanTakeStepTowards(bot, x, y, 2.0f * clear + 4.0f, stepX, stepY, stepZ))
        {
            refused += " step";
            continue;
        }
        // Not a step that gains nothing: cornered, it would be taken every tick, in place of the healer's heals.
        if (boss->GetExactDist2d(stepX, stepY) < bot->GetExactDist2d(boss) + 1.0f)
        {
            refused += " gain";
            continue;
        }
        // Nor out of the room: where the boss cannot be seen from, the healer cannot see the member either.
        if (!boss->IsWithinLOS(stepX, stepY, stepZ + bot->GetCollisionHeight()))
        {
            refused += " sight";
            continue;
        }
        if (MoveTo(bot->GetMapId(), stepX, stepY, stepZ, false, false, false, true, MovementPriority::MOVEMENT_FORCED))
            return true;
        // Which of MoveTo's first three refusals, in its order; "move" is what comes after them (floor, path).
        refused += !IsMovingAllowed()                                         ? " blocked"
                   : IsDuplicateMove(stepX, stepY, stepZ)                     ? " duplicate"
                   : IsWaitingForLastMove(MovementPriority::MOVEMENT_FORCED) ? " pending"
                                                                             : " move";
    }
    // Diagnostic: with Bane up Ymiron walked to a spirit boat past the priest and the shaman, and this failed for 6 s
    // before it moved them (q10 realm 5, 1528-1534 s).
    LOG_DEBUG("playerbots", "up-step-out bot={} boss={} dist={:.1f} clear={:.1f} refused:{}", bot->GetName(),
              boss->GetName(), bot->GetExactDist2d(boss), clear, refused);
    return false;
}

bool AvoidFreezingCloudAction::Execute(Event /*event*/)
{
    // Only a trigger with a cloud on it hurts (60020: 3 yd persistent area). Stepping away from the nearest trigger
    // whatever it held pushed bots off a clean trigger of one row into the cloud of the other (12-11 b4 realm8: a
    // rogue hit 7 times in 10 s swinging between y -511.7 and -516).
    std::vector<Unit*> const clouds = SkadiFreezingClouds(bot, SKADI_CLOUD_SEARCH_RANGE);

    constexpr float safe = 5.0f;
    auto clear = [&clouds](float x, float y)
    {
        for (Unit* cloud : clouds)
            if (cloud->GetExactDist2d(x, y) < safe)
                return false;
        return true;
    };
    if (clear(bot->GetPositionX(), bot->GetPositionY()))
        return false;

    Unit* nearest = nullptr;
    for (Unit* cloud : clouds)
        if (!nearest || bot->GetExactDist2d(cloud) < bot->GetExactDist2d(nearest))
            nearest = cloud;

    // Straight away from the nearest cloud first, then turning further off it, to a spot clear of every cloud.
    float const away = nearest->GetAngle(bot);
    for (float turn : { 0.0f, 0.785f, -0.785f, 1.571f, -1.571f, 2.356f, -2.356f, 3.142f })
    {
        float const x = nearest->GetPositionX() + (safe + 1.0f) * std::cos(away + turn);
        float const y = nearest->GetPositionY() + (safe + 1.0f) * std::sin(away + turn);
        float stepX, stepY, stepZ;
        if (!clear(x, y) || !EncounterHelpers::CanTakeStepTowards(bot, x, y, 2.0f * safe + 2.0f, stepX, stepY, stepZ))
            continue;
        return MoveTo(bot->GetMapId(), stepX, stepY, stepZ, false, false, false, true,
                      MovementPriority::MOVEMENT_FORCED);
    }
    return false;
}

bool AvoidSkadiWhirlwindAction::Execute(Event /*event*/)
{
    Unit* boss = FindThreatTarget(bot, "skadi the ruthless");
    if (!boss) { return false; }

    float distance = bot->GetExactDist2d(boss->GetPosition());
    float radius = 5.0f;
    float distanceExtra = 2.0f;

    // Not the tank: it takes the whirlwind and keeps Skadi where he is. Stepping away it dragged him off the group,
    // and one step at the launchers took it over the edge of the platform to the ramp below, where it fell through
    // to z -192 (my-mac run 100218).
        if (PlayerbotAI::IsTank(bot))
        return false;

    if (distance >= radius + distanceExtra)
        return false;
    if (MoveAway(boss, radius + distanceExtra - distance))
        return true;

    // No step straight back when he is fought at the launchers, with the platform's edge behind the bot: the mage
    // stood there through six ticks of it (heroic-unified lf7 realm 5, dead). Round him then, the nearest spot first.
    float const bearing = boss->GetAngle(bot);
    for (float delta = M_PI / 4; delta <= M_PI; delta += M_PI / 4)
        for (float const angle : { bearing + delta, bearing - delta })
            if (MoveTo(bot->GetMapId(), boss->GetPositionX() + cos(angle) * (radius + distanceExtra + 1.0f),
                       boss->GetPositionY() + sin(angle) * (radius + distanceExtra + 1.0f), bot->GetPositionZ(), false,
                       false, false, false, MovementPriority::MOVEMENT_FORCED))
                return true;

    // Why every move was refused: the mage's were for 22 s and the batch could not say which check did it.
    LastMovement& last = AI_VALUE(LastMovement&, "last movement");
    LOG_DEBUG("playerbots",
              "skadi-whirlwind bot={} no way out at {:.1f},{:.1f},{:.1f} dist={:.1f} can_move={} moving={} casting={} "
              "last={} priority={} pending_ms={}",
              bot->GetName(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), distance,
              botAI->CanMove(), bot->isMoving(), bot->IsNonMeleeSpellCast(false), last.issuer, uint32(last.priority),
              int64(last.lastdelayTime) + int64(last.msTime) - int64(getMSTime()));
    return false;
}

bool SkadiTankPullNextAction::Execute(Event /*event*/)
{
    Unit* add = SkadiNextGauntletAdd(bot);
    if (!add || AI_VALUE(Unit*, "current target") == add)
        return false;

    if (!sPlayerbotAIConfig.LogInGroupOnly)
        LOG_DEBUG("playerbots", "skadi-pull bot={} add={} dist={:.1f} x={:.1f}", bot->GetName(), add->GetEntry(),
                  bot->GetExactDist2d(add), add->GetPositionX());
    // A pack: Avenger's Shield hits three of it from range, so they come to the tank, not past it.
    if (SkadiGauntletAddsNear(add, bot, 8.0f) >= 2 && botAI->CanCastSpell("avenger's shield", add))
        botAI->CastSpell("avenger's shield", add);
    return Attack(add);
}

bool SkadiTankLandedAction::Execute(Event /*event*/)
{
    Unit* skadi = SkadiOnGround(bot);
    if (!skadi)
        return false;
    if (!sPlayerbotAIConfig.LogInGroupOnly)
        LOG_DEBUG("playerbots", "skadi-landed bot={} dist={:.1f} skadi_victim={}", bot->GetName(),
                  bot->GetExactDist2d(skadi), skadi->GetVictim() ? skadi->GetVictim()->GetName() : "-");
    // Taunted from range when he is on someone else: he landed 31 yd off the tank and whirlwinded the mage to death
    // before it got there (my-mac run 100221).
    if (skadi->GetVictim() != bot)
        for (char const* taunt : { "hand of reckoning", "taunt", "dark command", "growl" })
            if (botAI->CanCastSpell(taunt, skadi) && botAI->CastSpell(taunt, skadi))
                break;
    return Attack(skadi);
}

bool SkadiBreathSideAction::Execute(Event /*event*/)
{
    float const safeY = SkadiBreathSafeY(bot);
    if (!safeY)
        return false;

    if (!sPlayerbotAIConfig.LogInGroupOnly)
    {
        Creature* grauf = bot->FindNearestCreature(NPC_GRAUF, 250.0f, true);
        LOG_DEBUG("playerbots", "skadi-breath bot={} y={:.1f} -> {:.1f} early={}", bot->GetName(), bot->GetPositionY(),
                  safeY, grauf && !grauf->HasAura(SPELL_FREEZING_CLOUD_BREATH_LEFT) &&
                             !grauf->HasAura(SPELL_FREEZING_CLOUD_BREATH_RIGHT));
    }
    // FORCED like the other avoidance moves: a COMBAT move is refused until the last one has run its time.
    return MoveTo(bot->GetMapId(), bot->GetPositionX(), safeY, bot->GetPositionZ(), false, false, false, true,
                  MovementPriority::MOVEMENT_FORCED);
}

bool SvalaChannelerStopAction::Execute(Event /*event*/)
{
    Unit* channeler = SvalaChannelerAimedAt(bot, botAI);
    if (!channeler)
        return false;
    if (bot->GetVictim() == channeler)
        bot->AttackStop();
    for (CurrentSpellTypes type : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL })
        if (Spell* spell = bot->GetCurrentSpell(type))
            if (spell->m_targets.GetUnitTarget() == channeler)
                bot->InterruptSpell(type);
    if (AI_VALUE(Unit*, "current target") == channeler)
    {
        context->GetValue<Unit*>("current target")->Set(nullptr);
        bot->SetTarget(ObjectGuid::Empty);
    }
    return true;
}

bool SvalaRitualHealSpotAction::Execute(Event /*event*/)
{
    return MoveTo(bot->GetMapId(), SVALA_HEAL_SPOT_X, SVALA_HEAL_SPOT_Y, SVALA_HEAL_SPOT_Z, false, false, false, true,
                  MovementPriority::MOVEMENT_COMBAT);
}

bool SkadiHoldBackAction::Execute(Event /*event*/)
{
    // Only spends the tick when there is a move to stop; standing still, heals and attacks go on as usual.
    if (!bot->isMoving())
        return false;
    bot->StopMoving();
    bot->GetMotionMaster()->Clear();
    return true;
}

bool SkadiHarpoonPickupAction::Execute(Event /*event*/)
{
    GameObject* harpoon = bot->FindNearestGameObject(GO_HARPOON, 60.0f);
    if (!harpoon || !harpoon->isSpawned())
        return false;

    if (bot->GetDistance(harpoon) > INTERACTION_DISTANCE - 1.0f)
        return MoveTo(bot->GetMapId(), harpoon->GetPositionX(), harpoon->GetPositionY(), harpoon->GetPositionZ());

    // Same path as a client click (the GO is a goober with no lock): it casts Create Harpoon on the user.
    WorldPacket usePacket(CMSG_GAMEOBJ_USE);
    usePacket << harpoon->GetGUID();
    bot->GetSession()->HandleGameObjectUseOpcode(usePacket);
    return true;
}

bool SkadiHarpoonLaunchAction::Execute(Event /*event*/)
{
    Item* item = bot->GetItemByEntry(ITEM_HARPOON);
    Creature* grauf = bot->FindNearestCreature(NPC_GRAUF, 250.0f, true);
    if (!item || !grauf)
        return false;

    GameObject* launcher = SkadiNearestLauncher(bot);
    if (!launcher || SkadiCarrierWaitsForTank(bot))
        return false;

    if (bot->GetDistance(launcher) > INTERACTION_DISTANCE - 1.0f)
        return MoveTo(bot->GetMapId(), launcher->GetPositionX(), launcher->GetPositionY(), launcher->GetPositionZ());

    // The launcher fires a 60 yd cone that only reaches Grauf at his hover point; wait for him there.
    if (grauf->GetExactDist2d(GRAUF_HOVER_POSITION) > 15.0f || bot->IsNonMeleeSpellCast(false))
    {
        if (!sPlayerbotAIConfig.LogInGroupOnly)
            LOG_DEBUG("playerbots", "skadi-harpoon bot={} waiting grauf=({:.1f},{:.1f},{:.1f}) hoverDist={:.1f}",
                      bot->GetName(), grauf->GetPositionX(), grauf->GetPositionY(), grauf->GetPositionZ(),
                      grauf->GetExactDist2d(GRAUF_HOVER_POSITION));
        return false;
    }

    uint32 spellId = 0;
    for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
        if (item->GetTemplate()->Spells[i].SpellId > 0)
            spellId = item->GetTemplate()->Spells[i].SpellId;
    if (!spellId)
        return false;

    // Use the item on the launcher the way the client does (CMSG_USE_ITEM with a gameobject target), so the
    // launcher's lock checks the harpoon.
    WorldPacket packet(CMSG_USE_ITEM);
    packet << item->GetBagSlot() << item->GetSlot() << uint8(1) << spellId << item->GetGUID() << uint32(0)
           << uint8(0) << uint32(TARGET_FLAG_GAMEOBJECT);
    packet << launcher->GetGUID().WriteAsPacked();
    bot->GetSession()->HandleUseItemOpcode(packet);
    if (!sPlayerbotAIConfig.LogInGroupOnly)
        LOG_DEBUG("playerbots", "skadi-harpoon bot={} used launcher={} spell={} stillHasItem={}", bot->GetName(),
                  launcher->GetEntry(), spellId, bot->HasItemCount(ITEM_HARPOON, 1));
    return true;
}

bool WolfFixateStunAction::isUseful()
{
    Unit* wolf = nullptr;
    return WolfFixatedCloth(bot, wolf) && botAI->CanCastSpell("hammer of justice", wolf);
}

bool WolfFixateStunAction::Execute(Event /*event*/)
{
    Unit* wolf = nullptr;
    return WolfFixatedCloth(bot, wolf) && botAI->CastSpell("hammer of justice", wolf);
}

bool WolfFixateProtectAction::isUseful()
{
    Unit* wolf = nullptr;
    Player* member = WolfFixatedCloth(bot, wolf);
    if (!member || member->getClass() != CLASS_PRIEST)
        return false;
    // At the start of a fixate only: after a stun that held the wolf for six of the ten seconds, five minutes of
    // cooldown went for the last four (17 Hands and 19 stuns on 31 fixates, heroic-unified-2026-12-16 fix7).
    Aura* fixate = member->GetAura(SPELL_WOLF_FIXATE);
    return fixate && fixate->GetMaxDuration() - fixate->GetDuration() <= WOLF_FIXATE_ANSWER_WINDOW_MS &&
           botAI->CanCastSpell("hand of protection", member);
}

bool WolfFixateProtectAction::Execute(Event /*event*/)
{
    Unit* wolf = nullptr;
    Player* member = WolfFixatedCloth(bot, wolf);
    return member && botAI->CastSpell("hand of protection", member);
}
