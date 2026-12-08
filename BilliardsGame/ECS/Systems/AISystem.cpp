#include "AISystem.h"
#include "RulesSystem.h"
#include "raymath.h"
#include <cmath>
#include <cstdlib>

namespace
{
    float RandomRange(float minVal, float maxVal)
    {
        float t = (float)(std::rand() % 10000) / 10000.0f;
        return minVal + t * (maxVal - minVal);
    }
}

void AISystem::Update(entt::registry& registry, JPH::PhysicsSystem* pSystem)
{
    auto& game = registry.ctx().get<GameStateResource>();
    if (game.isGamePaused || game.isGameEnded || game.disconnectedSlotIndex >= 0) return;
    if (game.currentGameState == GameplayState::MENU ||
        game.currentGameState == GameplayState::RESOLVING ||
        game.currentGameState == GameplayState::EVALUATING)
    {
        hasComputedPlan = false;
        stateTimer = 0.0f;
        return;
    }

    if (!registry.valid(game.activePlayer) || !registry.all_of<PlayerComponent>(game.activePlayer)) return;
    const auto& activePlayer = registry.get<PlayerComponent>(game.activePlayer);

    // Only run AI if the active player is an AI
    if (activePlayer.isHumanPlayer)
    {
        hasComputedPlan = false;
        stateTimer = 0.0f;
        return;
    }

    float dt = GetFrameTime();
    stateTimer += dt;

    if (game.currentGameState == GameplayState::FOUL)
    {
        HandleBallInHandAI(registry, pSystem, activePlayer.aiDifficulty);
    }
    else if (game.currentGameState == GameplayState::PLAYER_DECISION)
    {
        HandleDecisionAI(registry, activePlayer.aiDifficulty);
    }
    else if (game.currentGameState == GameplayState::AIMING || game.currentGameState == GameplayState::SHOOTING)
    {
        HandleAimAndShootAI(registry, pSystem, activePlayer.aiDifficulty, dt);
    }
}

void AISystem::HandleBallInHandAI(entt::registry& registry, JPH::PhysicsSystem* pSystem, AIDifficulty diff)
{
    auto& game = registry.ctx().get<GameStateResource>();
    if (stateTimer < 0.7f) return; // Brief pause so players see Ball-in-Hand state

    auto view = registry.view<BallComponent, PhysicsComponent, TransformComponent, RenderComponent>();
    entt::entity cueBall = entt::null;
    for (auto e : view)
    {
        if (view.get<BallComponent>(e).group == BallGroup::CUE) { cueBall = e; break; }
    }
    if (cueBall == entt::null) return;

    const auto& playerComp = registry.get<PlayerComponent>(game.activePlayer);
    BallGroup targetGroup = playerComp.playerGroup;
    if (!game.isTableOpen && RulesSystem::CountRemainingBallsForGroup(registry, targetGroup) == 0)
    {
        targetGroup = BallGroup::EIGHT;
    }

    float minX = game.restrictBallInHandToKitchen ? TableConstants::HEAD_STRING_X : -11.0f;
    Vector3 bestSpot = { TableConstants::HEAD_STRING_X + 1.0f, TableConstants::BALL_REST_Y, 0.0f };
    float bestScore = -1.0f;

    // Sample candidate grid spots to find a valid, high-probability shot position
    for (float x = minX; x <= 11.5f; x += 1.5f)
    {
        for (float z = -5.0f; z <= 5.0f; z += 1.5f)
        {
            Vector3 candidate = { x, TableConstants::BALL_REST_Y, z };
            if (!IsSpotFreeOfBalls(registry, candidate, cueBall)) continue;

            if (diff == AIDifficulty::EASY)
            {
                bestSpot = candidate;
                bestScore = 1.0f;
                break;
            }

            ShotCandidate plan = CalculateBestShot(registry, candidate, targetGroup, AIDifficulty::HARD);
            if (plan.valid && plan.score > bestScore)
            {
                bestScore = plan.score;
                bestSpot = candidate;
            }
        }
    }

    auto& phys = view.get<PhysicsComponent>(cueBall);
    auto& trans = view.get<TransformComponent>(cueBall);
    auto& render = view.get<RenderComponent>(cueBall);
    auto& bi = pSystem->GetBodyInterface();

    trans.position = bestSpot;
    render.isVisible = true;
    render.tint = WHITE;
    game.ballInHandPos = bestSpot;

    bi.SetObjectLayer(phys.bodyID, Layers::BALLS);
    bi.SetPositionAndRotation(phys.bodyID, JPH::Vec3(bestSpot.x, bestSpot.y, bestSpot.z), JPH::Quat::sIdentity(), JPH::EActivation::Activate);
    bi.SetLinearVelocity(phys.bodyID, JPH::Vec3::sZero());
    bi.SetAngularVelocity(phys.bodyID, JPH::Vec3::sZero());

    stateTimer = 0.0f;
    hasComputedPlan = false;
    RulesSystem::TransitionToPlayerTurnStart(registry, game);
}

