#include "RenderSystem.h"
#include "../../Config/PhysicsSetup.h"
#include "../Components/GenericComponents.h"
#include "Jolt/Physics/Collision/RayCast.h"
#include "Jolt/Physics/Collision/CastResult.h"
#include <Jolt/Physics/Body/BodyLockInterface.h>
#include "raymath.h"
#include <cmath>

void RenderSystem::Render(entt::registry& registry, JPH::PhysicsSystem* pSystem) 
{
    auto view = registry.view<TransformComponent, RenderComponent>();

    for (auto entity : view) 
    {
        auto& trans = view.get<TransformComponent>(entity);
        auto& render = view.get<RenderComponent>(entity);

        if (render.isVisible)
        {
            if (render.isAnimated)
            {
                UpdateAnimation(registry, entity);
            }

            Vector3 axis;
            float angle;
            QuaternionToAxisAngle(trans.rotation, &axis, &angle);
            
            DrawModelEx(render.model, trans.position, axis, angle * RAD2DEG, trans.scale, render.tint);
        }
    }
    
    auto& game = registry.ctx().get<GameStateResource>();

    // Draw Ball-in-Hand surface indicator (red dot on cloth + placement circle)
    if (game.currentGameState == GameplayState::FOUL)
    {
        Vector3 clothContact = {
            game.ballInHandPos.x,
            TableConstants::SLATE_TOP_Y + 0.01f,
            game.ballInHandPos.z
        };
        DrawSphere(clothContact, 0.06f, RED);
        DrawCircle3D(
            clothContact,
            TableConstants::BALL_RADIUS + 0.02f,
            { 1.0f, 0.0f, 0.0f },
            90.0f,
            game.isBallInHandValid ? GREEN : RED
        );

        // Draw Kitchen head-string line if restricted to the Kitchen
        if (game.restrictBallInHandToKitchen)
        {
            DrawLine3D(
                { TableConstants::HEAD_STRING_X, TableConstants::SLATE_TOP_Y + 0.02f, TableConstants::PLAY_MIN_Z },
                { TableConstants::HEAD_STRING_X, TableConstants::SLATE_TOP_Y + 0.02f, TableConstants::PLAY_MAX_Z },
                YELLOW
            );
        }
    }

    // Draw Aiming Trajectory & Hit Point
    if (game.currentGameState == GameplayState::AIMING || game.currentGameState == GameplayState::SHOOTING)
    {
        auto ballView = registry.view<TransformComponent, PhysicsComponent, BallComponent>();
        auto cueStickView = registry.view<TransformComponent, CueStickComponent>();
        
        entt::entity cueBallEnt = entt::null;
        for (auto entity : ballView)
        {
            if (ballView.get<BallComponent>(entity).group == BallGroup::CUE)
            {
                cueBallEnt = entity;
                break;
            }
        }
        if (cueBallEnt == entt::null) return;

        for (auto entity : cueStickView)
        {
            const auto& ballPos = ballView.get<TransformComponent>(cueBallEnt).position;
            const auto& cueStickTf = cueStickView.get<TransformComponent>(entity);

            Vector3 aimDir = Vector3Subtract(ballPos, cueStickTf.position);
            aimDir.y = 0.0f;
            aimDir = Vector3Normalize(aimDir);

            Vector3 hitPoint = Vector3Add(ballPos, Vector3Scale(Vector3Negate(aimDir), TableConstants::BALL_RADIUS));
            DrawSphere(hitPoint, 0.05f, RED);

            const auto& cueBallPhys = ballView.get<PhysicsComponent>(cueBallEnt);
            DrawTrajectory(pSystem, ballPos, aimDir, cueBallPhys.bodyID);
        }
    }
}

void RenderSystem::DrawTrajectory(JPH::PhysicsSystem* pSystem, Vector3 start, Vector3 dir, JPH::BodyID cueBallID)
{
    Vector3 currentPos = start;
    Vector3 currentDir = dir;
    int maxBounces = 2;
    float remainingLen = 20.0f;
    float ballRadius = TableConstants::BALL_RADIUS;

    currentPos = Vector3Add(currentPos, Vector3Scale(currentDir, ballRadius + 0.01f));

    TrajectoryObjectLayerFilter layerFilter;
    JPH::IgnoreSingleBodyFilter ignoreCueBall(cueBallID);

    for (int i = 0; i < maxBounces; i++)
    {
        JPH::RVec3 rayOrg(currentPos.x, currentPos.y, currentPos.z);
        JPH::Vec3 rayDir(currentDir.x * remainingLen, 0.0f, currentDir.z * remainingLen);
        JPH::RRayCast ray{ rayOrg, rayDir };
        
        JPH::RayCastResult hit;

        if (pSystem->GetNarrowPhaseQuery().CastRay(ray, hit, {}, layerFilter, ignoreCueBall))
        {
            JPH::RVec3 hitPos = ray.GetPointOnRay(hit.mFraction);
            Vector3 rayHit = { (float)hitPos.GetX(), currentPos.y, (float)hitPos.GetZ() };

            DrawLine3D(currentPos, rayHit, WHITE);
            DrawSphere(rayHit, 0.05f, MAROON); 

            JPH::Vec3 normal = JPH::Vec3::sAxisY();
            {
                JPH::BodyLockRead lock(pSystem->GetBodyLockInterface(), hit.mBodyID);
                if (lock.Succeeded())
                {
                    normal = lock.GetBody().GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, hitPos);
                }
            }

            JPH::Vec3 flattenedNormal(normal.GetX(), 0.0f, normal.GetZ());
            if (flattenedNormal.LengthSq() > 0.0001f)
            {
                flattenedNormal = flattenedNormal.Normalized();
            }
            else
            {
                break;
            }

            JPH::Vec3 jDir(currentDir.x, 0.0f, currentDir.z);
            JPH::Vec3 reflect = jDir - 2.0f * jDir.Dot(flattenedNormal) * flattenedNormal;
            
            currentPos = rayHit;
            JPH::Vec3 normalizedReflect = reflect.Normalized();
            currentDir = { normalizedReflect.GetX(), 0.0f, normalizedReflect.GetZ() };
            
            remainingLen *= (1.0f - hit.mFraction);
            if (remainingLen < 0.1f) break;
        }
        else
        {
            Vector3 endPos = Vector3Add(currentPos, Vector3Scale(currentDir, remainingLen));
            DrawLine3D(currentPos, endPos, WHITE);
            break;
        }
    }
}

void RenderSystem::UpdateAnimation(entt::registry& registry, entt::entity toAnimate)
{
    if (registry.all_of<PocketMarkerComponent, TransformComponent>(toAnimate))
    {
        auto& marker = registry.get<PocketMarkerComponent>(toAnimate);
        auto& trans = registry.get<TransformComponent>(toAnimate);

        float time = (float)GetTime();
        marker.animBob = sinf(time * 4.0f) * 0.15f;

        Quaternion rotChange = QuaternionFromAxisAngle({ 0.0f, 1.0f, 0.0f }, 2.0f * GetFrameTime());
        trans.rotation = QuaternionMultiply(trans.rotation, rotChange);
    }
}