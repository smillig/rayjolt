#include "InputSystem.h"
#include "RulesSystem.h"
#include "../Components/GenericComponents.h"
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
// #include <Jolt/Physics/Collision/ObjectLayer.h>
#include "../../Config/PhysicsSetup.h"
#include "raylib.h"
#include "raymath.h"
#include <cmath>

void InputSystem::Update(entt::registry& registry, JPH::PhysicsSystem* pSystem, Camera& camera, uint32_t localPeerID) 
{
    auto& game = registry.ctx().get<GameStateResource>();
    if (game.isGamePaused || game.currentGameState == GameplayState::MENU ||
        game.disconnectedSlotIndex >= 0 || game.clientLostConnection)
    {
        return;
    }

    HandleCamera(registry, camera);

    auto cueBallView = registry.view<TransformComponent, BallComponent>();
    auto cueStickView = registry.view<CueStickComponent, TransformComponent, RenderComponent>();

    entt::entity cueBallEnt = entt::null;
    for (auto entity : cueBallView)
    {
        if (cueBallView.get<BallComponent>(entity).group == BallGroup::CUE)
        {
            cueBallEnt = entity;
            break;
        }
    }
    if (cueBallEnt == entt::null) return;

    // ALWAYS update the cue stick's 3D position & rotation around the cue ball (even for spectators!)
    auto updateCueStickTransform = [&]() {
        Vector3 ballPos = cueBallView.get<TransformComponent>(cueBallEnt).position;
        float pitchAngle = 15.0f * DEG2RAD;
        for (auto entity : cueStickView)
        {
            auto& cueStick = cueStickView.get<CueStickComponent>(entity);
            auto& cueStickTf = cueStickView.get<TransformComponent>(entity);
            auto& cueStickRen = cueStickView.get<RenderComponent>(entity);

            cueStickRen.isVisible = (game.currentGameState == GameplayState::AIMING ||
                                     game.currentGameState == GameplayState::SHOOTING);

            float totalOffset = 0.5f + (cueStick.power * 2.0f);
            Vector3 dir = {
                std::cos(cueStick.rotation) * std::cos(pitchAngle),
                std::sin(pitchAngle),
                std::sin(cueStick.rotation) * std::cos(pitchAngle)
            };
            cueStickTf.position = Vector3Add(ballPos, Vector3Scale(dir, totalOffset));
            Vector3 lookAtDir = Vector3Normalize(Vector3Subtract(ballPos, cueStickTf.position));
            cueStickTf.rotation = QuaternionFromVector3ToVector3(Vector3{ 0, -1, 0 }, lookAtDir);
        }
    };

    updateCueStickTransform();

    if (!registry.valid(game.activePlayer) || !registry.all_of<PlayerComponent>(game.activePlayer)) return;
    const auto& activePlayer = registry.get<PlayerComponent>(game.activePlayer);

    // If spectating an AI or remote LAN player, we've updated the visual stick transform above; stop here
    if (!activePlayer.isHumanPlayer) return;
    if (game.matchMode == MatchMode::LAN_MULTIPLAYER && activePlayer.networkPeerID != localPeerID) return;

    if (game.currentGameState == GameplayState::FOUL)
    {
        HandleBallInHand(registry, pSystem, camera);
        return;
    }

    if (game.currentGameState == GameplayState::PLAYER_DECISION)
    {
        if (game.pendingDecision == PendingDecision::CALL_POCKET)
        {
            HandlePocketSelection(registry, camera);
        }
        return;
    }

    if (game.currentGameState != GameplayState::AIMING && game.currentGameState != GameplayState::SHOOTING)
    {
        return;
    }

    const auto& binds = registry.ctx().get<InputBindingsResource>();
    float dt = GetFrameTime();
    bool hasGamepad = IsGamepadAvailable(binds.gamepadIndex);
    int touchCount = GetTouchPointCount();

    for (auto entity : cueStickView)
    {
        auto& cueStick = cueStickView.get<CueStickComponent>(entity);
        auto& cueStickRen = cueStickView.get<RenderComponent>(entity);

        if (game.currentGameState == GameplayState::AIMING)
        {
            if (IsMouseButtonDown(binds.mouseAimButton) && touchCount == 0)
            {
                cueStick.rotation += GetMouseDelta().x * 0.01f * binds.aimSensitivity;
            }
            if (IsKeyDown(binds.keyAimLeft))  cueStick.rotation -= 1.2f * dt * binds.aimSensitivity;
            if (IsKeyDown(binds.keyAimRight)) cueStick.rotation += 1.2f * dt * binds.aimSensitivity;

            if (hasGamepad)
            {
                float axisX = GetGamepadAxisMovement(binds.gamepadIndex, GAMEPAD_AXIS_LEFT_X);
                if (std::fabs(axisX) > 0.15f) cueStick.rotation += axisX * 1.8f * dt * binds.aimSensitivity;
                if (IsGamepadButtonDown(binds.gamepadIndex, GAMEPAD_BUTTON_LEFT_FACE_LEFT))  cueStick.rotation -= 0.4f * dt;
                if (IsGamepadButtonDown(binds.gamepadIndex, GAMEPAD_BUTTON_LEFT_FACE_RIGHT)) cueStick.rotation += 0.4f * dt;
            }

            if (touchCount == 1)
            {
                Vector2 tPos = GetTouchPosition(0);
                if (prevTouchPos.x != 0.0f || prevTouchPos.y != 0.0f)
                {
                    cueStick.rotation += (tPos.x - prevTouchPos.x) * 0.008f * binds.aimSensitivity;
                }
                prevTouchPos = tPos;
            }
            else prevTouchPos = { 0.0f, 0.0f };

            bool startShoot = IsMouseButtonPressed(binds.mouseShootButton) ||
                              IsKeyPressed(binds.keyShootHold) ||
                              (hasGamepad && IsGamepadButtonPressed(binds.gamepadIndex, GAMEPAD_BUTTON_RIGHT_FACE_DOWN));

            if (startShoot)
            {
                cueStick.power = 0.0f;
                cueStick.powerDirection = 1.0f;
                game.currentGameState = GameplayState::SHOOTING;
            }
        }

        if (game.currentGameState == GameplayState::SHOOTING)
        {
            cueStick.power += dt * 1.5f * cueStick.powerDirection;
            if (cueStick.power >= 1.0f) { cueStick.power = 1.0f; cueStick.powerDirection = -1.0f; }
            else if (cueStick.power <= 0.0f) { cueStick.power = 0.0f; cueStick.powerDirection = 1.0f; }

            bool releaseShoot = IsMouseButtonReleased(binds.mouseShootButton) ||
                                IsKeyReleased(binds.keyShootHold) ||
                                (hasGamepad && IsGamepadButtonReleased(binds.gamepadIndex, GAMEPAD_BUTTON_RIGHT_FACE_DOWN));

            if (releaseShoot)
            {
                ExecuteShot(registry, pSystem, entity, cueBallEnt);
                game.currentGameState = GameplayState::RESOLVING;
                cueStickRen.isVisible = false;
                cueStick.power = 0.0f;
                cueStick.powerDirection = 1.0f;
            }
        }
    }

    updateCueStickTransform();
}

