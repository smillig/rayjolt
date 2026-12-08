#if !defined(__EMSCRIPTEN__)

#include "NetworkSystem.h"
#include "RulesSystem.h"
#include "raymath.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
    enum NetPacketType : uint8_t
    {
        PKT_WELCOME_PEER_ID = 1,
        PKT_LOBBY_STATE     = 2,
        PKT_CLIENT_UPDATE   = 3,
        PKT_SHOT_REQUEST    = 4,
        PKT_BALL_IN_HAND    = 5,
        PKT_DECISION_MADE   = 6,
        PKT_TABLE_SYNC      = 7,
        PKT_LIVE_AIM        = 8
    };

#pragma pack(push, 1)
    struct PktWelcome { uint8_t type = PKT_WELCOME_PEER_ID; uint32_t assignedPeerID = 0; };
    struct PktLobbyState { uint8_t type = PKT_LOBBY_STATE; bool startMatch = false; PlayerSlotConfig slots[4]{}; };
    struct PktClientUpdate { uint8_t type = PKT_CLIENT_UPDATE; char name[32]{}; bool isReady = false; };
    struct PktShotRequest { uint8_t type = PKT_SHOT_REQUEST; float rotation = 0.0f; float power = 0.0f; };
    struct PktBallInHand { uint8_t type = PKT_BALL_IN_HAND; float x = 0.0f; float z = 0.0f; bool confirmed = false; };
    struct PktDecision { uint8_t type = PKT_DECISION_MADE; uint8_t decisionType = 0; uint8_t value = 0; };
    struct PktLiveAim
    {
        uint8_t type = PKT_LIVE_AIM;
        float cueRotation = 0.0f;
        float cuePower = 0.0f;
        bool isCharging = false;
        float bihX = 6.5f;
        float bihZ = 0.0f;
    };

    struct BallNetState
    {
        uint8_t number;
        float px, py, pz;
        float rx, ry, rz, rw;
        bool visible;
        bool pocketed;
    };

    struct PktTableSync
    {
        uint8_t type = PKT_TABLE_SYNC;
        GameplayState gameState;
        PendingDecision pendingDecision;
        uint8_t activePlayerIdx;
        bool isTableOpen;
        bool isBreakShot;
        bool restrictToKitchen;
        PocketLocation calledPocket;
        float cueRotation;
        float cuePower;
        float bihX, bihZ;
        BallGroup playerGroups[4];
        uint8_t sunkCount;
        uint8_t sunkBalls[16];
        BallNetState balls[16];
    };
#pragma pack(pop)
}

void NetworkSystem::Update(entt::registry& registry, NetworkSetup* netSetup, PhysicsSetup* physSetup)
{
    if (!netSetup || netSetup->GetRole() == NetworkRole::NONE) return;

    auto& game = registry.ctx().get<GameStateResource>();

    // Handle outgoing local actions when playing on a Client
    if (netSetup->GetRole() == NetworkRole::CLIENT && netSetup->GetServerPeer())
    {
        if (game.localShotJustFired)
        {
            game.localShotJustFired = false;
            PktShotRequest pkt{ PKT_SHOT_REQUEST, game.lastShotRotation, game.lastShotPower };
            enet_peer_send(netSetup->GetServerPeer(), 0, enet_packet_create(&pkt, sizeof(pkt), ENET_PACKET_FLAG_RELIABLE));
        }
        if (game.localBallInHandConfirmed)
        {
            game.localBallInHandConfirmed = false;
            PktBallInHand pkt{ PKT_BALL_IN_HAND, game.ballInHandPos.x, game.ballInHandPos.z, true };
            enet_peer_send(netSetup->GetServerPeer(), 0, enet_packet_create(&pkt, sizeof(pkt), ENET_PACKET_FLAG_RELIABLE));
        }
        if (game.localPocketJustCalled)
        {
            game.localPocketJustCalled = false;
            SendDecisionPacket(netSetup, PendingDecision::CALL_POCKET, (uint8_t)game.calledPocket);
        }

        // Stream live aiming / charging / ball-in-hand preview to the Host when it's this Client's turn
        if (registry.valid(game.activePlayer) &&
            registry.get<PlayerComponent>(game.activePlayer).networkPeerID == netSetup->GetLocalPeerID())
        {
            aimSyncTimer += GetFrameTime();
            if (aimSyncTimer >= 0.033f)
            {
                aimSyncTimer = 0.0f;
                SendClientLiveAim(registry, netSetup);
            }
        }
    }
    else
    {
        // Clear local flags on Host/SinglePlayer
        game.localShotJustFired = false;
        game.localBallInHandConfirmed = false;
        game.localPocketJustCalled = false;
    }

    if (netSetup->GetRole() == NetworkRole::HOST)
    {
        uint8_t count = 0;
        for (int i = 0; i < 4; ++i) if (game.lobbySlots[i].isOccupied) count++;
        netSetup->UpdateDiscovery(GetTime(), game.lobbySlots[0].name, count);

        ProcessHostEvents(registry, netSetup, physSetup);

        if (game.currentGameState != GameplayState::MENU)
        {
            syncTimer += GetFrameTime();
            if (syncTimer >= 0.04f)
            {
                syncTimer = 0.0f;
                BroadcastAuthoritativeTableState(registry, netSetup);
            }
        }
    }
    else if (netSetup->GetRole() == NetworkRole::CLIENT)
    {
        ProcessClientEvents(registry, netSetup, physSetup);
    }
}

