#include "RulesSystem.h"
#include "raymath.h"
#include <algorithm>
#include <cmath>


void RulesSystem::Update(entt::registry& registry, PhysicsSetup* setup) 
{
    auto& game = registry.ctx().get<GameStateResource>();
    if (game.currentGameState != GameplayState::EVALUATING) return;

    auto* pSystem = setup->GetSystem();
    auto& report = registry.ctx().get<TurnReport>();
    auto& shooter = registry.get<PlayerComponent>(game.activePlayer);


    // Categorize what happened during the shot
    ShotCategorization cat = CategorizeShot(registry, report, shooter.playerGroup);

    // Evaluate fouls (Scratch, jumped balls, no hit, wrong first hit)
    FoulReason foul = EvaluateFouls(registry, game, report, shooter.playerGroup);
    game.lastFoulReason = foul;
    bool isFoul = (foul != FoulReason::NONE);

    // Collect balls that must be spotted back on the table (Long String)
    std::vector<entt::entity> ballsToSpot = report.ballsDrivenOffTable;

    // Evaluate Win / Loss conditions (8-Ball status)
    if (EvaluateEightBallOutcome(registry, game, report, cat, foul, ballsToSpot))
    {
        // Game has ended; clean up turn report and return
        report = TurnReport{};
        return;
    }

    // Process non game ending ball results (Pocketing vs Spotting)
    for (entt::entity ballEnt : report.ballsPocketed)
    {
        // If the 8-ball was pocketed on the break under League rules, it is in ballsToSpot
        if (std::find(ballsToSpot.begin(), ballsToSpot.end(), ballEnt) != ballsToSpot.end())
        {
            continue;
        }
        FinalizePocketedBall(registry, pSystem, ballEnt);
    }

    // Spot any balls driven off the table (or 8-ball on break) along the Long String
    if (!ballsToSpot.empty())
    {
        SpotBallsOnLongString(registry, pSystem, ballsToSpot);
    }

    // Clear per-shot flags on GameStateResource
    bool wasBreak = report.wasBreakShot;
    game.isBreakShot = false;
    game.calledPocket = PocketLocation::NA;


    // Advance turn & transition to next GameplayState

    if (isFoul)
    {
        // League rules: Ball-in-hand is behind the head string (Kitchen) ONLY on a break foul
        // (or always if playing Bar rules). Otherwise, anywhere on the table.
        bool kitchenOnly = (wasBreak || game.gameRules == GameRuleType::BAR);
        PrepareCueBallForHand(registry, pSystem, kitchenOnly);
        SwitchActivePlayer(registry, game);
        SetCueStickVisibility(registry, false);
        game.currentGameState = GameplayState::FOUL;
    }
    else if (game.isTableOpen)
    {
        // Open table without a foul
        if (cat.solidsPocketed == 0 && cat.stripesPocketed == 0)
        {
            // Missed (or only spotted 8-ball on break) -> switch turns
            SwitchActivePlayer(registry, game);
            TransitionToPlayerTurnStart(registry, game);
        }
        else if (cat.solidsPocketed > 0 && cat.stripesPocketed > 0)
        {
            // Both groups pocketed on an open table! Let the shooter choose via popup.
            SetCueStickVisibility(registry, false);
            game.pendingDecision = PendingDecision::CHOOSE_GROUP;
            game.currentGameState = GameplayState::PLAYER_DECISION;
            TraceLog(LOG_INFO, "Rule: Both groups pocketed on open table. Awaiting player group choice.");
        }
        else
        {
            // Exactly one group was pocketed -> assign groups and keep turn
            BallGroup assigned = (cat.solidsPocketed > 0) ? BallGroup::SOLID : BallGroup::STRIPE;
            AssignPlayerGroups(registry, game.activePlayer, assigned);
            TransitionToPlayerTurnStart(registry, game);
        }
    }
    else
    {
        // Closed table without a foul
        if (cat.ownGroupPocketed > 0)
        {
            // Shooter legally pocketed at least one of their own balls -> keep turn
            TransitionToPlayerTurnStart(registry, game);
        }
        else
        {
            // No own balls pocketed (even if an opponent's ball fell in) -> switch turns
            SwitchActivePlayer(registry, game);
            TransitionToPlayerTurnStart(registry, game);
        }
    }

    // Always reset the TurnReport for the next shot
    report = TurnReport{};
}