void AISystem::HandleDecisionAI(entt::registry& registry, AIDifficulty diff)
{
    auto& game = registry.ctx().get<GameStateResource>();
    if (stateTimer < 0.6f) return;

    if (game.pendingDecision == PendingDecision::CHOOSE_GROUP)
    {
        int solidsLeft  = RulesSystem::CountRemainingBallsForGroup(registry, BallGroup::SOLID);
        int stripesLeft = RulesSystem::CountRemainingBallsForGroup(registry, BallGroup::STRIPE);
        BallGroup choice = (solidsLeft <= stripesLeft) ? BallGroup::SOLID : BallGroup::STRIPE;

        RulesSystem::AssignPlayerGroups(registry, game.activePlayer, choice);
        RulesSystem::TransitionToPlayerTurnStart(registry, game);
    }
    else if (game.pendingDecision == PendingDecision::CALL_POCKET)
    {
        Vector3 cuePos = { 0.0f, TableConstants::BALL_REST_Y, 0.0f };
        auto ballView = registry.view<BallComponent, TransformComponent>();
        for (auto e : ballView)
        {
            if (ballView.get<BallComponent>(e).group == BallGroup::CUE)
            {
                cuePos = ballView.get<TransformComponent>(e).position;
                break;
            }
        }

        ShotCandidate eightPlan = CalculateBestShot(registry, cuePos, BallGroup::EIGHT, diff);
        game.calledPocket = eightPlan.valid ? eightPlan.targetPocket : PocketLocation::NE;
        game.pendingDecision = PendingDecision::NONE;
        game.currentGameState = GameplayState::AIMING;
        RulesSystem::SetCueStickVisibility(registry, true);
        TraceLog(LOG_INFO, "AI called pocket %d for 8-ball.", (int)game.calledPocket);
    }

    stateTimer = 0.0f;
    hasComputedPlan = false;
}