void NetworkSystem::SendClientLiveAim(entt::registry& registry, NetworkSetup* netSetup)
{
    auto& game = registry.ctx().get<GameStateResource>();
    if (game.currentGameState != GameplayState::AIMING &&
        game.currentGameState != GameplayState::SHOOTING &&
        game.currentGameState != GameplayState::FOUL)
    {
        return;
    }

    PktLiveAim pkt{};
    pkt.isCharging = (game.currentGameState == GameplayState::SHOOTING);
    pkt.bihX = game.ballInHandPos.x;
    pkt.bihZ = game.ballInHandPos.z;

    auto stickView = registry.view<CueStickComponent>();
    for (auto e : stickView)
    {
        pkt.cueRotation = stickView.get<CueStickComponent>(e).rotation;
        pkt.cuePower = stickView.get<CueStickComponent>(e).power;
        break;
    }

    ENetPacket* ep = enet_packet_create(&pkt, sizeof(pkt), 0); // Unreliable fast stream
    enet_peer_send(netSetup->GetServerPeer(), 1, ep);
}

void NetworkSystem::ExecuteSanitizedServerShot(entt::registry& registry, PhysicsSetup* physSetup, float rotation, float rawPower)
{
    auto& game = registry.ctx().get<GameStateResource>();
    if (game.currentGameState != GameplayState::AIMING && game.currentGameState != GameplayState::SHOOTING) return;

    // Sanitize client inputs so a modified client can never inject NaN or >1.0x max power
    if (!std::isfinite(rotation)) rotation = 0.0f;
    if (!std::isfinite(rawPower)) rawPower = 0.05f;
    float cleanPower = std::clamp(rawPower, 0.05f, 1.0f);

    auto stickView = registry.view<CueStickComponent, RenderComponent>();
    for (auto e : stickView)
    {
        stickView.get<CueStickComponent>(e).rotation = rotation;
        stickView.get<CueStickComponent>(e).power = 0.0f;
        stickView.get<RenderComponent>(e).isVisible = false;
    }

    auto& report = registry.ctx().get<TurnReport>();
    const auto& activePlayerComp = registry.get<PlayerComponent>(game.activePlayer);
    report = TurnReport{};
    report.wasBreakShot = game.isBreakShot;
    report.tableWasOpenAtStart = game.isTableOpen;
    report.calledPocketAtStart = game.calledPocket;
    report.shooterWasOnEightBall = (!game.isTableOpen &&
        RulesSystem::CountRemainingBallsForGroup(registry, activePlayerComp.playerGroup) == 0);

    auto ballView = registry.view<BallComponent, PhysicsComponent>();
    for (auto e : ballView)
    {
        if (ballView.get<BallComponent>(e).group == BallGroup::CUE)
        {
            Vector3 dir = { -std::cos(rotation), 0.0f, -std::sin(rotation) };
            JPH::Vec3 impulse(dir.x * cleanPower * 100.0f, 0.0f, dir.z * cleanPower * 100.0f);

            auto& bi = physSetup->GetSystem()->GetBodyInterface();
            auto bodyID = ballView.get<PhysicsComponent>(e).bodyID;
            bi.SetObjectLayer(bodyID, Layers::BALLS);
            bi.ActivateBody(bodyID);
            bi.AddImpulse(bodyID, impulse);

            registry.ctx().get<AudioStateResource>().PlaySFX(SoundEffectType::CUE_HIT, cleanPower);
            game.currentGameState = GameplayState::RESOLVING;
            break;
        }
    }
}

