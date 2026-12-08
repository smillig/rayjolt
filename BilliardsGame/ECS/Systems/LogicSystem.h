#pragma once

#include "../../Config/PhysicsSetup.h"

class LogicSystem
{
public:
    LogicSystem() = default;
    ~LogicSystem() = default;

    void Update(entt::registry& registry, PhysicsSetup* setup);

private:
    float resolvingElapsed = 0.0f;

    void ProcessContacts(entt::registry& registry, PhysicsSetup* setup);
    void DisableAndHideOffTableBall(entt::registry& registry, JPH::BodyInterface& bi, entt::entity ball);
};


