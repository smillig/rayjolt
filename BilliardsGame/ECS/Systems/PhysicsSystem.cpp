#include "PhysicsSystem.h"
#include "../Components/GenericComponents.h"


void PhysicsSystem::Update(entt::registry& registry, PhysicsSetup* setup, float dt) 
{
    auto* pSystem = setup->GetSystem();
    auto& game = registry.ctx().get<GameStateResource>();

    pSystem->Update(dt, 1, setup->GetTempAllocator(), setup->GetJobSystem());

    auto& bodyInterface = pSystem->GetBodyInterface();
    auto view = registry.view<PhysicsComponent, TransformComponent>();

    for (auto entity : view) 
    {
        // While placing the cue ball in FOUL state, InputSystem owns its transform directly
        if (game.currentGameState == GameplayState::FOUL &&
            registry.all_of<BallComponent>(entity) &&
            registry.get<BallComponent>(entity).group == BallGroup::CUE)
        {
            continue;
        }

        const auto& phys = view.get<PhysicsComponent>(entity);
        auto& trans = view.get<TransformComponent>(entity);

        JPH::RVec3 pos = bodyInterface.GetPosition(phys.bodyID);
        JPH::Quat rot = bodyInterface.GetRotation(phys.bodyID);

        trans.position = { (float)pos.GetX(), (float)pos.GetY(), (float)pos.GetZ() };
        trans.rotation = { rot.GetX(), rot.GetY(), rot.GetZ(), rot.GetW() };
    }
}

void PhysicsSystem::DebugDraw(entt::registry& registry, JPH::PhysicsSystem* pSystem)
{
    JPH::BodyInterface& bodyInterface = pSystem->GetBodyInterface();
    auto view = registry.view<PhysicsComponent>();
    
    for (auto entity : view)
    {
        const auto& phys = view.get<PhysicsComponent>(entity);
        JPH::RVec3 pos = bodyInterface.GetPosition(phys.bodyID);
        JPH::ObjectLayer layer = bodyInterface.GetObjectLayer(phys.bodyID);
        Vector3 rPos = { (float)pos.GetX(), (float)pos.GetY(), (float)pos.GetZ() };

        if (layer == Layers::BALLS || layer == Layers::SLATEBALLS)
        {
            DrawSphereWires(rPos, TableConstants::BALL_RADIUS, 8, 8, GREEN);
        }
        else if (layer == Layers::SLATE)
        {
            DrawCubeWires(rPos, 26.0f, 2.0f, 13.3f, YELLOW);
        }
        else if (layer == Layers::SENSOR)
        {
            if (registry.all_of<PocketComponent>(entity))
            {
                float radius = registry.get<PocketComponent>(entity).radius;
                DrawSphereWires(rPos, radius, 8, 8, ORANGE);
            }
        }
    }
}