void InputSystem::HandleCamera(entt::registry& registry, Camera& camera)
{
    const auto& binds = registry.ctx().get<InputBindingsResource>();
    float dt = GetFrameTime();
    int touchCount = GetTouchPointCount();

    // 1. Mouse Orbit & Wheel Zoom
    if (IsMouseButtonDown(binds.mouseOrbitButton) && touchCount == 0)
    {
        Vector2 delta = GetMouseDelta();
        CameraYaw(&camera, -delta.x * 0.5f * dt, true);
        CameraPitch(&camera, delta.y * 0.5f * dt, true, true, false);
    }

    float wheel = GetMouseWheelMove();
    if (wheel != 0.0f)
    {
        CameraMoveToTarget(&camera, -wheel * 20.0f * dt);
    }

    // 2. Gamepad Right Stick Orbit & Shoulder Zoom
    if (IsGamepadAvailable(binds.gamepadIndex))
    {
        float rx = GetGamepadAxisMovement(binds.gamepadIndex, GAMEPAD_AXIS_RIGHT_X);
        float ry = GetGamepadAxisMovement(binds.gamepadIndex, GAMEPAD_AXIS_RIGHT_Y);
        if (std::fabs(rx) > 0.15f) CameraYaw(&camera, -rx * 2.0f * dt, true);
        if (std::fabs(ry) > 0.15f) CameraPitch(&camera, -ry * 1.5f * dt, true, true, false);

        if (IsGamepadButtonDown(binds.gamepadIndex, GAMEPAD_BUTTON_LEFT_TRIGGER_1))
            CameraMoveToTarget(&camera, 12.0f * dt);
        if (IsGamepadButtonDown(binds.gamepadIndex, GAMEPAD_BUTTON_RIGHT_TRIGGER_1))
            CameraMoveToTarget(&camera, -12.0f * dt);
    }

    // 3. Touchscreen 2-Finger Pinch Zoom
    if (touchCount >= 2)
    {
        Vector2 t0 = GetTouchPosition(0);
        Vector2 t1 = GetTouchPosition(1);
        float pinchDist = Vector2Distance(t0, t1);
        if (prevPinchDist > 0.0f)
        {
            float diff = pinchDist - prevPinchDist;
            CameraMoveToTarget(&camera, -diff * 0.05f);
        }
        prevPinchDist = pinchDist;
    }
    else
    {
        prevPinchDist = 0.0f;
    }
}