RulesSystem::ShotCategorization RulesSystem::CategorizeShot(entt::registry& registry, const TurnReport& report, BallGroup shooterGroup)
{
    ShotCategorization cat{};

    for (entt::entity ballEnt : report.ballsPocketed)
    {
        if (!registry.valid(ballEnt) || !registry.all_of<BallComponent>(ballEnt)) continue;
        const auto& ball = registry.get<BallComponent>(ballEnt);

        if (ball.group == BallGroup::EIGHT)
        {
            cat.eightBallEntity = ballEnt;
            cat.eightBallPocketed = true;
            cat.eightBallPocket = ball.sunkInPocket;
        }
        else if (ball.group == BallGroup::SOLID)
        {
            cat.solidsPocketed++;
            if (shooterGroup == BallGroup::SOLID) cat.ownGroupPocketed++;
            else if (shooterGroup == BallGroup::STRIPE) cat.opponentGroupPocketed++;
        }
        else if (ball.group == BallGroup::STRIPE)
        {
            cat.stripesPocketed++;
            if (shooterGroup == BallGroup::STRIPE) cat.ownGroupPocketed++;
            else if (shooterGroup == BallGroup::SOLID) cat.opponentGroupPocketed++;
        }
    }

    for (entt::entity ballEnt : report.ballsDrivenOffTable)
    {
        if (!registry.valid(ballEnt) || !registry.all_of<BallComponent>(ballEnt)) continue;
        if (registry.get<BallComponent>(ballEnt).group == BallGroup::EIGHT)
        {
            cat.eightBallEntity = ballEnt;
            cat.eightBallDrivenOffTable = true;
        }
    }

    return cat;
}

FoulReason RulesSystem::EvaluateFouls(entt::registry& registry, const GameStateResource& game, const TurnReport& report, BallGroup shooterGroup)
{
    // 1. Cue ball pocketed or driven off the table
    if (report.cueBallSunk || report.cueBallDrivenOffTable)
    {
        TraceLog(LOG_INFO, "Rule Foul: Cue ball scratch / off table.");
        return FoulReason::SCRATCH;
    }

    // 2. Any object ball driven off the table
    if (!report.ballsDrivenOffTable.empty())
    {
        TraceLog(LOG_INFO, "Rule Foul: Object ball driven off the table.");
        return FoulReason::BALL_DRIVEN_OFF_TABLE;
    }

    // 3. Cue ball failed to contact any object ball
    if (report.firstBallHit == entt::null || !registry.valid(report.firstBallHit))
    {
        TraceLog(LOG_INFO, "Rule Foul: Cue ball failed to hit any ball.");
        return FoulReason::NO_BALL_CONTACTED;
    }

    // 4. First ball hit legality
    BallGroup hitGroup = registry.get<BallComponent>(report.firstBallHit).group;

    if (report.tableWasOpenAtStart)
    {
        // On an open table, any solid or stripe may be hit first, but NEVER the 8-ball
        if (hitGroup == BallGroup::EIGHT)
        {
            TraceLog(LOG_INFO, "Rule Foul: Hit 8-ball first on an open table.");
            return FoulReason::WRONG_BALL_FIRST;
        }
    }
    else
    {
        // On a closed table, required target is the 8-ball ONLY if shooter started the turn with 0 group balls left
        BallGroup requiredGroup = report.shooterWasOnEightBall ? BallGroup::EIGHT : shooterGroup;
        if (hitGroup != requiredGroup)
        {
            TraceLog(LOG_INFO, "Rule Foul: Hit wrong ball group first.");
            return FoulReason::WRONG_BALL_FIRST;
        }
    }

    return FoulReason::NONE;
}

