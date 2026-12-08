#pragma once

#include <Jolt/Jolt.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <entt/entt.hpp>
#include <thread>
#include <mutex>
#include <vector>

namespace Layers 
{
    static constexpr JPH::ObjectLayer STATIC = 0;
    static constexpr JPH::ObjectLayer BALLS = 1;
    static constexpr JPH::ObjectLayer SLATE = 2;
    static constexpr JPH::ObjectLayer SLATEBALLS = 3;
    static constexpr JPH::ObjectLayer SENSOR = 4;
    static constexpr JPH::ObjectLayer NUM_LAYERS = 5;
}

namespace BroadPhaseLayers 
{
    static constexpr JPH::BroadPhaseLayer NON_MOVING(0);
    static constexpr JPH::BroadPhaseLayer MOVING(1);
    static constexpr JPH::uint NUM_LAYERS = 2;
}
// BroadPhaseLayers: Non-Moving and Moving

class BPLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface {
public:
    BPLayerInterfaceImpl() {
        mObjectToBroadPhase[Layers::STATIC] = BroadPhaseLayers::NON_MOVING;
        mObjectToBroadPhase[Layers::SLATE] = BroadPhaseLayers::NON_MOVING;
        mObjectToBroadPhase[Layers::SENSOR] = BroadPhaseLayers::NON_MOVING;
        
        mObjectToBroadPhase[Layers::BALLS] = BroadPhaseLayers::MOVING;
        mObjectToBroadPhase[Layers::SLATEBALLS] = BroadPhaseLayers::MOVING;
    }
    virtual JPH::uint GetNumBroadPhaseLayers() const override { return BroadPhaseLayers::NUM_LAYERS; }
    virtual JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const override { return mObjectToBroadPhase[inLayer]; }
    
    // New naming convention in 5.6
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    virtual const char * GetBroadPhaseLayerName(JPH::BroadPhaseLayer inLayer) const override {
        switch ((JPH::BroadPhaseLayer::Type)inLayer) {
            case (JPH::BroadPhaseLayer::Type)BroadPhaseLayers::NON_MOVING:          return "NON_MOVING";
            case (JPH::BroadPhaseLayer::Type)BroadPhaseLayers::MOVING:              return "MOVING";
            default:                                                                return "INVALID";
        }
    }
#endif
private:
    JPH::BroadPhaseLayer mObjectToBroadPhase[Layers::NUM_LAYERS];
};

// What object layers collide with which broadphase layers
class ObjectVsBroadPhaseLayerFilterImpl : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    virtual bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const override {
        switch (inLayer1) {
        case Layers::STATIC:        return inLayer2 == BroadPhaseLayers::MOVING;
        case Layers::SLATE:         return inLayer2 == BroadPhaseLayers::MOVING;
        case Layers::SENSOR:        return inLayer2 == BroadPhaseLayers::MOVING;
            
        case Layers::BALLS:         return true;
        case Layers::SLATEBALLS:    return true;
        default:                    return false;
        }
    }
};

// Which object layers interact with what other object layers
class ObjectLayerPairFilterImpl : public JPH::ObjectLayerPairFilter {
public:
    virtual bool ShouldCollide(JPH::ObjectLayer inObject1, JPH::ObjectLayer inObject2) const override {
        JPH::ObjectLayer a = inObject1;
        JPH::ObjectLayer b = inObject2;
        // Always have lower value layer so we don't have to have mirrored rules
        if (a > b) std::swap(a, b);

        // Define the exclusions; SlateBall layer is entirly for the illusion of the ball falling nicely in the pocket
        // If a ball is in SlateBall mode and the other object is the table surface (Slate) then do not collide
        if (a == Layers::SLATE && b == Layers::SLATEBALLS) return false;

        // General rules
        switch (a) {
            case Layers::STATIC:
                // Rails collide with both types of balls
                return (b == Layers::BALLS || b == Layers::SLATEBALLS);
                
            case Layers::BALLS:
                // Normal balls collide with everything
                return true;

            case Layers::SLATE:
                // Slate ONLY collides with normal BALLS
                return (b == Layers::BALLS);

            case Layers::SLATEBALLS:
                // Slateballs collide with rails, sensors, and other balls
                return (b != Layers::SLATE); // || b == Layers::BALLS || b == Layers::SLATEBALLS || b == Layers::SENSOR);

            case Layers::SENSOR:
                return (b == Layers::BALLS || b == Layers::SLATEBALLS);

            default: return false;
        }
    }
};

