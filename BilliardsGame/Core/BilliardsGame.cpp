#include "BilliardsGame.h"
#include "../ECS/Components/GenericComponents.h"
#include "../ECS/Systems/PhysicsSystem.h"
#include "../ECS/Systems/RenderSystem.h"
#include "../ECS/Systems/InputSystem.h"
#include "../ECS/Systems/LogicSystem.h"
#include "../ECS/Systems/RulesSystem.h"
#include "../ECS/Systems/UISystem.h"
#include "../ECS/Systems/SoundSystem.h"
#include "../ECS/Systems/AISystem.h"
#if !defined(__EMSCRIPTEN__)
#include "../ECS/Systems/NetworkSystem.h"
#else
#include <emscripten/emscripten.h>
#endif
#include "EntityFactory.h"
#include "rlgl.h"


BilliardsGame::BilliardsGame() 
{
    physics = std::make_unique<PhysicsSetup>();
    render = std::make_unique<RenderSetup>();
#if !defined(__EMSCRIPTEN__)
    network = std::make_unique<NetworkSetup>();
#endif
    factory = std::make_unique<EntityFactory>(registry, *physics, *render);
    
    sysPhysics = std::make_unique<PhysicsSystem>();
    sysRender = std::make_unique<RenderSystem>();
    sysInput = std::make_unique<InputSystem>();
    sysLogic = std::make_unique<LogicSystem>();
    sysRules = std::make_unique<RulesSystem>();
    sysSound = std::make_unique<SoundSystem>();
    sysAI = std::make_unique<AISystem>();
#if !defined(__EMSCRIPTEN__)
    sysNetwork = std::make_unique<NetworkSystem>();
#endif

    registry.ctx().emplace<GameStateResource>();
    registry.ctx().emplace<TurnReport>();
    registry.ctx().emplace<AudioStateResource>();
    registry.ctx().emplace<InputBindingsResource>();
    auto& renderSettings = registry.ctx().emplace<RenderSettingsResource>();
    SetTargetFPS(renderSettings.targetFPS);

    sysUI = std::make_unique<UISystem>();

    InitWorld();
}

BilliardsGame::~BilliardsGame()
{
    auto renderView = registry.view<RenderComponent>();
    for (auto entity : renderView)
    {
        auto& renderComp = renderView.get<RenderComponent>(entity);
        if (renderComp.model.materials != nullptr)
        {
            for (int i = 0; i < renderComp.model.materialCount; ++i)
            {
                // Detach shared lightShader owned by RenderSetup so UnloadModel won't double-free it
                renderComp.model.materials[i].shader.id = rlGetShaderIdDefault();
                renderComp.model.materials[i].shader.locs = nullptr;
            }
        }
        UnloadModel(renderComp.model);
    }
}

void BilliardsGame::InitWorld() 
{
    factory->CreateTable("Assets/Models/BilliardTable/BilliardTable.glb", 
                         "Assets/Models/BilliardTable/BilliardTableCollision.glb");

    factory->CreateCueStick("Assets/Models/BilliardTable/CueStick.glb");
    entt::entity pocketMarker = factory->CreatePocketMarker("Assets/Models/BilliardTable/PocketMarker.glb");
    auto& pocketRender = registry.get<RenderComponent>(pocketMarker);
    pocketRender.isVisible = false;
    pocketRender.isAnimated = true;

    factory->CreateSlate();
    factory->CreateTablePockets();
    factory->CreateKillPlane();
    
    factory->CreateBilliardBall({ TableConstants::HEAD_STRING_X, TableConstants::BALL_REST_Y, 0.0f }, TableConstants::BALL_RADIUS, 0);

    float spacing = (TableConstants::BALL_RADIUS * 2.0f) + 0.005f;
    float rowHeight = spacing * 0.866025f;
    float startX = TableConstants::FOOT_SPOT_X;
    float tableY = TableConstants::BALL_REST_Y;

    int ballNum = 1;
    for (int row = 0; row < 5; ++row)
    {
        float startZ = -((row * spacing) / 2.0f);
        for (int col = 0; col <= row; ++col)
        {
            factory->CreateBilliardBall(
                { startX - (row * rowHeight), tableY, startZ + (col * spacing) },
                TableConstants::BALL_RADIUS,
                ballNum++
            );
        }
    }

    auto& game = registry.ctx().get<GameStateResource>();
    game.lobbySlots[0] = { true, false, true, false, "Player 1", TeamID::TEAM_1, AIDifficulty::MEDIUM, 0 };
    game.lobbySlots[1] = { true, true,  true, false, "AI Bot",   TeamID::TEAM_2, AIDifficulty::MEDIUM, 0 };
    RulesSystem::ConfigureMatchPlayers(registry, physics.get());

    // Start in the Main Menu
    game.currentGameState = GameplayState::MENU;
    RulesSystem::SetCueStickVisibility(registry, false);
}