void InputSystem::ExecuteShot(entt::registry& registry, JPH::PhysicsSystem* pSystem, entt::entity cueStickEnt, entt::entity hitBall)
{
    if (hitBall == entt::null) return;

    auto& game = registry.ctx().get<GameStateResource>();
    auto& report = registry.ctx().get<TurnReport>();
    const auto& activePlayerComp = registry.get<PlayerComponent>(game.activePlayer);

    report = TurnReport{};
    report.wasBreakShot = game.isBreakShot;
    report.tableWasOpenAtStart = game.isTableOpen;
    report.calledPocketAtStart = game.calledPocket;
    report.shooterWasOnEightBall = (!game.isTableOpen &&
        RulesSystem::CountRemainingBallsForGroup(registry, activePlayerComp.playerGroup) == 0);

    auto view = registry.view<PhysicsComponent, BallComponent>();
    auto view2 = registry.view<CueStickComponent>();
    if (view.get<BallComponent>(hitBall).group == BallGroup::CUE) 
    {
        auto& phys = view.get<PhysicsComponent>(hitBall);
        auto& cueStick = view2.get<CueStickComponent>(cueStickEnt);

        float finalPower = std::clamp(cueStick.power, 0.05f, 1.0f);
        Vector3 dir = { -std::cos(cueStick.rotation), 0.0f, -std::sin(cueStick.rotation) };
        JPH::Vec3 impulse(dir.x * finalPower * 100.0f, 0.0f, dir.z * finalPower * 100.0f);

        auto& bi = pSystem->GetBodyInterface();
        bi.SetObjectLayer(phys.bodyID, Layers::BALLS);
        bi.ActivateBody(phys.bodyID);
        bi.AddImpulse(phys.bodyID, impulse);

        registry.ctx().get<AudioStateResource>().PlaySFX(SoundEffectType::CUE_HIT, finalPower);
        game.localShotJustFired = true;
        game.lastShotRotation = cueStick.rotation;
        game.lastShotPower = finalPower;
    }
}