void NetworkSystem::ExecuteSanitizedServerBallInHand(entt::registry& registry, PhysicsSetup* physSetup, float reqX, float reqZ)
{
    auto& game = registry.ctx().get<GameStateResource>();
    if (game.currentGameState != GameplayState::FOUL) return;

    if (!std::isfinite(reqX)) reqX = TableConstants::HEAD_STRING_X;
    if (!std::isfinite(reqZ)) reqZ = 0.0f;

    float minX = game.restrictBallInHandToKitchen ? TableConstants::HEAD_STRING_X : TableConstants::PLAY_MIN_X;
    Vector3 targetPos = {
        std::clamp(reqX, minX, TableConstants::PLAY_MAX_X),
        TableConstants::BALL_REST_Y,
        std::clamp(reqZ, TableConstants::PLAY_MIN_Z, TableConstants::PLAY_MAX_Z)
    };

    auto ballView = registry.view<BallComponent, PhysicsComponent, TransformComponent, RenderComponent>();
    entt::entity cueBall = entt::null;
    for (auto e : ballView)
    {
        if (ballView.get<BallComponent>(e).group == BallGroup::CUE) { cueBall = e; break; }
    }
    if (cueBall == entt::null) return;

    // Validate no overlap against existing balls on the server
    constexpr float minDistSq = ((TableConstants::BALL_RADIUS * 2.0f) + 0.01f) * ((TableConstants::BALL_RADIUS * 2.0f) + 0.01f);
    for (auto e : ballView)
    {
        if (e == cueBall || registry.all_of<PocketedTag>(e) || !ballView.get<RenderComponent>(e).isVisible) continue;
        if (Vector3DistanceSqr(targetPos, ballView.get<TransformComponent>(e).position) < minDistSq)
        {
            return; // Reject invalid overlapping placement
        }
    }

    auto& phys = ballView.get<PhysicsComponent>(cueBall);
    auto& trans = ballView.get<TransformComponent>(cueBall);
    auto& render = ballView.get<RenderComponent>(cueBall);
    auto& bi = physSetup->GetSystem()->GetBodyInterface();

    game.ballInHandPos = targetPos;
    trans.position = targetPos;
    render.isVisible = true;
    render.tint = WHITE;

    bi.SetObjectLayer(phys.bodyID, Layers::BALLS);
    bi.SetPositionAndRotation(phys.bodyID, JPH::Vec3(targetPos.x, targetPos.y, targetPos.z), JPH::Quat::sIdentity(), JPH::EActivation::Activate);
    bi.SetLinearVelocity(phys.bodyID, JPH::Vec3::sZero());
    bi.SetAngularVelocity(phys.bodyID, JPH::Vec3::sZero());

    RulesSystem::TransitionToPlayerTurnStart(registry, game);
}