void AISystem::HandleAimAndShootAI(entt::registry& registry, JPH::PhysicsSystem* pSystem, AIDifficulty diff, float dt)
{
    auto& game = registry.ctx().get<GameStateResource>();
    auto ballView = registry.view<BallComponent, TransformComponent, PhysicsComponent>();
    auto stickView = registry.view<CueStickComponent, TransformComponent, RenderComponent>();

    entt::entity cueBallEnt = entt::null;
    for (auto e : ballView)
    {
        if (ballView.get<BallComponent>(e).group == BallGroup::CUE) { cueBallEnt = e; break; }
    }
    if (cueBallEnt == entt::null) return;

    Vector3 cuePos = ballView.get<TransformComponent>(cueBallEnt).position;
    const auto& activePlayer = registry.get<PlayerComponent>(game.activePlayer);

    if (!hasComputedPlan)
    {
        if (game.isBreakShot)
        {
            // Break shot: Aim toward the apex ball at (-6.5, 0) with high power and slight variation
            currentPlan.valid = true;
            currentPlan.aimAngle = RandomRange(-0.025f, 0.025f);
            currentPlan.power = RandomRange(0.88f, 0.98f);
        }
        else
        {
            BallGroup targetGrp = activePlayer.playerGroup;
            if (!game.isTableOpen && RulesSystem::CountRemainingBallsForGroup(registry, targetGrp) == 0)
            {
                targetGrp = BallGroup::EIGHT;
            }
            currentPlan = CalculateBestShot(registry, cuePos, targetGrp, diff);
        }
        hasComputedPlan = true;
    }

    for (auto stickEnt : stickView)
    {
        auto& cueStick = stickView.get<CueStickComponent>(stickEnt);
        auto& cueStickTf = stickView.get<TransformComponent>(stickEnt);
        auto& cueStickRen = stickView.get<RenderComponent>(stickEnt);

        if (game.currentGameState == GameplayState::AIMING)
        {
            cueStickRen.isVisible = true;
            float angleDiff = currentPlan.aimAngle - cueStick.rotation;
            while (angleDiff > PI)  angleDiff -= 2.0f * PI;
            while (angleDiff < -PI) angleDiff += 2.0f * PI;

            float rotStep = 2.8f * dt;
            if ( std::fabs(angleDiff) <= rotStep && stateTimer > 0.55f )
            {
                cueStick.rotation = currentPlan.aimAngle;
                cueStick.power = 0.0f;
                game.currentGameState = GameplayState::SHOOTING;
            }
            else
            {
                cueStick.rotation += (angleDiff > 0.0f ? 1.0f : -1.0f) * std::min(std::fabs(angleDiff), rotStep);
            }
        }
        else if (game.currentGameState == GameplayState::SHOOTING)
        {
            cueStick.power += dt * 1.1f;
            if (cueStick.power >= currentPlan.power)
            {
                cueStick.power = currentPlan.power;

                // Snapshot TurnReport & fire impulse
                auto& report = registry.ctx().get<TurnReport>();
                report = TurnReport{};
                report.wasBreakShot = game.isBreakShot;
                report.tableWasOpenAtStart = game.isTableOpen;
                report.calledPocketAtStart = game.calledPocket;
                report.shooterWasOnEightBall = (!game.isTableOpen &&
                    RulesSystem::CountRemainingBallsForGroup(registry, activePlayer.playerGroup) == 0);

                float finalPower = std::clamp(cueStick.power, 0.08f, 1.0f);
                Vector3 shotDir = { -std::cos(cueStick.rotation), 0.0f, -std::sin(cueStick.rotation) };
                JPH::Vec3 impulse(shotDir.x * finalPower * 100.0f, 0.0f, shotDir.z * finalPower * 100.0f);

                const auto& phys = ballView.get<PhysicsComponent>(cueBallEnt);
                auto& bi = pSystem->GetBodyInterface();
                bi.SetObjectLayer(phys.bodyID, Layers::BALLS);
                bi.ActivateBody(phys.bodyID);
                bi.AddImpulse(phys.bodyID, impulse);

                registry.ctx().get<AudioStateResource>().PlaySFX(SoundEffectType::CUE_HIT, finalPower);
                game.localShotJustFired = true;
                game.lastShotRotation = cueStick.rotation;
                game.lastShotPower = finalPower;

                cueStickRen.isVisible = false;
                cueStick.power = 0.0f;
                hasComputedPlan = false;
                stateTimer = 0.0f;
                game.currentGameState = GameplayState::RESOLVING;
            }
        }

        // Update visual transform of the cue stick
        float pitchAngle = 15.0f * DEG2RAD;
        float totalOffset = 0.5f + (cueStick.power * 2.0f);
        Vector3 dir = {
            std::cos(cueStick.rotation) * std::cos(pitchAngle),
            std::sin(pitchAngle),
            std::sin(cueStick.rotation) * std::cos(pitchAngle)
        };
        cueStickTf.position = Vector3Add(cuePos, Vector3Scale(dir, totalOffset));
        Vector3 lookAtDir = Vector3Normalize(Vector3Subtract(cuePos, cueStickTf.position));
        cueStickTf.rotation = QuaternionFromVector3ToVector3(Vector3{ 0, -1, 0 }, lookAtDir);
    }
}