bool RulesSystem::EvaluateEightBallOutcome(
    entt::registry& registry,
    GameStateResource& game,
    const TurnReport& report,
    const ShotCategorization& cat,
    FoulReason foul,
    std::vector<entt::entity>& outBallsToSpot)
{
    if (!cat.eightBallPocketed && !cat.eightBallDrivenOffTable)
    {
        return false; // 8-Ball stayed on the table; game continues
    }

    bool playerWon = false;
    bool playerLost = false;

    if (cat.eightBallDrivenOffTable)
    {
        TraceLog(LOG_INFO, "Game Over: 8-ball driven off the table. Shooter loses.");
        playerLost = true;
    }
    else if (cat.eightBallPocketed)
    {
        if (report.wasBreakShot)
        {
            if (game.gameRules == GameRuleType::LEAGUE)
            {
                // League Rules (BCA/WPA): 8-ball pocketed on the break is spotted on the foot spot
                TraceLog(LOG_INFO, "Rule: 8-ball pocketed on the break. Spotting 8-ball on foot spot.");
                outBallsToSpot.push_back(cat.eightBallEntity);
                return false; // Not terminal!
            }
            else
            {
                // Bar Rules: Making the 8-ball on the break wins unless accompanied by a foul
                if (foul != FoulReason::NONE) playerLost = true;
                else playerWon = true;
            }
        }
        else
        {
            // Normal (non-break) shot where 8-ball was pocketed
            if (!report.shooterWasOnEightBall)
            {
                TraceLog(LOG_INFO, "Game Over: 8-ball sunk before clearing group (or on same shot as last group ball).");
                playerLost = true;
            }
            else if (foul != FoulReason::NONE)
            {
                TraceLog(LOG_INFO, "Game Over: Foul committed while pocketing the 8-ball.");
                playerLost = true;
            }
            else if (cat.eightBallPocket != report.calledPocketAtStart)
            {
                TraceLog(LOG_INFO, "Game Over: 8-ball pocketed in wrong pocket (Called: %d, Sunk: %d).",
                         (int)report.calledPocketAtStart, (int)cat.eightBallPocket);
                playerLost = true;
            }
            else
            {
                TraceLog(LOG_INFO, "Game Won: 8-ball legally pocketed in called pocket!");
                playerWon = true;
            }
        }
    }

    if (playerWon || playerLost)
    {
        FinalizePocketedBall(registry, nullptr, cat.eightBallEntity);
        game.winningPlayer = playerWon ? game.activePlayer : GetFirstOpponentOfTeam(registry, registry.get<PlayerComponent>(game.activePlayer).team);
        game.isGameEnded = true;
        game.currentGameState = GameplayState::GAME_RESULT;
        SetCueStickVisibility(registry, false);
        return true;
    }

    return false;
}