void NetworkSystem::ProcessHostEvents(entt::registry& registry, NetworkSetup* netSetup, PhysicsSetup* physSetup)
{
    auto& game = registry.ctx().get<GameStateResource>();
    ENetEvent ev;

    while (enet_host_service(netSetup->GetHost(), &ev, 0) > 0)
    {
        if (ev.type == ENET_EVENT_TYPE_CONNECT)
        {
            uint32_t newPeerID = ev.peer->connectID;
            ev.peer->data = (void*)(uintptr_t)newPeerID;
            enet_peer_ping_interval(ev.peer, 500);
            enet_peer_timeout(ev.peer, 4, 1500, 3000);

            PktWelcome welcome{ PKT_WELCOME_PEER_ID, newPeerID };
            enet_peer_send(ev.peer, 0, enet_packet_create(&welcome, sizeof(welcome), ENET_PACKET_FLAG_RELIABLE));

            if (game.disconnectedSlotIndex >= 0)
            {
                int slotIdx = game.disconnectedSlotIndex;
                game.lobbySlots[slotIdx].assignedPeerID = newPeerID;
                game.lobbySlots[slotIdx].isDisconnected = false;
                if (slotIdx < (int)game.activePlayers.size() && registry.valid(game.activePlayers[slotIdx]))
                {
                    registry.get<PlayerComponent>(game.activePlayers[slotIdx]).networkPeerID = newPeerID;
                }
                game.disconnectedSlotIndex = -1;
                BroadcastLobbyState(registry, netSetup, true);
                BroadcastAuthoritativeTableState(registry, netSetup);
                continue;
            }

            for (int i = 1; i < 4; ++i)
            {
                if (!game.lobbySlots[i].isOccupied)
                {
                    game.lobbySlots[i].isOccupied = true;
                    game.lobbySlots[i].isAI = false;
                    game.lobbySlots[i].isReady = false;
                    game.lobbySlots[i].assignedPeerID = newPeerID;
                    game.lobbySlots[i].team = (i % 2 == 0) ? TeamID::TEAM_1 : TeamID::TEAM_2;
                    std::snprintf(game.lobbySlots[i].name, 32, "Client %d", i);
                    break;
                }
            }
            BroadcastLobbyState(registry, netSetup, false);
        }
        else if (ev.type == ENET_EVENT_TYPE_RECEIVE)
        {
            if (ev.packet->dataLength >= 1)
            {
                uint8_t pktType = ev.packet->data[0];
                uint32_t senderID = (uint32_t)(uintptr_t)ev.peer->data;
                bool isCurrentShooter = (registry.valid(game.activePlayer) &&
                    registry.get<PlayerComponent>(game.activePlayer).networkPeerID == senderID);

                if (pktType == PKT_CLIENT_UPDATE && ev.packet->dataLength >= sizeof(PktClientUpdate))
                {
                    auto* pkt = reinterpret_cast<const PktClientUpdate*>(ev.packet->data);
                    for (int i = 1; i < 4; ++i)
                    {
                        if (game.lobbySlots[i].isOccupied && game.lobbySlots[i].assignedPeerID == senderID)
                        {
                            std::snprintf(game.lobbySlots[i].name, 32, "%s", pkt->name);
                            game.lobbySlots[i].isReady = pkt->isReady;
                            break;
                        }
                    }
                    BroadcastLobbyState(registry, netSetup, false);
                }
                else if (isCurrentShooter && pktType == PKT_LIVE_AIM && ev.packet->dataLength >= sizeof(PktLiveAim))
                {
                    auto* pkt = reinterpret_cast<const PktLiveAim*>(ev.packet->data);
                    if (game.currentGameState == GameplayState::AIMING || game.currentGameState == GameplayState::SHOOTING)
                    {
                        game.currentGameState = pkt->isCharging ? GameplayState::SHOOTING : GameplayState::AIMING;
                        auto stickView = registry.view<CueStickComponent>();
                        for (auto e : stickView)
                        {
                            if (std::isfinite(pkt->cueRotation)) stickView.get<CueStickComponent>(e).rotation = pkt->cueRotation;
                            if (std::isfinite(pkt->cuePower)) stickView.get<CueStickComponent>(e).power = std::clamp(pkt->cuePower, 0.0f, 1.0f);
                        }
                    }
                    else if (game.currentGameState == GameplayState::FOUL)
                    {
                        float minX = game.restrictBallInHandToKitchen ? TableConstants::HEAD_STRING_X : TableConstants::PLAY_MIN_X;
                        game.ballInHandPos.x = std::clamp(pkt->bihX, minX, TableConstants::PLAY_MAX_X);
                        game.ballInHandPos.z = std::clamp(pkt->bihZ, TableConstants::PLAY_MIN_Z, TableConstants::PLAY_MAX_Z);
                        game.ballInHandPos.y = TableConstants::BALL_REST_Y;

                        auto ballView = registry.view<BallComponent, TransformComponent, PhysicsComponent>();
                        for (auto e : ballView)
                        {
                            if (ballView.get<BallComponent>(e).group == BallGroup::CUE)
                            {
                                ballView.get<TransformComponent>(e).position = game.ballInHandPos;
                                physSetup->GetSystem()->GetBodyInterface().SetPosition(
                                    ballView.get<PhysicsComponent>(e).bodyID,
                                    JPH::Vec3(game.ballInHandPos.x, game.ballInHandPos.y, game.ballInHandPos.z),
                                    JPH::EActivation::DontActivate
                                );
                                break;
                            }
                        }
                    }
                }
                else if (isCurrentShooter && pktType == PKT_SHOT_REQUEST && ev.packet->dataLength >= sizeof(PktShotRequest))
                {
                    auto* pkt = reinterpret_cast<const PktShotRequest*>(ev.packet->data);
                    ExecuteSanitizedServerShot(registry, physSetup, pkt->rotation, pkt->power);
                    BroadcastAuthoritativeTableState(registry, netSetup);
                }
                else if (isCurrentShooter && pktType == PKT_BALL_IN_HAND && ev.packet->dataLength >= sizeof(PktBallInHand))
                {
                    auto* pkt = reinterpret_cast<const PktBallInHand*>(ev.packet->data);
                    if (pkt->confirmed)
                    {
                        ExecuteSanitizedServerBallInHand(registry, physSetup, pkt->x, pkt->z);
                        BroadcastAuthoritativeTableState(registry, netSetup);
                    }
                }
                else if (isCurrentShooter && pktType == PKT_DECISION_MADE && ev.packet->dataLength >= sizeof(PktDecision))
                {
                    auto* pkt = reinterpret_cast<const PktDecision*>(ev.packet->data);
                    if ((PendingDecision)pkt->decisionType == PendingDecision::CHOOSE_GROUP)
                    {
                        BallGroup chosen = (pkt->value == (uint8_t)BallGroup::STRIPE) ? BallGroup::STRIPE : BallGroup::SOLID;
                        RulesSystem::AssignPlayerGroups(registry, game.activePlayer, chosen);
                        RulesSystem::TransitionToPlayerTurnStart(registry, game);
                    }
                    else if ((PendingDecision)pkt->decisionType == PendingDecision::CALL_POCKET)
                    {
                        game.calledPocket = (PocketLocation)std::clamp((int)pkt->value, 0, 5);
                        game.pendingDecision = PendingDecision::NONE;
                        game.currentGameState = GameplayState::AIMING;
                        RulesSystem::SetCueStickVisibility(registry, true);
                    }
                    BroadcastAuthoritativeTableState(registry, netSetup);
                }
            }
            enet_packet_destroy(ev.packet);
        }
        else if (ev.type == ENET_EVENT_TYPE_DISCONNECT)
        {
            uint32_t droppedID = (uint32_t)(uintptr_t)ev.peer->data;
            for (int i = 1; i < 4; ++i)
            {
                if (game.lobbySlots[i].isOccupied && game.lobbySlots[i].assignedPeerID == droppedID)
                {
                    if (game.currentGameState == GameplayState::MENU)
                    {
                        game.lobbySlots[i] = PlayerSlotConfig{};
                        BroadcastLobbyState(registry, netSetup, false);
                    }
                    else
                    {
                        game.lobbySlots[i].isDisconnected = true;
                        game.disconnectedSlotIndex = i;
                    }
                    break;
                }
            }
        }
    }
}

