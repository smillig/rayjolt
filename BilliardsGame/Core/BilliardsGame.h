#pragma once

#include "raylib.h" 
#include <entt/entt.hpp>
#include <memory>
#include "../Config/PhysicsSetup.h"
#include "../Config/RenderSetup.h"
#if !defined(__EMSCRIPTEN__)
#include "../Config/NetworkSetup.h"
#endif
#include "EntityFactory.h"

class PhysicsSystem;
class RenderSystem;
class InputSystem;
class LogicSystem;
class RulesSystem;
class UISystem;
class SoundSystem;
class AISystem;
#if !defined(__EMSCRIPTEN__)
class NetworkSystem;
#endif

class BilliardsGame 
{
public:
    BilliardsGame();
    ~BilliardsGame();
    void Run();
    void UpdateDrawFrame();

private:
    void InitWorld();

    entt::registry registry;
    std::unique_ptr<PhysicsSetup> physics;
    std::unique_ptr<RenderSetup> render;
#if !defined(__EMSCRIPTEN__)
    std::unique_ptr<NetworkSetup> network;
#endif
    std::unique_ptr<EntityFactory> factory;

    std::unique_ptr<PhysicsSystem> sysPhysics;
    std::unique_ptr<RenderSystem> sysRender;
    std::unique_ptr<InputSystem> sysInput;
    std::unique_ptr<LogicSystem> sysLogic;
    std::unique_ptr<RulesSystem> sysRules;
    std::unique_ptr<UISystem> sysUI;
    std::unique_ptr<SoundSystem> sysSound;
    std::unique_ptr<AISystem> sysAI;
#if !defined(__EMSCRIPTEN__)
    std::unique_ptr<NetworkSystem> sysNetwork;
#endif
};