void InputSystem::HandleBallInHand(entt::registry& registry, JPH::PhysicsSystem* pSystem, Camera& camera)
{
    auto& game = registry.ctx().get<GameStateResource>();
    const auto& binds = registry.ctx().get<InputBindingsResource>();
    auto view = registry.view<BallComponent, PhysicsComponent, TransformComponent, RenderComponent>();

    entt::entity cueBall = entt::null;
    for (auto e : view)
    {
        if (view.get<BallComponent>(e).group == BallGroup::CUE) { cueBall = e; break; }
    }
    if (cueBall == entt::null) return;

    Vector3 targetPos = game.ballInHandPos;
    bool hasGamepad = IsGamepadAvailable(binds.gamepadIndex);
    float dt = GetFrameTime();

    // Gamepad Left Stick moves Ball-in-Hand directly; otherwise raycast from Mouse/Touch
    if (hasGamepad && (std::fabs(GetGamepadAxisMovement(binds.gamepadIndex, GAMEPAD_AXIS_LEFT_X)) > 0.15f ||
                       std::fabs(GetGamepadAxisMovement(binds.gamepadIndex, GAMEPAD_AXIS_LEFT_Y)) > 0.15f))
    {
        targetPos.x += GetGamepadAxisMovement(binds.gamepadIndex, GAMEPAD_AXIS_LEFT_X) * 8.0f * dt;
        targetPos.z += GetGamepadAxisMovement(binds.gamepadIndex, GAMEPAD_AXIS_LEFT_Y) * 8.0f * dt;
    }
    else if (Vector2LengthSqr(GetMouseDelta()) > 0.01f || GetTouchPointCount() > 0)
    {
        Vector2 pointerPos = (GetTouchPointCount() > 0) ? GetTouchPosition(0) : GetMousePosition();
        Ray mouseRay = GetScreenToWorldRay(pointerPos, camera);
        JPH::RVec3 rayOrigin(mouseRay.position.x, mouseRay.position.y, mouseRay.position.z);
        JPH::Vec3 rayDir(mouseRay.direction.x * 200.0f, mouseRay.direction.y * 200.0f, mouseRay.direction.z * 200.0f);
        JPH::RRayCast joltRay{ rayOrigin, rayDir };

        JPH::RayCastResult hit;
        SlateOnlyLayerFilter slateFilter;
        if (pSystem->GetNarrowPhaseQuery().CastRay(joltRay, hit, {}, slateFilter))
        {
            JPH::RVec3 hitPoint = joltRay.GetPointOnRay(hit.mFraction);
            targetPos.x = (float)hitPoint.GetX();
            targetPos.z = (float)hitPoint.GetZ();
        }
        else if (std::fabs(mouseRay.direction.y) > 0.0001f)
        {
            float distance = (TableConstants::SLATE_TOP_Y - mouseRay.position.y) / mouseRay.direction.y;
            if (distance > 0.0f)
            {
                Vector3 planeHit = Vector3Add(mouseRay.position, Vector3Scale(mouseRay.direction, distance));
                targetPos.x = planeHit.x;
                targetPos.z = planeHit.z;
            }
        }
    }

    float minX = game.restrictBallInHandToKitchen ? TableConstants::HEAD_STRING_X : TableConstants::PLAY_MIN_X;
    targetPos.x = Clamp(targetPos.x, minX, TableConstants::PLAY_MAX_X);
    targetPos.z = Clamp(targetPos.z, TableConstants::PLAY_MIN_Z, TableConstants::PLAY_MAX_Z);
    targetPos.y = TableConstants::BALL_REST_Y;

    bool validPlacement = IsCueBallPositionValid(registry, cueBall, targetPos);
    game.ballInHandPos = targetPos;
    game.isBallInHandValid = validPlacement;

    auto& phys = view.get<PhysicsComponent>(cueBall);
    auto& trans = view.get<TransformComponent>(cueBall);
    auto& render = view.get<RenderComponent>(cueBall);
    auto& bi = pSystem->GetBodyInterface();

    trans.position = targetPos;
    render.isVisible = true;
    render.tint = validPlacement ? WHITE : RED;

    bi.SetObjectLayer(phys.bodyID, Layers::SENSOR);
    bi.SetLinearVelocity(phys.bodyID, JPH::Vec3::sZero());
    bi.SetAngularVelocity(phys.bodyID, JPH::Vec3::sZero());
    bi.SetPositionAndRotation(phys.bodyID, JPH::Vec3(targetPos.x, targetPos.y, targetPos.z), JPH::Quat::sIdentity(), JPH::EActivation::DontActivate);

    bool confirmPlace = IsMouseButtonPressed(binds.mouseShootButton) ||
                        IsKeyPressed(binds.keyShootHold) ||
                        (hasGamepad && IsGamepadButtonPressed(binds.gamepadIndex, GAMEPAD_BUTTON_RIGHT_FACE_DOWN));

    if (confirmPlace && validPlacement)
    {
        render.tint = WHITE;
        bi.SetObjectLayer(phys.bodyID, Layers::BALLS);
        bi.SetPositionAndRotation(phys.bodyID, JPH::Vec3(targetPos.x, targetPos.y, targetPos.z), JPH::Quat::sIdentity(), JPH::EActivation::Activate);
        bi.SetLinearVelocity(phys.bodyID, JPH::Vec3::sZero());
        bi.SetAngularVelocity(phys.bodyID, JPH::Vec3::sZero());

        game.localBallInHandConfirmed = true;
        RulesSystem::TransitionToPlayerTurnStart(registry, game);
    }
}

