#include "PhysicsSetup.h"
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#if defined(__EMSCRIPTEN__)
#include <Jolt/Core/JobSystemSingleThreaded.h>
#endif
#include "../ECS/Components/GenericComponents.h"

static BPLayerInterfaceImpl broadPhaseLayerInterface;
static ObjectVsBroadPhaseLayerFilterImpl objectVsBroadphaseLayerFilter;
static ObjectLayerPairFilterImpl objectVsObjectLayerFilter;

PhysicsSetup::PhysicsSetup() {
    tempAllocator = new JPH::TempAllocatorImpl(10 * 1024 * 1024);
#if defined(__EMSCRIPTEN__)
    jobSystem = new JPH::JobSystemSingleThreaded(JPH::cMaxPhysicsJobs);
#else
    uint32_t numThreads = std::max(1u, std::thread::hardware_concurrency() - 1);
    jobSystem = new JPH::JobSystemThreadPool(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, numThreads);
#endif
    physicsSystem = new JPH::PhysicsSystem();
    physicsSystem->Init(1024, 0, 1024, 1024, broadPhaseLayerInterface, objectVsBroadphaseLayerFilter, objectVsObjectLayerFilter);
    physicsSystem->SetGravity(JPH::Vec3(0.0f, -98.1f, 0.0f));
    JPH::PhysicsSettings pSettings = physicsSystem->GetPhysicsSettings();
    pSettings.mTimeBeforeSleep = 0.25f;
    pSettings.mPointVelocitySleepThreshold = 0.1f;
    physicsSystem->SetPhysicsSettings(pSettings);
    contactListener = new PoolContactListener();
    physicsSystem->SetContactListener(contactListener);
}

PhysicsSetup::~PhysicsSetup() {
    delete contactListener;
    delete physicsSystem;
    delete jobSystem;
    delete tempAllocator;
}

JPH::BodyID PhysicsSetup::CreateBallBody(JPH::Vec3Arg inPosition, float inRadius, uint64_t entityID) {
    JPH::BodyInterface& bi = physicsSystem->GetBodyInterface();
    JPH::SphereShapeSettings settings(inRadius);
    JPH::BodyCreationSettings ball(settings.Create().Get(), inPosition, JPH::Quat::sIdentity(), JPH::EMotionType::Dynamic, Layers::BALLS);
    // Jolt Physics Properties
    ball.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
    ball.mMassPropertiesOverride.mMass = 1.0f; // 1 kg default
    ball.mAllowSleeping = true;
	// ballSettings.mMassPropertiesOverride.mInertia *= 0.001f;
    ball.mRestitution = 0.75f; 
    ball.mFriction = 0.15f;
	ball.mLinearDamping = 0.33f;
	ball.mAngularDamping = 0.33f;

    ball.mMotionQuality = JPH::EMotionQuality::LinearCast;

    ball.mUserData = entityID;

    return bi.CreateAndAddBody(ball, JPH::EActivation::Activate);
}

JPH::BodyID PhysicsSetup::CreatePocketSphere(JPH::Vec3Arg inPosition, float inRadius, uint64_t entityID)
{
    JPH::BodyInterface& bi = physicsSystem->GetBodyInterface();
    JPH::SphereShapeSettings settings(inRadius);

    JPH::BodyCreationSettings pocket(settings.Create().Get(), inPosition, JPH::Quat::sIdentity(), JPH::EMotionType::Static, Layers::SENSOR);
    pocket.mIsSensor = true;
    pocket.mUserData = entityID;

    return bi.CreateAndAddBody(pocket, JPH::EActivation::DontActivate);
}

JPH::BodyID PhysicsSetup::CreateMeshBody(const JPH::VertexList& inVertices, const JPH::IndexedTriangleList& inTriangles, uint64_t entityID) {
    JPH::BodyInterface& bi = physicsSystem->GetBodyInterface();
    JPH::MeshShapeSettings meshSettings(inVertices, inTriangles);
    
    JPH::BodyCreationSettings table(meshSettings.Create().Get(), JPH::Vec3::sZero(), JPH::Quat::sIdentity(), JPH::EMotionType::Static, Layers::STATIC);
    table.mFriction = 0.55f;
    table.mRestitution = 0.8f;
    table.mUserData = entityID;
    
    return bi.CreateAndAddBody(table, JPH::EActivation::DontActivate);
}

