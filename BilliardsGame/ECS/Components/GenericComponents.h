#pragma once

#include <raylib.h>
#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/BodyID.h>
#include <entt/entt.hpp>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace TableConstants
{
    static constexpr float SLATE_TOP_Y   = 1.0f;
    static constexpr float BALL_RADIUS   = 0.24f;
    static constexpr float BALL_REST_Y   = SLATE_TOP_Y + BALL_RADIUS; // 1.24f
    static constexpr float HEAD_STRING_X = 6.5f;
    static constexpr float FOOT_SPOT_X   = -6.5f;
    static constexpr float FOOT_SPOT_Z   = 0.0f;
    static constexpr float PLAY_MIN_X    = -12.4f;
    static constexpr float PLAY_MAX_X    = 12.4f;
    static constexpr float PLAY_MIN_Z    = -6.0f;
    static constexpr float PLAY_MAX_Z    = 6.0f;
}

struct TransformComponent 
{
    Vector3 position;
    Quaternion rotation;
    Vector3 scale = Vector3{ 1.0f, 1.0f, 1.0f };
};

struct PhysicsComponent 
{
    JPH::BodyID bodyID;
};

struct RenderComponent 
{
    Model model;
    Color tint = WHITE;
    bool isVisible = true;
    bool isAnimated = false;
};

enum class BallGroup : uint8_t
{
    CUE = 0, SOLID = 1, STRIPE = 2, EIGHT = 3, UNKNOWN = 4, OUT_OF_PLAY = 5
};

enum class PocketLocation : uint8_t
{
    NE = 0, N = 1, NW = 2, SW = 3, S = 4, SE = 5, FL = 6, NA = 7
};

struct BallComponent 
{
    int number;
    BallGroup group;
    PocketLocation sunkInPocket = PocketLocation::NA;
    float radius = TableConstants::BALL_RADIUS;
};

struct PocketMarkerComponent
{
    PocketLocation hoveredPocket = PocketLocation::NA;
    float animRotation = 0.0f;
    float animBob = 0.0f;
};

struct PocketComponent 
{
    float radius;
    PocketLocation pocket = PocketLocation::NA;
};

struct PocketedTag {};

struct RespawnTag 
{
    Vector3 targetPos = { TableConstants::FOOT_SPOT_X, TableConstants::BALL_REST_Y, TableConstants::FOOT_SPOT_Z };
};

struct KillPlaneTag {};

enum class TeamID : uint8_t
{
    TEAM_1 = 0,
    TEAM_2 = 1
};

enum class AIDifficulty : uint8_t
{
    EASY = 0,
    MEDIUM = 1,
    HARD = 2
};

struct PlayerComponent
{
    char name[32] = "Player";
    int playerID = 0;
    uint32_t networkPeerID = 0; // 0 = local/host
    BallGroup playerGroup = BallGroup::UNKNOWN;
    TeamID team = TeamID::TEAM_1;
    bool isHumanPlayer = true;
    AIDifficulty aiDifficulty = AIDifficulty::MEDIUM;
    std::vector<int> ballsSunk;

    PlayerComponent() = default;
    PlayerComponent(const char* inName, int pID, uint32_t netID, BallGroup grp, bool isHuman,
                    TeamID inTeam = TeamID::TEAM_1, AIDifficulty diff = AIDifficulty::MEDIUM)
        : playerID(pID), networkPeerID(netID), playerGroup(grp), team(inTeam), isHumanPlayer(isHuman), aiDifficulty(diff)
    {
        std::snprintf(name, sizeof(name), "%s", inName ? inName : "Player");
    }
};

enum class GameplayState : uint8_t
{
    MENU = 0,
    AIMING = 1,
    SHOOTING = 2,
    RESOLVING = 3,
    EVALUATING = 4,
    FOUL = 5,
    PLAYER_DECISION = 6,
    GAME_RESULT = 7
};

enum class PendingDecision : uint8_t
{
    NONE = 0,
    CHOOSE_GROUP = 1,
    CALL_POCKET = 2
};

enum class FoulReason : uint8_t
{
    NONE = 0,
    SCRATCH = 1,
    BALL_DRIVEN_OFF_TABLE = 2,
    NO_BALL_CONTACTED = 3,
    WRONG_BALL_FIRST = 4
};

enum class GameRuleType : uint8_t
{
    LEAGUE = 0,
    BAR = 1,
    HOUSE = 2
};

