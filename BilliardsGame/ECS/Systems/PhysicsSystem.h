#pragma once

#include <entt/entt.hpp>
#include "../../Config/PhysicsSetup.h"

class PhysicsSystem
{
public:
    PhysicsSystem() = default;
    ~PhysicsSystem() = default;

    void Update(entt::registry& registry, PhysicsSetup* setup, float dt);
    void DebugDraw(entt::registry& registry, JPH::PhysicsSystem* pSystem);
};