void RulesSystem::PrepareCueBallForHand(entt::registry& registry, JPH::PhysicsSystem* pSystem, bool restrictToKitchen)
{
    auto& game = registry.ctx().get<GameStateResource>();
    game.restrictBallInHandToKitchen = restrictToKitchen;
    game.ballInHandPos = { TableConstants::HEAD_STRING_X, TableConstants::BALL_REST_Y, 0.0f };

    auto view = registry.view<BallComponent, PhysicsComponent, TransformComponent, RenderComponent>();
    auto& bi = pSystem->GetBodyInterface();

    for (auto entity : view)
    {
        if (view.get<BallComponent>(entity).group == BallGroup::CUE)
        {
            auto& phys = view.get<PhysicsComponent>(entity);
            auto& trans = view.get<TransformComponent>(entity);
            auto& render = view.get<RenderComponent>(entity);

            // Crucial: remove PocketedTag / RespawnTag so the cue ball can scratch again in the future
            if (registry.all_of<PocketedTag>(entity)) registry.remove<PocketedTag>(entity);
            if (registry.all_of<RespawnTag>(entity)) registry.remove<RespawnTag>(entity);

            // Put cue ball on SENSOR layer and deactivate it while in-hand so moving the mouse
            // never physically collides with or scatters object balls on the table
            bi.SetObjectLayer(phys.bodyID, Layers::SENSOR);
            bi.SetLinearVelocity(phys.bodyID, JPH::Vec3::sZero());
            bi.SetAngularVelocity(phys.bodyID, JPH::Vec3::sZero());
            bi.SetPositionAndRotation(
                phys.bodyID,
                JPH::Vec3(game.ballInHandPos.x, game.ballInHandPos.y, game.ballInHandPos.z),
                JPH::Quat::sIdentity(),
                JPH::EActivation::DontActivate
            );
            bi.DeactivateBody(phys.bodyID);

            trans.position = game.ballInHandPos;
            render.isVisible = true;
            break;
        }
    }
}

void RulesSystem::FinalizePocketedBall(entt::registry& registry, JPH::PhysicsSystem* pSystem, entt::entity inBall)
{
    if (!registry.valid(inBall)) return;

    auto& game = registry.ctx().get<GameStateResource>();
    auto& ballComp = registry.get<BallComponent>(inBall);
    auto& phys = registry.get<PhysicsComponent>(inBall);
    auto& render = registry.get<RenderComponent>(inBall);

    // Keep PocketedTag attached so CountRemainingBallsForGroup knows this ball is out of play
    if (!registry.all_of<PocketedTag>(inBall))
    {
        registry.emplace<PocketedTag>(inBall);
    }
    if (registry.all_of<RespawnTag>(inBall))
    {
        registry.remove<RespawnTag>(inBall);
    }

    game.ballsSunk.push_back(ballComp.number);

    // Credit ball to the player who owns that group (or active player if still open)
    auto playerView = registry.view<PlayerComponent>();
    bool credited = false;
    for (auto pEnt : playerView)
    {
        auto& pComp = playerView.get<PlayerComponent>(pEnt);
        if (pComp.playerGroup != BallGroup::UNKNOWN && pComp.playerGroup == ballComp.group)
        {
            pComp.ballsSunk.push_back(ballComp.number);
            credited = true;
            break;
        }
    }
    if (!credited && registry.valid(game.activePlayer))
    {
        registry.get<PlayerComponent>(game.activePlayer).ballsSunk.push_back(ballComp.number);
    }

    if (pSystem != nullptr)
    {
        auto& bi = pSystem->GetBodyInterface();
        bi.SetObjectLayer(phys.bodyID, Layers::SENSOR);
        bi.SetLinearVelocity(phys.bodyID, JPH::Vec3::sZero());
        bi.SetAngularVelocity(phys.bodyID, JPH::Vec3::sZero());
        bi.SetPositionAndRotation(phys.bodyID, JPH::Vec3(0.0f, -50.0f, 0.0f), JPH::Quat::sIdentity(), JPH::EActivation::DontActivate);
        bi.DeactivateBody(phys.bodyID);
    }

    render.isVisible = false;
}