AISystem::ShotCandidate AISystem::CalculateBestShot(entt::registry& registry, Vector3 cuePos, BallGroup targetGroup, AIDifficulty diff)
{
    ShotCandidate best{};
    const auto& game = registry.ctx().get<GameStateResource>();
    auto ballView = registry.view<BallComponent, TransformComponent, RenderComponent>();
    auto pocketView = registry.view<PocketComponent, TransformComponent>();

    entt::entity cueBallEnt = entt::null;
    for (auto e : ballView)
    {
        if (ballView.get<BallComponent>(e).group == BallGroup::CUE) { cueBallEnt = e; break; }
    }

    entt::entity fallbackBall = entt::null;

    for (auto ballEnt : ballView)
    {
        if (ballEnt == cueBallEnt) continue;
        if (registry.all_of<PocketedTag>(ballEnt)) continue;
        if (!ballView.get<RenderComponent>(ballEnt).isVisible) continue;

        const auto& ballComp = ballView.get<BallComponent>(ballEnt);
        bool isLegalTarget = false;
        if (game.isTableOpen)
        {
            isLegalTarget = (ballComp.group == BallGroup::SOLID || ballComp.group == BallGroup::STRIPE);
        }
        else
        {
            isLegalTarget = (ballComp.group == targetGroup);
        }
        if (!isLegalTarget) continue;

        fallbackBall = ballEnt;
        Vector3 targetPos = ballView.get<TransformComponent>(ballEnt).position;

        for (auto pEnt : pocketView)
        {
            const auto& pocketComp = pocketView.get<PocketComponent>(pEnt);
            if (targetGroup == BallGroup::EIGHT &&
                game.calledPocket != PocketLocation::NA &&
                pocketComp.pocket != game.calledPocket)
            {
                continue;
            }

            Vector3 pocketPos = pocketView.get<TransformComponent>(pEnt).position;
            // Bias aim point slightly inward from the pocket sensor so the ball enters cleanly
            Vector3 pocketAim = { pocketPos.x * 0.95f, TableConstants::BALL_REST_Y, pocketPos.z * 0.93f };

            Vector3 ballToPocket = Vector3Subtract(pocketAim, targetPos);
            ballToPocket.y = 0.0f;
            float distBP = Vector3Length(ballToPocket);
            if (distBP < 0.01f) continue;
            Vector3 dirBP = Vector3Scale(ballToPocket, 1.0f / distBP);

            // Ghost ball position: 2 * R behind the object ball along the pocket line
            Vector3 ghostPos = Vector3Subtract(targetPos, Vector3Scale(dirBP, TableConstants::BALL_RADIUS * 2.0f));
            Vector3 cueToGhost = Vector3Subtract(ghostPos, cuePos);
            cueToGhost.y = 0.0f;
            float distCG = Vector3Length(cueToGhost);
            if (distCG < 0.01f) continue;
            Vector3 dirCG = Vector3Scale(cueToGhost, 1.0f / distCG);

            float cutCos = Vector3DotProduct(dirCG, dirBP);
            if (cutCos <= 0.15f) continue; // Cut angle too steep (> ~81 degrees)

            bool pathCG = IsPathClearOfBalls(registry, cuePos, ghostPos, cueBallEnt, ballEnt);
            bool pathBP = IsPathClearOfBalls(registry, targetPos, pocketAim, ballEnt, cueBallEnt);

            float clearanceFactor = (pathCG && pathBP) ? 1.0f : 0.12f;
            float score = ((cutCos * cutCos) / (1.0f + distCG * 0.12f + distBP * 0.18f)) * clearanceFactor;

            if (score > best.score)
            {
                best.valid = true;
                best.score = score;
                best.targetPocket = pocketComp.pocket;
                // ExecuteShot shoots along (-cos(rot), -sin(rot)), so rot = atan2(-dirCG.z, -dirCG.x)
                best.aimAngle = std::atan2(-dirCG.z, -dirCG.x);
                best.power = std::clamp(0.28f + (distCG + distBP) * 0.025f / std::max(0.35f, cutCos), 0.25f, 0.85f);
            }
        }
    }

    // Fallback: If all pockets are blocked/steep, aim directly at the center of a legal object ball
    if (!best.valid && fallbackBall != entt::null)
    {
        Vector3 targetPos = ballView.get<TransformComponent>(fallbackBall).position;
        Vector3 dir = Vector3Normalize(Vector3Subtract(targetPos, cuePos));
        best.valid = true;
        best.aimAngle = std::atan2(-dir.z, -dir.x);
        best.power = 0.55f;
        best.targetPocket = PocketLocation::NE;
    }

    // Apply difficulty-based error noise
    float angleJitter = 0.0f;
    float powerJitter = 0.0f;
    switch (diff)
    {
        case AIDifficulty::EASY:   angleJitter = 0.090f; powerJitter = 0.18f; break;
        case AIDifficulty::MEDIUM: angleJitter = 0.026f; powerJitter = 0.07f; break;
        case AIDifficulty::HARD:   angleJitter = 0.004f; powerJitter = 0.02f; break;
    }

    best.aimAngle += RandomRange(-angleJitter, angleJitter);
    best.power = std::clamp(best.power + RandomRange(-powerJitter, powerJitter), 0.15f, 0.95f);
    return best;
}