void BilliardsGame::UpdateDrawFrame()
{
    if (IsWindowResized()) {
        render->Resize();
    }
    
    float dt = GetFrameTime();
    if (dt > 0.016f) dt = 0.016f;

    auto& game = registry.ctx().get<GameStateResource>();
    const auto& binds = registry.ctx().get<InputBindingsResource>();

#if !defined(__EMSCRIPTEN__)
    // Network events run every frame (both in lobby and in match)
    sysNetwork->Update(registry, network.get(), physics.get());
#endif

    if (!game.isGamePaused && game.currentGameState != GameplayState::MENU && game.disconnectedSlotIndex < 0)
    {
        // Only Host or Local/Single-Player runs authoritative rules & AI
#if !defined(__EMSCRIPTEN__)
        if (network->GetRole() != NetworkRole::CLIENT)
#endif
        {
            sysLogic->Update(registry, physics.get());
            sysRules->Update(registry, physics.get());
            sysAI->Update(registry, physics->GetSystem());
        }

#if !defined(__EMSCRIPTEN__)
        uint32_t localPeerID = network->GetLocalPeerID();
#else
        uint32_t localPeerID = 0;
#endif
        sysInput->Update(registry, physics->GetSystem(), render->GetCamera(), localPeerID);
        sysPhysics->Update(registry, physics.get(), dt);
    }

    sysSound->Update(registry);

    const auto& renderSettings = registry.ctx().get<RenderSettingsResource>();
    Vector4 ballShadows[RenderSetup::MAX_BALL_SHADOWS]{};
    if (renderSettings.shadowsEnabled)
    {
        int idx = 0;
        auto ballView = registry.view<TransformComponent, BallComponent, RenderComponent>();
        for (auto entity : ballView)
        {
            if (idx >= RenderSetup::MAX_BALL_SHADOWS) break;
            if (registry.all_of<PocketedTag>(entity)) continue;

            const auto& rComp = ballView.get<RenderComponent>(entity);
            if (!rComp.isVisible) continue;

            const auto& tf = ballView.get<TransformComponent>(entity);
            const auto& bComp = ballView.get<BallComponent>(entity);
            if (tf.position.y < TableConstants::SLATE_TOP_Y - bComp.radius) continue;

            ballShadows[idx++] = { tf.position.x, tf.position.y, tf.position.z, bComp.radius };
        }
    }
    render->UpdateBallShadows(ballShadows, RenderSetup::MAX_BALL_SHADOWS, renderSettings.shadowsEnabled);

    render->Begin();
        sysRender->Render(registry, physics->GetSystem());
        if (IsKeyDown(binds.keyDebugPhysics)) sysPhysics->DebugDraw(registry, physics->GetSystem());
    render->End();

#if !defined(__EMSCRIPTEN__)
    sysUI->Update(registry, physics.get(), network.get(), sysNetwork.get());
#else
    sysUI->Update(registry, physics.get(), nullptr, nullptr);
#endif

    render->FinalizeFrame();
}

void BilliardsGame::Run() 
{
#if defined(__EMSCRIPTEN__)
    emscripten_set_main_loop_arg(
        [](void* arg) { static_cast<BilliardsGame*>(arg)->UpdateDrawFrame(); },
        this, 0, 1
    );
#else
    auto& game = registry.ctx().get<GameStateResource>();
    while (!WindowShouldClose() && !game.shouldQuit) 
    {
        UpdateDrawFrame();
    }
#endif
}