bool InputSystem::IsCueBallPositionValid(entt::registry& registry, entt::entity cueBallEnt, Vector3 candidatePos) const
{
    constexpr float minDist = (TableConstants::BALL_RADIUS * 2.0f) + 0.01f;
    constexpr float minDistSq = minDist * minDist;

    auto ballView = registry.view<BallComponent, TransformComponent, RenderComponent>();
    for (auto entity : ballView)
    {
        if (entity == cueBallEnt) continue;
        if (registry.all_of<PocketedTag>(entity)) continue;
        if (!ballView.get<RenderComponent>(entity).isVisible) continue;

        const Vector3& otherPos = ballView.get<TransformComponent>(entity).position;
        if (Vector3DistanceSqr(candidatePos, otherPos) < minDistSq) return false;
    }
    return true;
}

void InputSystem::HandlePocketSelection(entt::registry& registry, Camera& camera)
{
    auto& game = registry.ctx().get<GameStateResource>();
    const auto& binds = registry.ctx().get<InputBindingsResource>();
    auto markerView = registry.view<PocketMarkerComponent, TransformComponent, RenderComponent>();
    auto pocketView = registry.view<PocketComponent, TransformComponent>();

    std::vector<entt::entity> pockets(pocketView.begin(), pocketView.end());
    if (pockets.empty()) return;

    bool hasGamepad = IsGamepadAvailable(binds.gamepadIndex);
    if (hasGamepad)
    {
        if (IsGamepadButtonPressed(binds.gamepadIndex, GAMEPAD_BUTTON_LEFT_FACE_LEFT))
            gamepadPocketCycleIdx = (gamepadPocketCycleIdx + (int)pockets.size() - 1) % (int)pockets.size();
        if (IsGamepadButtonPressed(binds.gamepadIndex, GAMEPAD_BUTTON_LEFT_FACE_RIGHT))
            gamepadPocketCycleIdx = (gamepadPocketCycleIdx + 1) % (int)pockets.size();
    }

    Vector2 pointerPos = (GetTouchPointCount() > 0) ? GetTouchPosition(0) : GetMousePosition();
    Ray ray = GetScreenToWorldRay(pointerPos, camera);

    for (auto mEnt : markerView)
    {
        auto& markerRen = markerView.get<RenderComponent>(mEnt);
        auto& markerTf = markerView.get<TransformComponent>(mEnt);
        auto& markerComp = markerView.get<PocketMarkerComponent>(mEnt);
        
        bool foundHover = false;
        for (size_t i = 0; i < pockets.size(); ++i) 
        {
            entt::entity pEnt = pockets[i];
            const auto& pPos = pocketView.get<TransformComponent>(pEnt).position;
            bool hit = GetRayCollisionSphere(ray, pPos, 1.15f).hit || (hasGamepad && (int)i == gamepadPocketCycleIdx);

            if (hit) 
            {
                markerTf.position = Vector3Add(pPos, { 0.0f, 1.5f + markerComp.animBob, 0.0f });
                markerRen.isVisible = true;
                foundHover = true;

                bool confirm = IsMouseButtonPressed(binds.mouseShootButton) ||
                               IsKeyPressed(binds.keyShootHold) ||
                               (hasGamepad && IsGamepadButtonPressed(binds.gamepadIndex, GAMEPAD_BUTTON_RIGHT_FACE_DOWN));

                if (confirm) 
                {
                    markerRen.isVisible = false;
                    game.calledPocket = pocketView.get<PocketComponent>(pEnt).pocket;
                    game.localPocketJustCalled = true;
                    game.pendingDecision = PendingDecision::NONE;
                    game.currentGameState = GameplayState::AIMING;
                    RulesSystem::SetCueStickVisibility(registry, true);
                }
                break;
            }
        }

        if (!foundHover) markerRen.isVisible = false;
    }
}
