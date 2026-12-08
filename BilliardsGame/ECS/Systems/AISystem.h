#pragma once

#include <entt/entt.hpp>
#include <raylib.h>
#include "../../Config/PhysicsSetup.h"
#include "../Components/GenericComponents.h"

class AISystem
{
public:
    AISystem() = default;
    ~AISystem() = default;

    void Update(entt::registry& registry, JPH::PhysicsSystem* pSystem);

private:
    struct ShotCandidate
    {
        bool valid = false;
        float aimAngle = 0.0f;
        float power = 0.6f;
        float score = -1.0f;
        PocketLocation targetPocket = PocketLocation::NE;
    };

    float stateTimer = 0.0f;
    bool hasComputedPlan = false;
    ShotCandidate currentPlan{};

    void HandleBallInHandAI(entt::registry& registry, JPH::PhysicsSystem* pSystem, AIDifficulty diff);
    void HandleDecisionAI(entt::registry& registry, AIDifficulty diff);
    void HandleAimAndShootAI(entt::registry& registry, JPH::PhysicsSystem* pSystem, AIDifficulty diff, float dt);

    ShotCandidate CalculateBestShot(entt::registry& registry, Vector3 cuePos, BallGroup targetGroup, AIDifficulty diff);
    bool IsPathClearOfBalls(entt::registry& registry, Vector3 start, Vector3 end, entt::entity ignoreA, entt::entity ignoreB) const;
    bool IsSpotFreeOfBalls(entt::registry& registry, Vector3 pos, entt::entity ignoreEnt) const;
};
