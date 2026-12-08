#include "EntityFactory.h"
#include "../ECS/Components/GenericComponents.h"
#include "raymath.h"

const char* EntityFactory::GetBallModelPath(int number) 
{
    switch (number) {
        case 0:  return "Assets/Models/BilliardTable/CueBall.glb";
        case 1:  return "Assets/Models/BilliardTable/OneBall.glb";
        case 2:  return "Assets/Models/BilliardTable/TwoBall.glb";
        case 3:  return "Assets/Models/BilliardTable/ThreeBall.glb";
        case 4:  return "Assets/Models/BilliardTable/FourBall.glb";
        case 5:  return "Assets/Models/BilliardTable/FiveBall.glb";
        case 6:  return "Assets/Models/BilliardTable/SixBall.glb";
        case 7:  return "Assets/Models/BilliardTable/SevenBall.glb";
        case 8:  return "Assets/Models/BilliardTable/EightBall.glb";
        case 9:  return "Assets/Models/BilliardTable/NineBall.glb";
        case 10: return "Assets/Models/BilliardTable/TenBall.glb";
        case 11: return "Assets/Models/BilliardTable/ElevenBall.glb";
        case 12: return "Assets/Models/BilliardTable/TwelveBall.glb";
        case 13: return "Assets/Models/BilliardTable/ThirteenBall.glb";
        case 14: return "Assets/Models/BilliardTable/FourteenBall.glb";
        case 15: return "Assets/Models/BilliardTable/FifteenBall.glb";
        default: return "Assets/Models/BilliardTable/CueBall.glb";
    }
}

entt::entity EntityFactory::CreateBilliardBall(Vector3 pos, float radius, int number) 
{
    auto entity = registry.create();

    // Transform
    registry.emplace<TransformComponent>(entity, pos, QuaternionIdentity(), Vector3(radius, radius, radius));

    // Physics
    JPH::Vec3 jPos(pos.x, pos.y, pos.z);
    JPH::BodyID bodyID = physics.CreateBallBody(jPos, radius, (uint64_t)entity);
    
    registry.emplace<PhysicsComponent>(entity, bodyID);

    Model loadedModel = LoadModel(GetBallModelPath(number));
    render.AssignShaderToMaterial(loadedModel);
    
    // Rendering
    registry.emplace<RenderComponent>(entity, loadedModel);
    
    // Gameplay Tag
    if (number == 0)
    {
        registry.emplace<BallComponent>(entity, number, BallGroup::CUE);
    }
    else if (number >= 1 && number <= 7)
    {
        registry.emplace<BallComponent>(entity, number, BallGroup::SOLID);
    }
    else if (number == 8)
    {
        registry.emplace<BallComponent>(entity, number, BallGroup::EIGHT);
    }
    else if (number >= 9 && number <= 15)
    {
        registry.emplace<BallComponent>(entity, number, BallGroup::STRIPE);
    }
    else
    {
        registry.emplace<BallComponent>(entity, number, BallGroup::UNKNOWN);
    }
    

    return entity;
}

entt::entity EntityFactory::CreateTable(const char* modelPath, const char* collisionPath) 
{
    auto entity = registry.create();
    
    // Load Raylib Model to extract mesh for Jolt
    Model colModel = LoadModel(collisionPath);
    
    JPH::VertexList joltVertices;
    JPH::IndexedTriangleList joltTriangles;

    // Convert Raylib Mesh data to Jolt data
    for (int m = 0; m < colModel.meshCount; m++) {
        Mesh& mesh = colModel.meshes[m];
        int vBase = joltVertices.size();
        for (int i = 0; i < mesh.vertexCount; i++) 
            joltVertices.push_back(JPH::Float3(mesh.vertices[i*3], mesh.vertices[i*3+1], mesh.vertices[i*3+2]));
        
        for (int i = 0; i < mesh.triangleCount; i++)
            joltTriangles.push_back(JPH::IndexedTriangle(vBase + mesh.indices[i*3], vBase + mesh.indices[i*3+1], vBase + mesh.indices[i*3+2]));
    }

    Model visModel = LoadModel(modelPath);
    render.AssignShaderToMaterial(visModel);
    JPH::BodyID bodyID = physics.CreateMeshBody(joltVertices, joltTriangles, (uint64_t)entity);
    registry.emplace<PhysicsComponent>(entity, bodyID);
    registry.emplace<RenderComponent>(entity, visModel);
    registry.emplace<TransformComponent>(entity, Vector3Zero(), QuaternionIdentity());

    UnloadModel(colModel); // We only needed the vertices
    return entity;
}