void RulesSystem::SpotBallsOnLongString(entt::registry& registry, JPH::PhysicsSystem* pSystem, std::vector<entt::entity>& ballsToSpot)
{
    // League Rule: Multiple spotted balls are placed in ascending numerical order
    std::sort(ballsToSpot.begin(), ballsToSpot.end(), [&](entt::entity a, entt::entity b) {
        return registry.get<BallComponent>(a).number < registry.get<BallComponent>(b).number;
    });

    auto& bi = pSystem->GetBodyInterface();

    for (entt::entity ballEnt : ballsToSpot)
    {
        if (!registry.valid(ballEnt)) continue;

        if (registry.all_of<PocketedTag>(ballEnt)) registry.remove<PocketedTag>(ballEnt);
        if (registry.all_of<RespawnTag>(ballEnt)) registry.remove<RespawnTag>(ballEnt);

        Vector3 spotPos = FindSpotPositionOnLongString(registry, ballEnt);

        auto& phys = registry.get<PhysicsComponent>(ballEnt);
        auto& trans = registry.get<TransformComponent>(ballEnt);
        auto& render = registry.get<RenderComponent>(ballEnt);
        auto& ballComp = registry.get<BallComponent>(ballEnt);

        ballComp.sunkInPocket = PocketLocation::NA;
        trans.position = spotPos;
        trans.rotation = QuaternionIdentity();
        render.isVisible = true;

        bi.SetObjectLayer(phys.bodyID, Layers::BALLS);
        bi.SetLinearVelocity(phys.bodyID, JPH::Vec3::sZero());
        bi.SetAngularVelocity(phys.bodyID, JPH::Vec3::sZero());
        bi.SetPositionAndRotation(
            phys.bodyID,
            JPH::Vec3(spotPos.x, spotPos.y, spotPos.z),
            JPH::Quat::sIdentity(),
            JPH::EActivation::Activate
        );

        TraceLog(LOG_INFO, "Spotted ball #%d at (%.2f, %.2f, %.2f)", ballComp.number, spotPos.x, spotPos.y, spotPos.z);
    }
}

Vector3 RulesSystem::FindSpotPositionOnLongString(entt::registry& registry, entt::entity ballBeingSpotted)
{
    constexpr float minSeparation = (TableConstants::BALL_RADIUS * 2.0f) + 0.005f; // 0.485f
    constexpr float minSepSq = minSeparation * minSeparation;

    auto ballView = registry.view<BallComponent, TransformComponent, RenderComponent>();

    auto isOverlappingAnyBall = [&](float candidateX, float& outBlockingX, float& outBlockingZ) -> bool
    {
        for (auto otherEnt : ballView)
        {
            if (otherEnt == ballBeingSpotted) continue;
            if (registry.all_of<PocketedTag>(otherEnt)) continue;
            if (!ballView.get<RenderComponent>(otherEnt).isVisible) continue;

            const Vector3& pos = ballView.get<TransformComponent>(otherEnt).position;
            float dx = candidateX - pos.x;
            float dz = TableConstants::FOOT_SPOT_Z - pos.z;
            if ((dx * dx) + (dz * dz) < minSepSq)
            {
                outBlockingX = pos.x;
                outBlockingZ = pos.z;
                return true;
            }
        }
        return false;
    };

    // 1. Search from the Foot Spot (-6.5f) toward the Foot Rail (-12.4f) along Z = 0
    float candidateX = TableConstants::FOOT_SPOT_X;
    float blockX = 0.0f, blockZ = 0.0f;
    int safetyIterations = 0;

    while (isOverlappingAnyBall(candidateX, blockX, blockZ) && safetyIterations < 32)
    {
        float dzSq = blockZ * blockZ;
        float pushDist = std::sqrt(std::max(0.0f, minSepSq - dzSq));
        candidateX = std::min(candidateX - 0.01f, blockX - pushDist);
        safetyIterations++;
    }

    if (candidateX >= TableConstants::PLAY_MIN_X)
    {
        return { candidateX, TableConstants::BALL_REST_Y, TableConstants::FOOT_SPOT_Z };
    }

    // 2. Fallback: If the line behind the foot spot is full, spot in front of the foot spot (+X direction)
    candidateX = TableConstants::FOOT_SPOT_X;
    safetyIterations = 0;
    while (isOverlappingAnyBall(candidateX, blockX, blockZ) && safetyIterations < 32)
    {
        float dzSq = blockZ * blockZ;
        float pushDist = std::sqrt(std::max(0.0f, minSepSq - dzSq));
        candidateX = std::max(candidateX + 0.01f, blockX + pushDist);
        safetyIterations++;
    }

    return { candidateX, TableConstants::BALL_REST_Y, TableConstants::FOOT_SPOT_Z };
}