void NetworkSystem::ProcessClientEvents(entt::registry& registry, NetworkSetup* netSetup, PhysicsSetup* physSetup)
{
    auto& game = registry.ctx().get<GameStateResource>();
    ENetEvent ev;

    // Poll ENet events (note: on Windows, if the remote process closes its UDP port abruptly,
    // enet_host_service can return < 0 on WSAECONNRESET)
    int serviceRes = 0;
    while ((serviceRes = enet_host_service(netSetup->GetHost(), &ev, 0)) > 0)
    {
        lastPacketFromHostTime = GetTime();

        if (ev.type == ENET_EVENT_TYPE_CONNECT)
        {
            netSetup->SetClientConnected(true);
            game.clientLostConnection = false;
        }
        else if (ev.type == ENET_EVENT_TYPE_RECEIVE)
        {
            if (ev.packet->dataLength >= 1)
            {
                uint8_t pktType = ev.packet->data[0];
                if (pktType == PKT_WELCOME_PEER_ID && ev.packet->dataLength >= sizeof(PktWelcome))
                {
                    auto* pkt = reinterpret_cast<const PktWelcome*>(ev.packet->data);
                    netSetup->SetLocalPeerID(pkt->assignedPeerID);
                    netSetup->SetClientConnected(true);
                    game.clientLostConnection = false;
                }
                else if (pktType == PKT_LOBBY_STATE && ev.packet->dataLength >= sizeof(PktLobbyState))
                {
                    auto* pkt = reinterpret_cast<const PktLobbyState*>(ev.packet->data);
                    for (int i = 0; i < 4; ++i) game.lobbySlots[i] = pkt->slots[i];
                    if (pkt->startMatch && game.currentGameState == GameplayState::MENU)
                    {
                        game.matchMode = MatchMode::LAN_MULTIPLAYER;
                        RulesSystem::ConfigureMatchPlayers(registry, physSetup);
                    }
                }
                else if (pktType == PKT_TABLE_SYNC)
                {
                    ApplyAuthoritativeTableState(registry, netSetup, physSetup, ev.packet->data, ev.packet->dataLength);
                }
            }
            enet_packet_destroy(ev.packet);
        }
        else if (ev.type == ENET_EVENT_TYPE_DISCONNECT)
        {
            netSetup->SetClientConnected(false);
            if (game.currentGameState != GameplayState::MENU)
            {
                game.clientLostConnection = true;
            }
            else
            {
                netSetup->Disconnect();
            }
            return;
        }
    }

    // Detect sudden server crash / window close (socket error < 0, peer zombie, or >3.5s silence in-match)
    bool peerDead = (!netSetup->GetServerPeer() ||
                     netSetup->GetServerPeer()->state == ENET_PEER_STATE_DISCONNECTED ||
                     netSetup->GetServerPeer()->state == ENET_PEER_STATE_ZOMBIE);
    bool timedOutInMatch = (game.currentGameState != GameplayState::MENU &&
                            netSetup->IsConnected() &&
                            (GetTime() - lastPacketFromHostTime > 3.5));

    if (serviceRes < 0 || peerDead || timedOutInMatch)
    {
        if (game.currentGameState != GameplayState::MENU && !game.clientLostConnection)
        {
            netSetup->SetClientConnected(false);
            game.clientLostConnection = true;
        }
    }
}