JPH::BodyID PhysicsSetup::CreateBoxBody(JPH::Vec3Arg inPosition, JPH::Vec3Arg inHalfExtent, uint64_t entityID) 
{
    JPH::BodyInterface& bi = physicsSystem->GetBodyInterface();
    JPH::BoxShapeSettings settings(inHalfExtent);
    
    JPH::BodyCreationSettings box(settings.Create().Get(), inPosition, JPH::Quat::sIdentity(), JPH::EMotionType::Static, Layers::SLATE);
    box.mFriction = 0.6f;
    box.mRestitution = 0.05f;

    box.mUserData = entityID;
    
    return bi.CreateAndAddBody(box, JPH::EActivation::DontActivate);
}

JPH::BodyID PhysicsSetup::CreateKillPlane(JPH::Vec3Arg inPosition, JPH::Vec3Arg inHalfExtent, uint64_t entityID)
{
    JPH::BodyInterface& bi = physicsSystem->GetBodyInterface();
    JPH::BoxShapeSettings settings(inHalfExtent);
    JPH::BodyCreationSettings kPlane(settings.Create().Get(), inPosition, JPH::Quat::sIdentity(), JPH::EMotionType::Static, Layers::SENSOR);
    kPlane.mIsSensor = true;

    kPlane.mUserData = entityID;

    return bi.CreateAndAddBody(kPlane, JPH::EActivation::DontActivate);
}

void PoolContactListener::OnContactAdded(const JPH::Body& in1, const JPH::Body& in2, const JPH::ContactManifold& inM, JPH::ContactSettings& ioS)
{
    // Sensor contacts (Pockets / KillPlane) are always queued immediately on first overlap
    if (in1.IsSensor() || in2.IsSensor())
    {
        std::lock_guard<std::mutex> lock(queueMutex);
        contactQueue.push_back({ (entt::entity)in1.GetUserData(), (entt::entity)in2.GetUserData(), 1.0f });
        return;
    }

    // Rail / Bumper impact (Ball vs STATIC table mesh)
    bool isStatic1 = (in1.GetObjectLayer() == Layers::STATIC);
    bool isStatic2 = (in2.GetObjectLayer() == Layers::STATIC);
    if (isStatic1 || isStatic2)
    {
        JPH::Vec3 relVel = in1.GetLinearVelocity() - in2.GetLinearVelocity();
        float approachSpeed = std::abs(relVel.Dot(inM.mWorldSpaceNormal));
        if (approachSpeed > 0.25f)
        {
            std::lock_guard<std::mutex> lock(queueMutex);
            contactQueue.push_back({ (entt::entity)in1.GetUserData(), (entt::entity)in2.GetUserData(), approachSpeed });
        }
        return;
    }

    ProcessBallContact(in1, in2, inM);
}

void PoolContactListener::OnContactPersisted(const JPH::Body& in1, const JPH::Body& in2, const JPH::ContactManifold& inM, JPH::ContactSettings& ioS)
{
    // Handles the case where the cue ball starts frozen/touching an object ball
    // and the player shoots INTO that touching ball
    if (!in1.IsSensor() && !in2.IsSensor())
    {
        ProcessBallContact(in1, in2, inM);
    }
}

void PoolContactListener::ProcessBallContact(const JPH::Body& in1, const JPH::Body& in2, const JPH::ContactManifold& inM)
{
    // Only care about ball-to-ball collisions on the table
    if (in1.GetObjectLayer() != Layers::BALLS || in2.GetObjectLayer() != Layers::BALLS)
    {
        return;
    }

    // Ignore Jolt speculative "near-miss" contacts where balls pass within 2cm without actually touching
    JPH::Vec3 delta = JPH::Vec3(in2.GetPosition() - in1.GetPosition());
    float distSq = delta.LengthSq();
    constexpr float maxTouchDist = (TableConstants::BALL_RADIUS * 2.0f) + 0.006f; // 0.486f
    if (distSq > (maxTouchDist * maxTouchDist) && inM.mPenetrationDepth < 0.0f)
    {
        return;
    }

    // Check closing velocity along the line between ball centers:
    //    - If shooting AWAY from a touching/frozen ball, approachSpeed is <= 0 (ignored).
    //    - If shooting INTO a touching/frozen ball (even against a rail), approachSpeed is > 0 (recorded).
    JPH::Vec3 normal1To2 = (distSq > 0.00001f) ? (delta / std::sqrt(distSq)) : inM.mWorldSpaceNormal;
    JPH::Vec3 relVel = in1.GetLinearVelocity() - in2.GetLinearVelocity();
    float approachSpeed = relVel.Dot(normal1To2);

    constexpr float minImpactSpeed = 0.05f;
    if (approachSpeed <= minImpactSpeed)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(queueMutex);
    contactQueue.push_back({ (entt::entity)in1.GetUserData(), (entt::entity)in2.GetUserData(), approachSpeed });
}