// void RulesSystem::SwitchActivePlayer(entt::registry& registry, GameStateResource& game)
// {
//     entt::entity nextPlayer = GetOpponent(registry, game.activePlayer);
//     if (nextPlayer != entt::null)
//     {
//         game.activePlayer = nextPlayer;
//         TraceLog(LOG_INFO, "Turn Switch: Active player is now %s", registry.get<PlayerComponent>(nextPlayer).name);
//     }
// }

// entt::entity RulesSystem::GetOpponent(entt::registry& registry, entt::entity playerEnt)
// {
//     auto view = registry.view<PlayerComponent>();
//     for (auto entity : view)
//     {
//         if (entity != playerEnt) return entity;
//     }
//     return playerEnt;
// }

// void RulesSystem::AssignPlayerGroups(entt::registry& registry, entt::entity choosingPlayer, BallGroup chosenGroup)
// {
//     auto& game = registry.ctx().get<GameStateResource>();
//     BallGroup opponentGroup = (chosenGroup == BallGroup::SOLID) ? BallGroup::STRIPE : BallGroup::SOLID;

//     auto view = registry.view<PlayerComponent>();
//     for (auto entity : view)
//     {
//         auto& pComp = view.get<PlayerComponent>(entity);
//         pComp.playerGroup = (entity == choosingPlayer) ? chosenGroup : opponentGroup;
//         pComp.ballsSunk.clear();

//         // Sync any balls already pocketed on the break/open table into the matching player's HUD tray
//         for (int sunkBallNum : game.ballsSunk)
//         {
//             BallGroup sunkGroup = (sunkBallNum >= 1 && sunkBallNum <= 7) ? BallGroup::SOLID :
//                                   (sunkBallNum >= 9 && sunkBallNum <= 15) ? BallGroup::STRIPE : BallGroup::EIGHT;
//             if (sunkGroup == pComp.playerGroup)
//             {
//                 pComp.ballsSunk.push_back(sunkBallNum);
//             }
//         }
//     }

//     game.isTableOpen = false;
//     TraceLog(LOG_INFO, "Rule: Table is now closed. %s assigned group %d.",
//              registry.get<PlayerComponent>(choosingPlayer).name, (int)chosenGroup);
// }

int RulesSystem::CountRemainingBallsForGroup(entt::registry& registry, BallGroup group)
{
    if (group != BallGroup::SOLID && group != BallGroup::STRIPE) return 7;

    int remaining = 0;
    auto view = registry.view<BallComponent>();
    for (auto entity : view)
    {
        if (view.get<BallComponent>(entity).group == group && !registry.all_of<PocketedTag>(entity))
        {
            remaining++;
        }
    }
    return remaining;
}

void RulesSystem::TransitionToPlayerTurnStart(entt::registry& registry, GameStateResource& game)
{
    auto& activePlayerComp = registry.get<PlayerComponent>(game.activePlayer);

    // If the table is closed and the active player has cleared all balls of their group,
    // they must call a pocket for the 8-ball before aiming!
    if (!game.isTableOpen && CountRemainingBallsForGroup(registry, activePlayerComp.playerGroup) == 0)
    {
        game.calledPocket = PocketLocation::NA;
        game.pendingDecision = PendingDecision::CALL_POCKET;
        game.currentGameState = GameplayState::PLAYER_DECISION;
        SetCueStickVisibility(registry, false);
        TraceLog(LOG_INFO, "Player %s is on the 8-ball and must call a pocket.", activePlayerComp.name);
    }
    else
    {
        game.pendingDecision = PendingDecision::NONE;
        game.currentGameState = GameplayState::AIMING;
        SetCueStickVisibility(registry, true);
    }
}