void NetworkSystem::BroadcastLobbyState(entt::registry& registry, NetworkSetup* netSetup, bool startMatchNow)
{
    if (!netSetup || netSetup->GetRole() != NetworkRole::HOST) return;
    auto& game = registry.ctx().get<GameStateResource>();

    PktLobbyState pkt{};
    pkt.startMatch = startMatchNow;
    for (int i = 0; i < 4; ++i) pkt.slots[i] = game.lobbySlots[i];

    ENetPacket* ep = enet_packet_create(&pkt, sizeof(pkt), ENET_PACKET_FLAG_RELIABLE);
    enet_host_broadcast(netSetup->GetHost(), 0, ep);
}

void NetworkSystem::SendClientLobbyUpdate(NetworkSetup* netSetup, const char* playerName, bool isReady)
{
    if (!netSetup || netSetup->GetRole() != NetworkRole::CLIENT || !netSetup->GetServerPeer()) return;
    PktClientUpdate pkt{};
    std::snprintf(pkt.name, sizeof(pkt.name), "%s", playerName);
    pkt.isReady = isReady;

    ENetPacket* ep = enet_packet_create(&pkt, sizeof(pkt), ENET_PACKET_FLAG_RELIABLE);
    enet_peer_send(netSetup->GetServerPeer(), 0, ep);
}

void NetworkSystem::SendDecisionPacket(NetworkSetup* netSetup, PendingDecision type, uint8_t value)
{
    if (!netSetup || netSetup->GetRole() != NetworkRole::CLIENT || !netSetup->GetServerPeer()) return;
    PktDecision pkt{ PKT_DECISION_MADE, (uint8_t)type, value };
    ENetPacket* ep = enet_packet_create(&pkt, sizeof(pkt), ENET_PACKET_FLAG_RELIABLE);
    enet_peer_send(netSetup->GetServerPeer(), 0, ep);
}

void NetworkSystem::KickSlot(entt::registry& registry, NetworkSetup* netSetup, int slotIdx)
{
    if (slotIdx <= 0 || slotIdx >= 4) return;
    auto& game = registry.ctx().get<GameStateResource>();
    uint32_t targetPeer = game.lobbySlots[slotIdx].assignedPeerID;

    if (netSetup && netSetup->GetHost() && targetPeer != 0)
    {
        for (size_t i = 0; i < netSetup->GetHost()->peerCount; ++i)
        {
            ENetPeer* peer = &netSetup->GetHost()->peers[i];
            if ((uint32_t)(uintptr_t)peer->data == targetPeer)
            {
                enet_peer_disconnect(peer, 0);
                break;
            }
        }
    }

    game.lobbySlots[slotIdx] = PlayerSlotConfig{};
    BroadcastLobbyState(registry, netSetup, false);
}

