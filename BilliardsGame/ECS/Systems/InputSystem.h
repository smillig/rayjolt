#pragma once

#include "raylib.h"
#include "rcamera.h"
#include <entt/entt.hpp>
#include <Jolt/Jolt.h>
#include <Jolt/Physics/PhysicsSystem.h>

class InputSystem
{
public:
    InputSystem() = default;
    ~InputSystem() = default;

    void Update(entt::registry& registry, JPH::PhysicsSystem* pSystem, Camera& camera, uint32_t localPeerID = 0);

private:
    Vector2 prevTouchPos = { 0.0f, 0.0f };
    float prevPinchDist = 0.0f;
    int gamepadPocketCycleIdx = 0;

    void HandleCamera(entt::registry& registry, Camera& camera);
    void ExecuteShot(entt::registry& registry, JPH::PhysicsSystem* pSystem, entt::entity cueStickEnt, entt::entity hitBall);
    void HandleBallInHand(entt::registry& registry, JPH::PhysicsSystem* pSystem, Camera& camera);
    void HandlePocketSelection(entt::registry& registry, Camera& camera);
    bool IsCueBallPositionValid(entt::registry& registry, entt::entity cueBallEnt, Vector3 candidatePos) const;
};