entt::entity EntityFactory::CreateCueStick(const char* modelPath)
{
    auto entity = registry.create();

    Model loadedModel = LoadModel(modelPath);
    render.AssignShaderToMaterial(loadedModel);
    registry.emplace<RenderComponent>(entity, loadedModel);
    registry.emplace<TransformComponent>(entity, Vector3Zero(), QuaternionIdentity());
    registry.emplace<CueStickComponent>(entity);

    return entity;
}

entt::entity EntityFactory::CreatePocketMarker(const char* modelPath)
{
    auto entity = registry.create();

    Model loadedModel = LoadModel(modelPath);
    render.AssignShaderToMaterial(loadedModel);
    registry.emplace<RenderComponent>(entity, loadedModel);
    registry.emplace<TransformComponent>(entity, Vector3Zero(), QuaternionIdentity());
    registry.emplace<PocketMarkerComponent>(entity);

    return entity;
}

entt::entity EntityFactory::CreateSlate() 
{
    auto entity = registry.create();
    JPH::BodyID bodyID = physics.CreateBoxBody(JPH::Vec3(0.0f, 0.0f, 0.0f), JPH::Vec3(13.0f, 1.0f, 6.65f), (uint64_t)entity);
    registry.emplace<PhysicsComponent>(entity, bodyID);
    registry.emplace<TransformComponent>(entity, Vector3Zero(), QuaternionIdentity());
    return entity;
}

entt::entity EntityFactory::CreateKillPlane()
{
    auto entity = registry.create();
    JPH::BodyID bodyID = physics.CreateKillPlane(JPH::Vec3(0.0f, -20.0f, 0.0f), JPH::Vec3(500.0f, 15.0f, 500.0f), (uint64_t)entity);
    registry.emplace<PhysicsComponent>(entity, bodyID);
    registry.emplace<TransformComponent>(entity, Vector3(0.0f, -20.0f, 0.0f), QuaternionIdentity());
    registry.emplace<KillPlaneTag>(entity);
    return entity;
}

void EntityFactory::CreateTablePockets() {
    struct PocketDef { Vector3 pos; PocketLocation location; };
    PocketDef defs[6] = {
        {{13.029f, 1.0f, -6.6891f}, PocketLocation::NE}, {{0.0f, 1.0f, -6.6891f}, PocketLocation::N}, {{-13.029f, 1.0f, -6.6891f}, PocketLocation::NW},
        {{-13.029f, 1.0f, 6.6891f}, PocketLocation::SW}, {{0.0f, 1.0f, 6.6891f}, PocketLocation::S}, {{13.029f, 1.0f, 6.6891f}, PocketLocation::SE}
    };

    for (int i = 0; i < 6; i++) {
        auto entity = registry.create();
        float radius = 0.65f - 0.29f;
        
        JPH::BodyID bodyID = physics.CreatePocketSphere(JPH::Vec3(defs[i].pos.x, defs[i].pos.y, defs[i].pos.z), 
                                                        radius, (uint64_t)entity);
        
        registry.emplace<PhysicsComponent>(entity, bodyID);
        registry.emplace<PocketComponent>(entity, radius, defs[i].location);
        registry.emplace<TransformComponent>(entity, defs[i].pos, QuaternionIdentity());
    }
}

entt::entity EntityFactory::CreatePlayer(const char* playerName, int pID, int netID, bool isAI)
{
    auto entity = registry.create();

    registry.emplace<PlayerComponent>(entity, 
        playerName,
        pID,
        netID,
        BallGroup::UNKNOWN,
        !isAI);

    return entity;
}