enum class MatchMode : uint8_t
{
    SINGLE_PLAYER = 0,
    LOCAL_MULTIPLAYER = 1,
    LAN_MULTIPLAYER = 2
};

struct PlayerSlotConfig
{
    bool isOccupied = false;
    bool isAI = false;
    bool isReady = false;
    bool isDisconnected = false;
    char name[32] = "Empty";
    TeamID team = TeamID::TEAM_1;
    AIDifficulty aiDifficulty = AIDifficulty::MEDIUM;
    uint32_t assignedPeerID = 0; // 0 = Host/Local, >0 = Client Peer ID
};

struct GameStateResource
{
    GameplayState currentGameState = GameplayState::MENU;
    PendingDecision pendingDecision = PendingDecision::NONE;
    FoulReason lastFoulReason = FoulReason::NONE;
    MatchMode matchMode = MatchMode::SINGLE_PLAYER;

    entt::entity activePlayer = entt::null;
    std::vector<entt::entity> activePlayers;

    int currentTeamIndex = 0;
    int teamMemberTurnIndex[2] = { 0, 0 };

    bool isBreakShot = true;
    bool isTableOpen = true;
    bool isGameEnded = false;
    bool isGamePaused = false;
    bool shouldQuit = false;

    PocketLocation calledPocket = PocketLocation::NA;
    entt::entity winningPlayer = entt::null;
    TeamID winningTeam = TeamID::TEAM_1;
    GameRuleType gameRules = GameRuleType::LEAGUE;
    std::vector<int> ballsSunk;

    Vector3 ballInHandPos = { TableConstants::HEAD_STRING_X, TableConstants::BALL_REST_Y, 0.0f };
    bool isBallInHandValid = true;
    bool restrictBallInHandToKitchen = false;

    PlayerSlotConfig lobbySlots[4]{};
    int disconnectedSlotIndex = -1; // Host popup when a client drops
    bool clientLostConnection = false; // Client popup when host drops/closes

    // Outgoing network request flags
    bool localShotJustFired = false;
    float lastShotRotation = 0.0f;
    float lastShotPower = 0.0f;
    bool localBallInHandConfirmed = false;
    bool localPocketJustCalled = false;
};

// Control Remapping & Multi-Device Input Resource
struct InputBindingsResource
{
    int mouseAimButton   = MOUSE_BUTTON_RIGHT;
    int mouseShootButton = MOUSE_BUTTON_LEFT;
    int mouseOrbitButton = MOUSE_BUTTON_MIDDLE;

    int keyAimLeft       = KEY_A;
    int keyAimRight      = KEY_D;
    int keyShootHold     = KEY_SPACE;
    int keyPause         = KEY_ESCAPE;
    int keyDebugUI       = KEY_F2;
    int keyDebugPhysics  = KEY_F3;

    int gamepadIndex     = 0;
    float aimSensitivity = 1.0f;

    // For UI interactive rebinding ("Press any key...")
    int actionBeingRebound = -1;
};

struct CueStickComponent 
{
    float rotation = 0.0f;
    float pitch = 0.0f;
    float power = 0.0f;
    float powerDirection = 1.0f;
    float distanceOffset = 1.0f;
};

struct TurnReport
{
    bool wasBreakShot = false;
    bool tableWasOpenAtStart = true;
    bool shooterWasOnEightBall = false;
    PocketLocation calledPocketAtStart = PocketLocation::NA;

    entt::entity firstBallHit = entt::null;
    std::vector<entt::entity> ballsPocketed;
    std::vector<entt::entity> ballsDrivenOffTable;
    bool cueBallSunk = false;
    bool cueBallDrivenOffTable = false;
};

enum class SoundEffectType
{
    CUE_HIT = 0,
    BALL_CLACK = 1,
    RAIL_THUD = 2,
    POCKET_DROP = 3,
    UI_CLICK = 4
};

struct SoundEvent
{
    SoundEffectType type;
    float intensity = 1.0f;
};

struct AudioStateResource
{
    float bgmVolume = 0.5f;
    float sfxVolume = 0.8f;
    std::vector<SoundEvent> eventQueue;

    void PlaySFX(SoundEffectType type, float intensity = 1.0f)
    {
        float clamped = std::clamp(intensity, 0.05f, 1.0f);
        eventQueue.push_back({ type, clamped });
    }
};

struct RenderSettingsResource
{
    bool shadowsEnabled = true;
    bool vsyncEnabled   = true;
    int  targetFPS      = 5000;
};
