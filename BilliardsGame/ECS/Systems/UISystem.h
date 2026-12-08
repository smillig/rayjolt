#pragma once

#include <entt/entt.hpp>
#include <raylib.h>

class PhysicsSetup;
class NetworkSetup;
class NetworkSystem;

struct UIAssets
{
    Font customFont{};
    Texture2D nameTagTexture{};
    Texture2D nameTagTextureActive{};
    Texture2D ballSlotsTexture{};
    Texture2D ballIcons[16]{};
    Texture2D pauseMenuBg{};
    Texture2D buttonNormal{};
    Texture2D buttonHover{};
    bool isLoaded = false;
};

struct ResolutionPreset
{
    const char* label;
    int width;
    int height;
};

enum class MenuScreen
{
    MAIN_ROOT = 0,
    PLAY_MODE_SELECT,
    SINGLE_PLAYER_LOBBY,
    LOCAL_MP_LOBBY,
    LAN_SELECT,
    LAN_HOST_LOBBY,
    LAN_JOIN_LOBBY,
    OPTIONS_ROOT,
    OPTIONS_GRAPHICS,
    OPTIONS_SOUND,
    OPTIONS_CONTROLS
};

class UISystem
{
public:
    UISystem();
    ~UISystem();

    void Init();
    void UnloadUITextures();
    void Update(entt::registry& registry, PhysicsSetup* setup, NetworkSetup* netSetup, NetworkSystem* netSys);

private:
    UIAssets UiAssets;
    bool IsDebug = false;

    MenuScreen currentMenu = MenuScreen::MAIN_ROOT;
    bool openedOptionsFromPause = false;

    // Graphics & Audio Settings State
    bool isWindowedMode = true;
    bool isResDropdownOpen = false;
    int selectedResolutionIndex = 0;
    int activeSliderID = 0;
    int activeTextInputID = 0;
    float savedBgmVolume = 0.5f;
    float savedSfxVolume = 0.8f;
    bool audioSettingsSynced = false;
    bool iniHadInvalidValues = false;

    // Lobby Setup Buffers
    char p1NameBuf[32] = "Player 1";
    char p2NameBuf[32] = "Player 2";
    char joinIpBuf[32] = "127.0.0.1";
    char portBuf[16]   = "54321";
    int selectedBindIpIdx = 0;
    int spDifficultyIdx = 1; // 0 = Easy, 1 = Medium, 2 = Hard
    bool localCoOpMode = false;
    bool clientReadyState = false;

    static constexpr int NUM_RESOLUTIONS = 4;
    static constexpr ResolutionPreset RESOLUTIONS[NUM_RESOLUTIONS] = {
        { "1280 x 720 (720p)",   1280, 720  },
        { "1920 x 1080 (1080p)", 1920, 1080 },
        { "2560 x 1440 (2K)",    2560, 1440 },
        { "3840 x 2160 (4K)",    3840, 2160 }
    };

    void RegisterImGuiSettingsHandler();
    void UnregisterImGuiSettingsHandler();
    void SanitizeSettings();
    void SaveSettingsToIni();
    float GetUIScale() const;
    void ApplyDisplaySettings();

    const char* GetBallSpritePath(int number);
    void RenderMainMenuFlow(entt::registry& registry, PhysicsSetup* setup, NetworkSetup* netSetup, NetworkSystem* netSys);
    void RenderGameplayHUD(entt::registry& registry);
    void RenderPauseMainMenu(entt::registry& registry, PhysicsSetup* setup, NetworkSetup* netSetup);
    void RenderOptionsMenu(entt::registry& registry);
    void RenderGraphicsSettingsMenu(entt::registry& registry);
    void RenderSoundSettingsMenu(entt::registry& registry);
    void RenderControlsSettingsMenu(entt::registry& registry);
    void RenderChooseGroupPopup(entt::registry& registry, NetworkSetup* netSetup, NetworkSystem* netSys);
    void RenderEndGamePopup(entt::registry& registry, PhysicsSetup* setup, NetworkSetup* netSetup);
#if !defined(__EMSCRIPTEN__)
    void RenderClientConnectionLostPopup(entt::registry& registry, NetworkSetup* netSetup);
    void RenderDisconnectPopup(entt::registry& registry, NetworkSetup* netSetup, NetworkSystem* netSys);
#endif
    void RenderDebugImGui(entt::registry& registry, PhysicsSetup* setup);

    void DrawMenuPanel(float& outBgX, float& outBgY, float& outBgW, float& outBgH);
    void DrawTextureScaled(Texture2D texture, Vector2 pos, float scale, Color tint = WHITE);
    bool DrawCustomButton(entt::registry& registry, Rectangle bounds, const char* text, float fontSize);
    bool DrawCustomCheckbox(entt::registry& registry, Rectangle boxBounds, const char* label, bool& isChecked, float fontSize);
    bool DrawCustomSlider(int sliderID, Rectangle barBounds, const char* label, float& value, float fontSize);
    bool DrawCustomTextInput(int inputID, Rectangle boxBounds, const char* label, char* buffer, size_t maxLen, float fontSize);
    void DrawCenteredText(Font font, const char* text, Vector2 center, float fontSize, float spacing, Color tint);
};