// For ball in hand so the ball knows where it will be placed on the table
class SlateOnlyLayerFilter final : public JPH::ObjectLayerFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer inLayer) const override
    {
        return inLayer == Layers::SLATE;
    }
};

// Only collide aiming trajectory rays with table rails (STATIC) and active balls (BALLS)
class TrajectoryObjectLayerFilter final : public JPH::ObjectLayerFilter
{
public:
    bool ShouldCollide(JPH::ObjectLayer inLayer) const override
    {
        return inLayer == Layers::STATIC || inLayer == Layers::BALLS;
    }
};

struct CollisionEvent {
    entt::entity entityA;
    entt::entity entityB;
    float impactSpeed = 1.0f;
};

class PoolContactListener : public JPH::ContactListener 
{
public:
    std::vector<CollisionEvent> contactQueue;
    std::mutex queueMutex;

    virtual void OnContactAdded(const JPH::Body& in1, const JPH::Body& in2, const JPH::ContactManifold& inM, JPH::ContactSettings& ioS) override;
    virtual void OnContactPersisted(const JPH::Body& in1, const JPH::Body& in2, const JPH::ContactManifold& inM, JPH::ContactSettings& ioS) override;
    virtual void OnContactRemoved(const JPH::SubShapeIDPair& inSubShapePair) override {}
    virtual JPH::ValidateResult OnContactValidate(const JPH::Body& inBody1, const JPH::Body& inBody2, JPH::RVec3Arg inBaseOffset, const JPH::CollideShapeResult& inCollisionResult) override { return JPH::ValidateResult::AcceptAllContactsForThisBodyPair; }

private:
    void ProcessBallContact(const JPH::Body& in1, const JPH::Body& in2, const JPH::ContactManifold& inM);
};

class PhysicsSetup 
{
public:
    PhysicsSetup();
    ~PhysicsSetup();

    JPH::PhysicsSystem* GetSystem() { return physicsSystem; }
    JPH::TempAllocator* GetTempAllocator() { return tempAllocator; }
    JPH::JobSystem* GetJobSystem() { return jobSystem; }
    PoolContactListener* GetContactListener() { return contactListener; }

    // Helpers to create bodies and return their IDs
    JPH::BodyID CreateBallBody(JPH::Vec3Arg inPosition, float inRadius, uint64_t entityID);
    JPH::BodyID CreatePocketSphere(JPH::Vec3Arg inPosition, float inRadius, uint64_t entityID);
    JPH::BodyID CreateMeshBody(const JPH::VertexList& inVertices, const JPH::IndexedTriangleList& inTriangles, uint64_t entityID);
    JPH::BodyID CreateBoxBody(JPH::Vec3Arg inPosition, JPH::Vec3Arg inHalfExtent, uint64_t entityID);
    JPH::BodyID CreateKillPlane(JPH::Vec3Arg inPosition, JPH::Vec3Arg inHalfExtent, uint64_t entityID);

private:
    JPH::TempAllocatorImpl* tempAllocator = nullptr;
#if defined(__EMSCRIPTEN__)
    JPH::JobSystem* jobSystem = nullptr;
#else
    JPH::JobSystemThreadPool* jobSystem = nullptr;
#endif
    JPH::PhysicsSystem* physicsSystem = nullptr;
    PoolContactListener* contactListener = nullptr;
};