void RulesSystem::SetCueStickVisibility(entt::registry& registry, bool visible)
{
    auto view = registry.view<CueStickComponent, RenderComponent>();
    for (auto entity : view)
    {
        view.get<RenderComponent>(entity).isVisible = visible;
    }
}

void RulesSystem::ResetRack(entt::registry& registry, PhysicsSetup* setup)
{
    auto& game = registry.ctx().get<GameStateResource>();
    auto& report = registry.ctx().get<TurnReport>();
    auto& bi = setup->GetSystem()->GetBodyInterface();

    report = TurnReport{};
    game.currentGameState = GameplayState::AIMING;
    game.pendingDecision = PendingDecision::NONE;
    game.lastFoulReason = FoulReason::NONE;
    game.isBreakShot = true;
    game.isTableOpen = true;
    game.isGameEnded = false;
    game.calledPocket = PocketLocation::NA;
    game.winningPlayer = entt::null;
    game.ballsSunk.clear();
    if (!game.activePlayers.empty())
    {
        game.activePlayer = game.activePlayers[0];
    }

    for (entt::entity pEnt : game.activePlayers)
    {
        auto& pComp = registry.get<PlayerComponent>(pEnt);
        pComp.playerGroup = BallGroup::UNKNOWN;
        pComp.ballsSunk.clear();
    }

    // Standard WPA 8-ball rack order: 8-ball in the center of row 2 (index 4),
    // opposite groups on the two back corners (indices 10 and 14)
    const int rackOrder[15] = {
        1,
        9, 2,
        10, 8, 3,
        11, 4, 12, 5,
        6, 13, 14, 7, 15
    };

    float spacing = (TableConstants::BALL_RADIUS * 2.0f) + 0.005f;
    float rowHeight = spacing * 0.866025f;
    float startX = TableConstants::FOOT_SPOT_X;
    float tableY = TableConstants::BALL_REST_Y;

    Vector3 ballPositions[16];
    ballPositions[0] = { TableConstants::HEAD_STRING_X, tableY, 0.0f };

    int idx = 0;
    for (int row = 0; row < 5; ++row)
    {
        float startZ = -((row * spacing) / 2.0f);
        for (int col = 0; col <= row; ++col)
        {
            int bNum = rackOrder[idx++];
            ballPositions[bNum] = { startX - (row * rowHeight), tableY, startZ + (col * spacing) };
        }
    }

    auto ballView = registry.view<BallComponent, PhysicsComponent, TransformComponent, RenderComponent>();
    for (auto entity : ballView)
    {
        auto& ballComp = ballView.get<BallComponent>(entity);
        auto& phys = ballView.get<PhysicsComponent>(entity);
        auto& trans = ballView.get<TransformComponent>(entity);
        auto& render = ballView.get<RenderComponent>(entity);

        if (registry.all_of<PocketedTag>(entity)) registry.remove<PocketedTag>(entity);
        if (registry.all_of<RespawnTag>(entity)) registry.remove<RespawnTag>(entity);

        ballComp.sunkInPocket = PocketLocation::NA;
        Vector3 targetPos = ballPositions[ballComp.number];

        trans.position = targetPos;
        trans.rotation = QuaternionIdentity();
        render.isVisible = true;
        render.tint = WHITE;

        bi.SetObjectLayer(phys.bodyID, Layers::BALLS);
        bi.SetLinearVelocity(phys.bodyID, JPH::Vec3::sZero());
        bi.SetAngularVelocity(phys.bodyID, JPH::Vec3::sZero());
        bi.SetPositionAndRotation(
            phys.bodyID,
            JPH::Vec3(targetPos.x, targetPos.y, targetPos.z),
            JPH::Quat::sIdentity(),
            JPH::EActivation::Activate
        );
    }

    SetCueStickVisibility(registry, true);
}