bool AISystem::IsPathClearOfBalls(entt::registry& registry, Vector3 start, Vector3 end, entt::entity ignoreA, entt::entity ignoreB) const
{
    Vector3 seg = Vector3Subtract(end, start);
    seg.y = 0.0f;
    float segLen = Vector3Length(seg);
    if (segLen < 0.001f) return true;
    Vector3 segDir = Vector3Scale(seg, 1.0f / segLen);

    constexpr float clearanceSq = (TableConstants::BALL_RADIUS * 2.0f) * (TableConstants::BALL_RADIUS * 2.0f);
    auto ballView = registry.view<BallComponent, TransformComponent, RenderComponent>();

    for (auto e : ballView)
    {
        if (e == ignoreA || e == ignoreB) continue;
        if (registry.all_of<PocketedTag>(e)) continue;
        if (!ballView.get<RenderComponent>(e).isVisible) continue;

        Vector3 bPos = ballView.get<TransformComponent>(e).position;
        Vector3 toBall = Vector3Subtract(bPos, start);
        toBall.y = 0.0f;
        float proj = Vector3DotProduct(toBall, segDir);
        if (proj <= 0.0f || proj >= segLen) continue;

        Vector3 closest = Vector3Add(start, Vector3Scale(segDir, proj));
        float dx = bPos.x - closest.x;
        float dz = bPos.z - closest.z;
        if ((dx * dx + dz * dz) < clearanceSq)
        {
            return false;
        }
    }
    return true;
}

bool AISystem::IsSpotFreeOfBalls(entt::registry& registry, Vector3 pos, entt::entity ignoreEnt) const
{
    constexpr float minDist = (TableConstants::BALL_RADIUS * 2.0f) + 0.05f;
    constexpr float minDistSq = minDist * minDist;

    auto ballView = registry.view<BallComponent, TransformComponent, RenderComponent>();
    for (auto e : ballView)
    {
        if (e == ignoreEnt) continue;
        if (registry.all_of<PocketedTag>(e)) continue;
        if (!ballView.get<RenderComponent>(e).isVisible) continue;

        const Vector3& otherPos = ballView.get<TransformComponent>(e).position;
        if (Vector3DistanceSqr(pos, otherPos) < minDistSq) return false;
    }
    return true;
}
