#pragma once

#include <entt/entt.hpp>
#include "../../Config/PhysicsSetup.h"
#include "../Components/GenericComponents.h"

class RulesSystem 
{
public:
    RulesSystem() = default;
    ~RulesSystem() = default;

    void Update(entt::registry& registry, PhysicsSetup* setup);

    static int CountRemainingBallsForGroup(entt::registry& registry, BallGroup group);
    static void SetCueStickVisibility(entt::registry& registry, bool visible);
    static void AssignPlayerGroups(entt::registry& registry, entt::entity choosingPlayer, BallGroup chosenGroup);
    static void TransitionToPlayerTurnStart(entt::registry& registry, GameStateResource& game);
    static void ResetRack(entt::registry& registry, PhysicsSetup* setup);
    static void ConfigureMatchPlayers(entt::registry& registry, PhysicsSetup* setup);

private:
    struct ShotCategorization
    {
        entt::entity eightBallEntity = entt::null;
        bool eightBallPocketed = false;
        bool eightBallDrivenOffTable = false;
        PocketLocation eightBallPocket = PocketLocation::NA;

        int solidsPocketed = 0;
        int stripesPocketed = 0;
        int ownGroupPocketed = 0;
        int opponentGroupPocketed = 0;
    };

    ShotCategorization CategorizeShot(entt::registry& registry, const TurnReport& report, BallGroup shooterGroup);
    FoulReason EvaluateFouls(entt::registry& registry, const GameStateResource& game, const TurnReport& report, BallGroup shooterGroup);
    bool EvaluateEightBallOutcome(entt::registry& registry, GameStateResource& game, const TurnReport& report, const ShotCategorization& cat, FoulReason foul, std::vector<entt::entity>& outBallsToSpot);

    void PrepareCueBallForHand(entt::registry& registry, JPH::PhysicsSystem* pSystem, bool restrictToKitchen);
    void SwitchActivePlayer(entt::registry& registry, GameStateResource& game);
    entt::entity GetFirstOpponentOfTeam(entt::registry& registry, TeamID shooterTeam);

    void FinalizePocketedBall(entt::registry& registry, JPH::PhysicsSystem* pSystem, entt::entity inBall);
    void SpotBallsOnLongString(entt::registry& registry, JPH::PhysicsSystem* pSystem, std::vector<entt::entity>& ballsToSpot);
    Vector3 FindSpotPositionOnLongString(entt::registry& registry, entt::entity ballBeingSpotted);
};
