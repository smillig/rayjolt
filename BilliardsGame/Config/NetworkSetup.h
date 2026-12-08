#pragma once

#if !defined(__EMSCRIPTEN__)

#if defined(_WIN32)
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #ifndef NOGDI
        #define NOGDI
    #endif
    #ifndef NOUSER
        #define NOUSER
    #endif
#endif

#include <enet/enet.h>

#if defined(_WIN32)
    #undef Rectangle
    #undef CloseWindow
    #undef ShowCursor
    #undef LoadImage
    #undef DrawText
    #undef DrawTextEx
    #undef min
    #undef max
#endif

#include <cstdint>
#include <string>
#include <vector>

enum class NetworkRole : uint8_t
{
    NONE = 0,
    HOST = 1,
    CLIENT = 2
};

struct DiscoveredLanServer
{
    std::string hostName;
    std::string ipAddress;
    uint16_t port = 54321;
    uint8_t currentPlayers = 1;
    uint8_t maxPlayers = 4;
    double lastSeenTime = 0.0;
    uint32_t serverInstanceId = 0;
};

class NetworkSetup
{
public:
    static constexpr uint16_t DEFAULT_PORT = 54321;
    static constexpr uint16_t DISCOVERY_PORT = 54322;
    static constexpr size_t MAX_DISCOVERED_SERVERS = 30;
    static constexpr double SERVER_TIMEOUT_SECONDS = 5.0;

    NetworkSetup();
    ~NetworkSetup();

    bool StartHost(const char* bindIP, uint16_t port);
    bool ConnectToHost(const char* hostIP, uint16_t port);
    bool ReconnectToLastHost();
    void Disconnect();

    void UpdateDiscovery(double currentTime, const char* hostLobbyName, uint8_t occupiedSlots);

    NetworkRole GetRole() const { return role; }
    ENetHost* GetHost() const { return netHost; }
    ENetPeer* GetServerPeer() const { return serverPeer; }
    uint32_t GetLocalPeerID() const { return localPeerID; }
    void SetLocalPeerID(uint32_t id) { localPeerID = id; }
    bool IsConnected() const { return role == NetworkRole::HOST || (role == NetworkRole::CLIENT && isClientConnected); }
    void SetClientConnected(bool connected) { isClientConnected = connected; }

    const std::string& GetLastHostIP() const { return lastConnectedIP; }
    uint16_t GetLastHostPort() const { return lastConnectedPort; }

    const std::vector<std::string>& GetLocalIPs() const { return localIPs; }
    const std::vector<DiscoveredLanServer>& GetDiscoveredServers() const { return discoveredServers; }

    void StartClientDiscoveryScan();
    void StopDiscoverySocket();

private:
    NetworkRole role = NetworkRole::NONE;
    ENetHost* netHost = nullptr;
    ENetPeer* serverPeer = nullptr;
    uint32_t localPeerID = 0;
    uint16_t activePort = DEFAULT_PORT;
    bool isClientConnected = false;

    std::string lastConnectedIP = "127.0.0.1";
    uint16_t lastConnectedPort = DEFAULT_PORT;

    ENetSocket discoverySocket = ENET_SOCKET_NULL;
    double lastBeaconTime = 0.0;
    uint32_t serverInstanceId = 0;
    std::string boundIP = "0.0.0.0";
    std::vector<std::string> localIPs;
    std::vector<DiscoveredLanServer> discoveredServers;

    void DetectLocalInterfaces();
};

#endif // !defined(__EMSCRIPTEN__)
