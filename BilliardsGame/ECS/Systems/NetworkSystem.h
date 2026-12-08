#pragma once

#if !defined(__EMSCRIPTEN__)

#include <entt/entt.hpp>
#include "../../Config/NetworkSetup.h"
#include "../../Config/PhysicsSetup.h"
#include "../Components/GenericComponents.h"

class NetworkSystem
{
public:
    NetworkSystem() = default;
    ~NetworkSystem() = default;

    void Update(entt::registry& registry, NetworkSetup* netSetup, PhysicsSetup* physSetup);

    void BroadcastLobbyState(entt::registry& registry, NetworkSetup* netSetup, bool startMatchNow = false);
    void SendClientLobbyUpdate(NetworkSetup* netSetup, const char* playerName, bool isReady);
    void SendDecisionPacket(NetworkSetup* netSetup, PendingDecision type, uint8_t value);
    void KickSlot(entt::registry& registry, NetworkSetup* netSetup, int slotIdx);
    void ReplaceDisconnectedWithAI(entt::registry& registry, NetworkSetup* netSetup, AIDifficulty diff);

private:
    float syncTimer = 0.0f;
    float aimSyncTimer = 0.0f;
    double lastPacketFromHostTime = 0.0;

    void ProcessHostEvents(entt::registry& registry, NetworkSetup* netSetup, PhysicsSetup* physSetup);
    void ProcessClientEvents(entt::registry& registry, NetworkSetup* netSetup, PhysicsSetup* physSetup);
    void BroadcastAuthoritativeTableState(entt::registry& registry, NetworkSetup* netSetup);
    void ApplyAuthoritativeTableState(entt::registry& registry, NetworkSetup* netSetup, PhysicsSetup* physSetup, const uint8_t* data, size_t len);
    void SendClientLiveAim(entt::registry& registry, NetworkSetup* netSetup);
    void ExecuteSanitizedServerShot(entt::registry& registry, PhysicsSetup* physSetup, float rotation, float rawPower);
    void ExecuteSanitizedServerBallInHand(entt::registry& registry, PhysicsSetup* physSetup, float reqX, float reqZ);
};

#endif // !defined(__EMSCRIPTEN__)
