#include "LogicSystem.h"
#include "../Components/GenericComponents.h"
#include <raylib.h>
#include <algorithm>

void LogicSystem::Update(entt::registry& registry, PhysicsSetup* setup) 
{
    // Always drain and process contacts first so no final-frame collisions are missed
    ProcessContacts(registry, setup);

    auto& game = registry.ctx().get<GameStateResource>();
    if (game.currentGameState != GameplayState::RESOLVING)
    {
        resolvingElapsed = 0.0f;
        return;
    }

    resolvingElapsed += GetFrameTime();

    auto& report = registry.ctx().get<TurnReport>();
    auto& bi = setup->GetSystem()->GetBodyInterface();
    auto view = registry.view<PhysicsComponent, BallComponent, TransformComponent>();

    bool anyMoving = false;
    constexpr float killDepthFallbackY = -6.0f;      // Below top of killplane (-5.0f)
    constexpr float maxResolvingTimeout = 20.0f;     // Hard fallback timeout in seconds
    constexpr float slowCreepThresholdSq = 0.00125f;  // (0.05 units/sec)^2 / 2

    for (auto entity : view)
    {
        const auto& phys = view.get<PhysicsComponent>(entity);
        if (!bi.IsActive(phys.bodyID)) continue;

        JPH::RVec3 pos = bi.GetPosition(phys.bodyID);

        // FALLBACK A: Catch any ball that slipped below the killplane surface (-6.0f)
        if (pos.GetY() < killDepthFallbackY)
        {
            const auto& ballComp = view.get<BallComponent>(entity);
            if (!registry.all_of<PocketedTag>(entity))
            {
                if (ballComp.group == BallGroup::CUE)
                {
                    report.cueBallDrivenOffTable = true;
                }
                else if (std::find(report.ballsDrivenOffTable.begin(), report.ballsDrivenOffTable.end(), entity) == report.ballsDrivenOffTable.end())
                {
                    report.ballsDrivenOffTable.push_back(entity);
                }
            }

            TraceLog(LOG_WARNING, "Fallback: Caught runaway falling ball #%d at Y=%.2f", ballComp.number, (float)pos.GetY());
            DisableAndHideOffTableBall(registry, bi, entity);
            continue;
        }

        // FALLBACK B: Force-sleep balls that are barely creeping after 2.5s, or hard timeout at 10s
        JPH::Vec3 linVel = bi.GetLinearVelocity(phys.bodyID);
        if (resolvingElapsed > maxResolvingTimeout ||
            (resolvingElapsed > 2.5f && linVel.LengthSq() < slowCreepThresholdSq && pos.GetY() >= TableConstants::SLATE_TOP_Y))
        {
            bi.SetLinearVelocity(phys.bodyID, JPH::Vec3::sZero());
            bi.SetAngularVelocity(phys.bodyID, JPH::Vec3::sZero());
            bi.DeactivateBody(phys.bodyID);
            continue;
        }

        anyMoving = true;
    }

    if (!anyMoving)
    {
        resolvingElapsed = 0.0f;
        game.currentGameState = GameplayState::EVALUATING;
    }
}

