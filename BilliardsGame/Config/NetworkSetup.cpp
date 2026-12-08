#if !defined(__EMSCRIPTEN__)

#include "NetworkSetup.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <random>

namespace
{
#pragma pack(push, 1)
    struct LanBeaconPacket
    {
        uint32_t magic = 0x42494C4C; // "BILL"
        uint8_t isResponse = 0;
        uint16_t gamePort = 54321;
        uint8_t currentPlayers = 1;
        uint8_t maxPlayers = 4;
        uint32_t serverInstanceId = 0;
        char advertisedIP[46] = "";
        char hostName[32] = "Billiards Host";
    };
#pragma pack(pop)
}

NetworkSetup::NetworkSetup()
{
    std::random_device rd;
    serverInstanceId = rd();
    if (serverInstanceId == 0) serverInstanceId = 1;
    DetectLocalInterfaces();
}

NetworkSetup::~NetworkSetup()
{
    Disconnect();
    StopDiscoverySocket();
}

void NetworkSetup::DetectLocalInterfaces()
{
    localIPs.clear();
    localIPs.push_back("127.0.0.1");
    localIPs.push_back("0.0.0.0");

    ENetSocket tempSock = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
    if (tempSock != ENET_SOCKET_NULL)
    {
        ENetAddress probeAddr{};
        enet_address_set_host(&probeAddr, "8.8.8.8");
        probeAddr.port = 53;
        if (enet_socket_connect(tempSock, &probeAddr) == 0)
        {
            ENetAddress localAddr{};
            if (enet_socket_get_address(tempSock, &localAddr) == 0)
            {
                char ipStr[64] = { 0 };
                if (enet_address_get_host_ip(&localAddr, ipStr, sizeof(ipStr)) == 0)
                {
                    std::string detected(ipStr);
                    if (detected != "127.0.0.1" && detected != "0.0.0.0")
                    {
                        localIPs.push_back(detected);
                    }
                }
            }
        }
        enet_socket_destroy(tempSock);
    }
}

bool NetworkSetup::StartHost(const char* bindIP, uint16_t port)
{
    Disconnect();
    StopDiscoverySocket();

    ENetAddress address{};
    address.port = port;
    if (!bindIP || std::strcmp(bindIP, "0.0.0.0") == 0)
    {
        address.host = ENET_HOST_ANY;
        boundIP = "0.0.0.0";
    }
    else
    {
        enet_address_set_host(&address, bindIP);
        boundIP = bindIP;
    }

    netHost = enet_host_create(&address, 8, 2, 0, 0);
    if (!netHost) return false;

    role = NetworkRole::HOST;
    localPeerID = 0;
    activePort = port;

    discoverySocket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
    if (discoverySocket != ENET_SOCKET_NULL)
    {
        enet_socket_set_option(discoverySocket, ENET_SOCKOPT_NONBLOCK, 1);
        enet_socket_set_option(discoverySocket, ENET_SOCKOPT_BROADCAST, 1);
        enet_socket_set_option(discoverySocket, ENET_SOCKOPT_REUSEADDR, 1);

        ENetAddress discAddr{};
        // When hosting strictly on loopback, bind discovery to 127.0.0.1 so LAN broadcasts
        // don't advertise an unreachable 192.x.x.x address.
        if (boundIP == "127.0.0.1")
        {
            enet_address_set_host(&discAddr, "127.0.0.1");
        }
        else
        {
            discAddr.host = ENET_HOST_ANY;
        }
        discAddr.port = DISCOVERY_PORT;
        enet_socket_bind(discoverySocket, &discAddr);
    }

    return true;
}

bool NetworkSetup::ConnectToHost(const char* hostIP, uint16_t port)
{
    Disconnect();
    StopDiscoverySocket();

    if (hostIP) lastConnectedIP = hostIP;
    lastConnectedPort = port;

    netHost = enet_host_create(nullptr, 1, 2, 0, 0);
    if (!netHost) return false;

    ENetAddress address{};
    enet_address_set_host(&address, lastConnectedIP.c_str());
    address.port = port;

    serverPeer = enet_host_connect(netHost, &address, 2, 0);
    if (!serverPeer)
    {
        enet_host_destroy(netHost);
        netHost = nullptr;
        return false;
    }

    // Set shorter ping/timeout intervals so sudden host exits are detected within ~3 seconds
    enet_peer_ping_interval(serverPeer, 500);
    enet_peer_timeout(serverPeer, 4, 1500, 3000);

    role = NetworkRole::CLIENT;
    isClientConnected = false;
    activePort = port;
    return true;
}

bool NetworkSetup::ReconnectToLastHost()
{
    return ConnectToHost(lastConnectedIP.c_str(), lastConnectedPort);
}

void NetworkSetup::Disconnect()
{
    if (netHost)
    {
        // Notify all connected peers immediately before closing socket
        for (size_t i = 0; i < netHost->peerCount; ++i)
        {
            ENetPeer* peer = &netHost->peers[i];
            if (peer->state == ENET_PEER_STATE_CONNECTED)
            {
                enet_peer_disconnect_now(peer, 0);
            }
        }
        enet_host_flush(netHost);
        enet_host_destroy(netHost);
        netHost = nullptr;
    }
    serverPeer = nullptr;
    role = NetworkRole::NONE;
    localPeerID = 0;
    isClientConnected = false;
}

void NetworkSetup::StartClientDiscoveryScan()
{
    StopDiscoverySocket();
    discoveredServers.clear();
    lastBeaconTime = 0.0;

    discoverySocket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
    if (discoverySocket != ENET_SOCKET_NULL)
    {
        enet_socket_set_option(discoverySocket, ENET_SOCKOPT_NONBLOCK, 1);
        enet_socket_set_option(discoverySocket, ENET_SOCKOPT_BROADCAST, 1);
        enet_socket_set_option(discoverySocket, ENET_SOCKOPT_REUSEADDR, 1);

        ENetAddress bindAddr{};
        bindAddr.host = ENET_HOST_ANY;
        bindAddr.port = 0;
        enet_socket_bind(discoverySocket, &bindAddr);
    }
}

