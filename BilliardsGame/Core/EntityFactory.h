#pragma once
#include <entt/entt.hpp>
#include "raylib.h"
#include "../Config/PhysicsSetup.h"
#include "../Config/RenderSetup.h"

class EntityFactory 
{
public:
    EntityFactory(entt::registry& reg, PhysicsSetup& phys, RenderSetup& rend) : registry(reg), physics(phys), render(rend) {}
    ~EntityFactory() = default;

    entt::entity CreateBilliardBall(Vector3 pos, float radius, int number);
    entt::entity CreateTable(const char* modelPath, const char* collisionPath);
    entt::entity CreateCueStick(const char* modelPath);
    entt::entity CreatePocketMarker(const char* modelPath);
    entt::entity CreatePocket(Vector3 pos, float radius);
    entt::entity CreateSlate();
    entt::entity CreateKillPlane();
    entt::entity CreatePlayer(const char* playerName, int pID, int netID, bool isAI);
    void CreateTablePockets();
    const char* GetBallModelPath(int number);

private:
    entt::registry& registry;
    PhysicsSetup& physics;
    RenderSetup& render;
};