void NetworkSystem::ReplaceDisconnectedWithAI(entt::registry& registry, NetworkSetup* netSetup, AIDifficulty diff)
{
    auto& game = registry.ctx().get<GameStateResource>();
    int idx = game.disconnectedSlotIndex;
    if (idx < 0 || idx >= 4) return;

    game.lobbySlots[idx].isAI = true;
    game.lobbySlots[idx].isDisconnected = false;
    game.lobbySlots[idx].assignedPeerID = 0;
    game.lobbySlots[idx].aiDifficulty = diff;
    std::snprintf(game.lobbySlots[idx].name, 32, "Bot (Replaced)");

    if (idx < (int)game.activePlayers.size() && registry.valid(game.activePlayers[idx]))
    {
        auto& pComp = registry.get<PlayerComponent>(game.activePlayers[idx]);
        pComp.isHumanPlayer = false;
        pComp.networkPeerID = 0;
        pComp.aiDifficulty = diff;
        std::snprintf(pComp.name, 32, "Bot (Replaced)");
    }

    game.disconnectedSlotIndex = -1;
    BroadcastLobbyState(registry, netSetup, false);
    BroadcastAuthoritativeTableState(registry, netSetup);
}

void NetworkSystem::BroadcastAuthoritativeTableState(entt::registry& registry, NetworkSetup* netSetup)
{
    if (!netSetup || netSetup->GetRole() != NetworkRole::HOST) return;
    auto& game = registry.ctx().get<GameStateResource>();

    PktTableSync pkt{};
    pkt.gameState = game.currentGameState;
    pkt.pendingDecision = game.pendingDecision;
    pkt.isTableOpen = game.isTableOpen;
    pkt.isBreakShot = game.isBreakShot;
    pkt.restrictToKitchen = game.restrictBallInHandToKitchen;
    pkt.calledPocket = game.calledPocket;
    pkt.bihX = game.ballInHandPos.x;
    pkt.bihZ = game.ballInHandPos.z;

    auto stickView = registry.view<CueStickComponent>();
    for (auto e : stickView)
    {
        pkt.cueRotation = stickView.get<CueStickComponent>(e).rotation;
        pkt.cuePower = stickView.get<CueStickComponent>(e).power;
        break;
    }

    pkt.activePlayerIdx = 0;
    for (size_t i = 0; i < game.activePlayers.size() && i < 4; ++i)
    {
        if (game.activePlayers[i] == game.activePlayer) pkt.activePlayerIdx = (uint8_t)i;
        pkt.playerGroups[i] = registry.get<PlayerComponent>(game.activePlayers[i]).playerGroup;
    }

    pkt.sunkCount = (uint8_t)std::min<size_t>(game.ballsSunk.size(), 16);
    for (uint8_t i = 0; i < pkt.sunkCount; ++i)
    {
        pkt.sunkBalls[i] = (uint8_t)game.ballsSunk[i];
    }

    auto ballView = registry.view<BallComponent, TransformComponent, RenderComponent>();
    for (auto e : ballView)
    {
        const auto& b = ballView.get<BallComponent>(e);
        if (b.number < 0 || b.number > 15) continue;
        const auto& t = ballView.get<TransformComponent>(e);
        const auto& r = ballView.get<RenderComponent>(e);

        pkt.balls[b.number] = {
            (uint8_t)b.number,
            t.position.x, t.position.y, t.position.z,
            t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w,
            r.isVisible,
            registry.all_of<PocketedTag>(e)
        };
    }

    ENetPacket* ep = enet_packet_create(&pkt, sizeof(pkt), 0);
    enet_host_broadcast(netSetup->GetHost(), 1, ep);
}