void NetworkSetup::StopDiscoverySocket()
{
    if (discoverySocket != ENET_SOCKET_NULL)
    {
        enet_socket_destroy(discoverySocket);
        discoverySocket = ENET_SOCKET_NULL;
    }
}

void NetworkSetup::UpdateDiscovery(double currentTime, const char* hostLobbyName, uint8_t occupiedSlots)
{
    if (discoverySocket == ENET_SOCKET_NULL) return;

    if (role == NetworkRole::HOST)
    {
        ENetAddress senderAddr{};
        LanBeaconPacket incoming{};
        ENetBuffer buf{};
        buf.data = &incoming;
        buf.dataLength = sizeof(incoming);

        while (enet_socket_receive(discoverySocket, &senderAddr, &buf, 1) > 0)
        {
            if (incoming.magic == 0x42494C4C && incoming.isResponse == 0)
            {
                LanBeaconPacket reply{};
                reply.isResponse = 1;
                reply.gamePort = activePort;
                reply.currentPlayers = occupiedSlots;
                reply.maxPlayers = 4;
                reply.serverInstanceId = serverInstanceId;
                if (boundIP != "0.0.0.0")
                {
                    std::snprintf(reply.advertisedIP, sizeof(reply.advertisedIP), "%s", boundIP.c_str());
                }
                else
                {
                    reply.advertisedIP[0] = '\0';
                }
                std::snprintf(reply.hostName, sizeof(reply.hostName), "%s", hostLobbyName ? hostLobbyName : "LAN Host");

                ENetBuffer outBuf{};
                outBuf.data = &reply;
                outBuf.dataLength = sizeof(reply);
                enet_socket_send(discoverySocket, &senderAddr, &outBuf, 1);
            }
        }
    }
    else if (role == NetworkRole::NONE)
    {
        // Prune servers that haven't responded within SERVER_TIMEOUT_SECONDS (5s)
        discoveredServers.erase(
            std::remove_if(discoveredServers.begin(), discoveredServers.end(),
                [currentTime](const DiscoveredLanServer& srv) {
                    return (currentTime - srv.lastSeenTime) > SERVER_TIMEOUT_SECONDS;
                }),
            discoveredServers.end()
        );

        if (currentTime - lastBeaconTime > 1.0)
        {
            lastBeaconTime = currentTime;
            LanBeaconPacket ping{};
            ping.isResponse = 0;

            ENetBuffer outBuf{};
            outBuf.data = &ping;
            outBuf.dataLength = sizeof(ping);

            ENetAddress bcastAddr{ ENET_HOST_BROADCAST, DISCOVERY_PORT };
            enet_socket_send(discoverySocket, &bcastAddr, &outBuf, 1);

            ENetAddress localAddr{};
            enet_address_set_host(&localAddr, "127.0.0.1");
            localAddr.port = DISCOVERY_PORT;
            enet_socket_send(discoverySocket, &localAddr, &outBuf, 1);
        }

        ENetAddress senderAddr{};
        LanBeaconPacket reply{};
        ENetBuffer buf{};
        buf.data = &reply;
        buf.dataLength = sizeof(reply);

        while (enet_socket_receive(discoverySocket, &senderAddr, &buf, 1) > 0)
        {
            if (reply.magic == 0x42494C4C && reply.isResponse == 1)
            {
                reply.hostName[sizeof(reply.hostName) - 1] = '\0';
                reply.advertisedIP[sizeof(reply.advertisedIP) - 1] = '\0';

                char senderIpStr[64] = { 0 };
                enet_address_get_host_ip(&senderAddr, senderIpStr, sizeof(senderIpStr));

                bool hasExplicitBindIP = (reply.advertisedIP[0] != '\0');
                std::string resolvedIP = hasExplicitBindIP ? std::string(reply.advertisedIP) : std::string(senderIpStr);

                bool found = false;
                for (auto& srv : discoveredServers)
                {
                    bool sameInstance = (reply.serverInstanceId != 0 && srv.serverInstanceId == reply.serverInstanceId);
                    bool sameEndpoint = (srv.ipAddress == resolvedIP && srv.port == reply.gamePort);
                    if (sameInstance || sameEndpoint)
                    {
                        if (hasExplicitBindIP)
                        {
                            // Server explicitly advertises its bound IP (handles bind-IP switches immediately)
                            srv.ipAddress = resolvedIP;
                        }
                        else if (srv.ipAddress == "127.0.0.1" && resolvedIP != "127.0.0.1")
                        {
                            // For 0.0.0.0 hosts, prefer the LAN IP over loopback without duplicating
                            srv.ipAddress = resolvedIP;
                        }
                        srv.port = reply.gamePort;
                        srv.hostName = reply.hostName;
                        srv.currentPlayers = reply.currentPlayers;
                        srv.maxPlayers = reply.maxPlayers;
                        srv.lastSeenTime = currentTime;
                        if (reply.serverInstanceId != 0) srv.serverInstanceId = reply.serverInstanceId;
                        found = true;
                        break;
                    }
                }
                if (!found && discoveredServers.size() < MAX_DISCOVERED_SERVERS)
                {
                    discoveredServers.push_back({
                        reply.hostName, resolvedIP, reply.gamePort, reply.currentPlayers, reply.maxPlayers,
                        currentTime, reply.serverInstanceId
                    });
                }
            }
        }
    }
}

#endif // !defined(__EMSCRIPTEN__)
