#pragma once

#include <entt/entt.hpp>
#include <Jolt/Jolt.h>
#include <Jolt/Physics/PhysicsSystem.h>

struct Vector3;

class RenderSystem
{
private:
    void DrawTrajectory(JPH::PhysicsSystem* pSystem, Vector3 start, Vector3 dir, JPH::BodyID cueBallID);
    void UpdateAnimation(entt::registry& registry, entt::entity toAnimate);

public:
    RenderSystem() = default;
    ~RenderSystem() = default;
    
    void Render(entt::registry& registry, JPH::PhysicsSystem* pSystem);
};