void NetworkSystem::ApplyAuthoritativeTableState(entt::registry& registry, NetworkSetup* netSetup, PhysicsSetup* physSetup, const uint8_t* data, size_t len)
{
    if (len < sizeof(PktTableSync)) return;
    const auto* pkt = reinterpret_cast<const PktTableSync*>(data);
    auto& game = registry.ctx().get<GameStateResource>();

    if (pkt->activePlayerIdx < game.activePlayers.size())
    {
        game.activePlayer = game.activePlayers[pkt->activePlayerIdx];
    }

    bool isLocalPlayerShooting = (registry.valid(game.activePlayer) &&
        registry.get<PlayerComponent>(game.activePlayer).networkPeerID == netSetup->GetLocalPeerID());

    // Do NOT overwrite the active Client's local AIMING <-> SHOOTING state while they are charging a shot!
    if (isLocalPlayerShooting &&
        (game.currentGameState == GameplayState::AIMING || game.currentGameState == GameplayState::SHOOTING) &&
        (pkt->gameState == GameplayState::AIMING || pkt->gameState == GameplayState::SHOOTING))
    {
        // Keep Client's smooth local AIMING / SHOOTING state
    }
    else
    {
        game.currentGameState = pkt->gameState;
    }

    game.pendingDecision = pkt->pendingDecision;
    game.isTableOpen = pkt->isTableOpen;
    game.isBreakShot = pkt->isBreakShot;
    game.restrictBallInHandToKitchen = pkt->restrictToKitchen;
    if (!isLocalPlayerShooting || game.currentGameState != GameplayState::PLAYER_DECISION)
    {
        game.calledPocket = pkt->calledPocket;
    }

    // If spectating another player, update our local cue stick and Ball-in-Hand preview from the network!
    if (!isLocalPlayerShooting)
    {
        game.ballInHandPos = { pkt->bihX, TableConstants::BALL_REST_Y, pkt->bihZ };
        auto stickView = registry.view<CueStickComponent>();
        for (auto e : stickView)
        {
            stickView.get<CueStickComponent>(e).rotation = pkt->cueRotation;
            stickView.get<CueStickComponent>(e).power = pkt->cuePower;
        }
    }

    // Sync pocketed balls and rebuild player HUD trays
    game.ballsSunk.clear();
    for (uint8_t i = 0; i < pkt->sunkCount && i < 16; ++i)
    {
        game.ballsSunk.push_back(pkt->sunkBalls[i]);
    }

    for (size_t i = 0; i < game.activePlayers.size() && i < 4; ++i)
    {
        auto& pComp = registry.get<PlayerComponent>(game.activePlayers[i]);
        pComp.playerGroup = pkt->playerGroups[i];
        pComp.ballsSunk.clear();

        for (int bNum : game.ballsSunk)
        {
            BallGroup bGrp = (bNum >= 1 && bNum <= 7) ? BallGroup::SOLID :
                             (bNum >= 9 && bNum <= 15) ? BallGroup::STRIPE : BallGroup::EIGHT;
            if (pComp.playerGroup != BallGroup::UNKNOWN && pComp.playerGroup == bGrp)
            {
                pComp.ballsSunk.push_back(bNum);
            }
        }
    }

    auto& bi = physSetup->GetSystem()->GetBodyInterface();
    auto ballView = registry.view<BallComponent, TransformComponent, PhysicsComponent, RenderComponent>();
    for (auto e : ballView)
    {
        const auto& b = ballView.get<BallComponent>(e);
        if (b.number < 0 || b.number > 15) continue;

        // While the local Client is dragging Ball-in-Hand, don't snap their cue ball back to old server coords
        if (b.group == BallGroup::CUE && isLocalPlayerShooting && game.currentGameState == GameplayState::FOUL)
        {
            continue;
        }

        const auto& netB = pkt->balls[b.number];
        auto& t = ballView.get<TransformComponent>(e);
        auto& r = ballView.get<RenderComponent>(e);
        auto& p = ballView.get<PhysicsComponent>(e);

        t.position = { netB.px, netB.py, netB.pz };
        t.rotation = { netB.rx, netB.ry, netB.rz, netB.rw };
        r.isVisible = netB.visible;

        if (netB.pocketed && !registry.all_of<PocketedTag>(e)) registry.emplace<PocketedTag>(e);
        else if (!netB.pocketed && registry.all_of<PocketedTag>(e)) registry.remove<PocketedTag>(e);

        bi.SetPositionAndRotation(
            p.bodyID,
            JPH::Vec3(netB.px, netB.py, netB.pz),
            JPH::Quat(netB.rx, netB.ry, netB.rz, netB.rw),
            JPH::EActivation::DontActivate
        );
    }

    bool showStick = (game.currentGameState == GameplayState::AIMING || game.currentGameState == GameplayState::SHOOTING);
    RulesSystem::SetCueStickVisibility(registry, showStick);
}

#endif // !defined(__EMSCRIPTEN__)