void LogicSystem::ProcessContacts(entt::registry& registry, PhysicsSetup* setup)
{
    auto* listener = setup->GetContactListener();
    std::vector<CollisionEvent> localQueue;
    {
        std::lock_guard<std::mutex> lock(listener->queueMutex);
        if (listener->contactQueue.empty()) return;
        localQueue = std::move(listener->contactQueue);
        listener->contactQueue.clear();
    }

    auto& game = registry.ctx().get<GameStateResource>();
    auto& report = registry.ctx().get<TurnReport>();
    auto& bi = setup->GetSystem()->GetBodyInterface();
    auto& audio = registry.ctx().get<AudioStateResource>();

    for (const auto& event : localQueue) 
    {
        if (!registry.valid(event.entityA) || !registry.valid(event.entityB)) continue;

        bool isBallA = registry.all_of<BallComponent>(event.entityA);
        bool isBallB = registry.all_of<BallComponent>(event.entityB);
        bool isSensorA = registry.all_of<PocketComponent>(event.entityA) || registry.all_of<KillPlaneTag>(event.entityA);
        bool isSensorB = registry.all_of<PocketComponent>(event.entityB) || registry.all_of<KillPlaneTag>(event.entityB);

        // Ball vs Ball: Record First Object Ball Contacted by Cue Ball
        if (isBallA && isBallB && game.currentGameState == GameplayState::RESOLVING)
        {
            auto groupA = registry.get<BallComponent>(event.entityA).group;
            auto groupB = registry.get<BallComponent>(event.entityB).group;

            audio.PlaySFX(SoundEffectType::BALL_CLACK, event.impactSpeed / 18.0f);

            if (groupA == BallGroup::CUE || groupB == BallGroup::CUE)
            {
                if (report.firstBallHit == entt::null)
                {
                    report.firstBallHit = (groupA == BallGroup::CUE) ? event.entityB : event.entityA;
                    TraceLog(LOG_INFO, "First ball hit recorded: Ball #%d",
                             registry.get<BallComponent>(report.firstBallHit).number);
                }
            }
        }

        // Rail hit by ball
        if ((isBallA && !isBallB && !isSensorB) || (isBallB && !isBallA && !isSensorA))
        {
            audio.PlaySFX(SoundEffectType::RAIL_THUD, event.impactSpeed / 18.0f);
        }

        // Ball vs Sensor (Pocket or KillPlane)
        if ((isBallA && isSensorB) || (isBallB && isSensorA))
        {
            entt::entity ball = isBallA ? event.entityA : event.entityB;
            entt::entity sensor = isBallA ? event.entityB : event.entityA;

            auto& ballComp = registry.get<BallComponent>(ball);
            auto& ballPhys = registry.get<PhysicsComponent>(ball);

            // Pocket Sensor Contact
            if (registry.all_of<PocketComponent>(sensor))
            {
                if (!registry.all_of<PocketedTag>(ball))
                {
                    const auto& pocketComp = registry.get<PocketComponent>(sensor);
                    ballComp.sunkInPocket = pocketComp.pocket;

                    if (ballComp.group == BallGroup::CUE)
                    {
                        report.cueBallSunk = true;
                    }
                    else
                    {
                        audio.PlaySFX(SoundEffectType::POCKET_DROP, 1.0f);
                        if (std::find(report.ballsPocketed.begin(), report.ballsPocketed.end(), ball) == report.ballsPocketed.end())
                        {
                            report.ballsPocketed.push_back(ball);
                        }
                    }

                    // Switch to SLATEBALLS layer so the ball falls cleanly through the table bed into the pocket
                    bi.SetObjectLayer(ballPhys.bodyID, Layers::SLATEBALLS);
                    bi.ActivateBody(ballPhys.bodyID);
                    registry.emplace<PocketedTag>(ball);
                }
            }
            // KillPlane Sensor Contact
            else if (registry.all_of<KillPlaneTag>(sensor))
            {
                // If the ball does NOT have PocketedTag, it jumped off the table without entering a pocket
                if (!registry.all_of<PocketedTag>(ball))
                {
                    if (ballComp.group == BallGroup::CUE)
                    {
                        report.cueBallDrivenOffTable = true;
                    }
                    else
                    {
                        if (std::find(report.ballsDrivenOffTable.begin(), report.ballsDrivenOffTable.end(), ball) == report.ballsDrivenOffTable.end())
                        {
                            report.ballsDrivenOffTable.push_back(ball);
                        }
                    }
                }

                // Disable, move out of the pocket drop chute, and switch to SENSOR layer so a second ball
                // falling into the same pocket can never collide with this ball and wake it back up!
                DisableAndHideOffTableBall(registry, bi, ball);
            }
        }
    }
}

void LogicSystem::DisableAndHideOffTableBall(entt::registry& registry, JPH::BodyInterface& bi, entt::entity ball)
{
    const auto& ballPhys = registry.get<PhysicsComponent>(ball);
    const auto& ballComp = registry.get<BallComponent>(ball);

    // Put on SENSOR layer and move to a unique staging X coordinate so balls never overlap or wake each other
    bi.SetObjectLayer(ballPhys.bodyID, Layers::SENSOR);
    bi.SetLinearVelocity(ballPhys.bodyID, JPH::Vec3::sZero());
    bi.SetAngularVelocity(ballPhys.bodyID, JPH::Vec3::sZero());
    bi.SetPositionAndRotation(
        ballPhys.bodyID,
        JPH::Vec3((float)ballComp.number * 2.0f, -50.0f, 0.0f),
        JPH::Quat::sIdentity(),
        JPH::EActivation::DontActivate
    );
    bi.DeactivateBody(ballPhys.bodyID);

    if (registry.all_of<RenderComponent>(ball))
    {
        registry.get<RenderComponent>(ball).isVisible = false;
    }
}