void RulesSystem::ConfigureMatchPlayers(entt::registry& registry, PhysicsSetup* setup)
{
    auto& game = registry.ctx().get<GameStateResource>();

    // Destroy previous player entities and rebuild from game.lobbySlots[0..3]
    for (entt::entity oldPlayer : game.activePlayers)
    {
        if (registry.valid(oldPlayer)) registry.destroy(oldPlayer);
    }
    game.activePlayers.clear();

    int nextPlayerID = 1;
    for (int i = 0; i < 4; ++i)
    {
        const auto& slot = game.lobbySlots[i];
        if (!slot.isOccupied) continue;

        entt::entity pEnt = registry.create();
        registry.emplace<PlayerComponent>(
            pEnt,
            slot.name,
            nextPlayerID++,
            slot.assignedPeerID,
            BallGroup::UNKNOWN,
            !slot.isAI,
            slot.team,
            slot.aiDifficulty
        );
        game.activePlayers.push_back(pEnt);
    }

    ResetRack(registry, setup);
}

void RulesSystem::SwitchActivePlayer(entt::registry& registry, GameStateResource& game)
{
    // Switch active team (0 <-> 1) and rotate to the next teammate on that team
    game.currentTeamIndex = 1 - game.currentTeamIndex;
    TeamID targetTeam = (game.currentTeamIndex == 0) ? TeamID::TEAM_1 : TeamID::TEAM_2;

    std::vector<entt::entity> teamMembers;
    for (entt::entity pEnt : game.activePlayers)
    {
        if (registry.valid(pEnt) && registry.get<PlayerComponent>(pEnt).team == targetTeam)
        {
            teamMembers.push_back(pEnt);
        }
    }

    if (!teamMembers.empty())
    {
        int memberIdx = game.teamMemberTurnIndex[game.currentTeamIndex] % (int)teamMembers.size();
        game.teamMemberTurnIndex[game.currentTeamIndex]++;
        game.activePlayer = teamMembers[memberIdx];
        TraceLog(LOG_INFO, "Turn Switch: Active player is now %s (Team %d)",
                 registry.get<PlayerComponent>(game.activePlayer).name, game.currentTeamIndex + 1);
    }
}

entt::entity RulesSystem::GetFirstOpponentOfTeam(entt::registry& registry, TeamID shooterTeam)
{
    auto& game = registry.ctx().get<GameStateResource>();
    for (entt::entity pEnt : game.activePlayers)
    {
        if (registry.valid(pEnt) && registry.get<PlayerComponent>(pEnt).team != shooterTeam)
        {
            return pEnt;
        }
    }
    return game.activePlayer;
}

void RulesSystem::AssignPlayerGroups(entt::registry& registry, entt::entity choosingPlayer, BallGroup chosenGroup)
{
    auto& game = registry.ctx().get<GameStateResource>();
    TeamID choosingTeam = registry.get<PlayerComponent>(choosingPlayer).team;
    BallGroup opponentGroup = (chosenGroup == BallGroup::SOLID) ? BallGroup::STRIPE : BallGroup::SOLID;

    for (entt::entity entity : game.activePlayers)
    {
        if (!registry.valid(entity)) continue;
        auto& pComp = registry.get<PlayerComponent>(entity);
        pComp.playerGroup = (pComp.team == choosingTeam) ? chosenGroup : opponentGroup;
        pComp.ballsSunk.clear();

        for (int sunkBallNum : game.ballsSunk)
        {
            BallGroup sunkGroup = (sunkBallNum >= 1 && sunkBallNum <= 7) ? BallGroup::SOLID :
                                  (sunkBallNum >= 9 && sunkBallNum <= 15) ? BallGroup::STRIPE : BallGroup::EIGHT;
            if (sunkGroup == pComp.playerGroup)
            {
                pComp.ballsSunk.push_back(sunkBallNum);
            }
        }
    }

    game.isTableOpen = false;
}
