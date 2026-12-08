#include "UISystem.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "../Components/GenericComponents.h"
#include "../../Config/PhysicsSetup.h"
#if !defined(__EMSCRIPTEN__)
#include "../../Config/NetworkSetup.h"
#include "NetworkSystem.h"
#endif
#include "RulesSystem.h"
#include "../../Core/EmbeddedAssets.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace
{
    constexpr bool  DEFAULT_WINDOWED_MODE    = true;
    constexpr int   DEFAULT_RESOLUTION_INDEX = 0;
    constexpr float DEFAULT_BGM_VOLUME       = 0.5f;
    constexpr float DEFAULT_SFX_VOLUME       = 0.8f;

    // Static backing store so ImGui's final SaveIniSettingsToDisk during rlImGuiShutdown()
    // (which runs after ~UISystem()) never reads freed UISystem memory.
    struct PersistedBilliardsSettings
    {
        bool  isWindowedMode  = DEFAULT_WINDOWED_MODE;
        int   resolutionIndex = DEFAULT_RESOLUTION_INDEX;
        float bgmVolume       = DEFAULT_BGM_VOLUME;
        float sfxVolume       = DEFAULT_SFX_VOLUME;
    };

    PersistedBilliardsSettings sPersistedSettings{};
}

UISystem::UISystem() { Init(); }
UISystem::~UISystem()
{
    SaveSettingsToIni();
    UnregisterImGuiSettingsHandler();
    UnloadUITextures();
}

float UISystem::GetUIScale() const
{
    return std::min((float)GetScreenWidth() / 1920.0f, (float)GetScreenHeight() / 1080.0f);
}

void UISystem::SanitizeSettings()
{
    if (selectedResolutionIndex < 0 || selectedResolutionIndex >= NUM_RESOLUTIONS)
    {
        selectedResolutionIndex = DEFAULT_RESOLUTION_INDEX;
        iniHadInvalidValues = true;
    }

    if (!std::isfinite(savedBgmVolume) || savedBgmVolume < 0.0f || savedBgmVolume > 1.0f)
    {
        savedBgmVolume = DEFAULT_BGM_VOLUME;
        iniHadInvalidValues = true;
    }

    if (!std::isfinite(savedSfxVolume) || savedSfxVolume < 0.0f || savedSfxVolume > 1.0f)
    {
        savedSfxVolume = DEFAULT_SFX_VOLUME;
        iniHadInvalidValues = true;
    }

    sPersistedSettings.isWindowedMode  = isWindowedMode;
    sPersistedSettings.resolutionIndex = std::clamp(selectedResolutionIndex, 0, NUM_RESOLUTIONS - 1);
    sPersistedSettings.bgmVolume       = std::clamp(savedBgmVolume, 0.0f, 1.0f);
    sPersistedSettings.sfxVolume       = std::clamp(savedSfxVolume, 0.0f, 1.0f);
}

void UISystem::ApplyDisplaySettings()
{
    SanitizeSettings();
    selectedResolutionIndex = std::clamp(selectedResolutionIndex, 0, NUM_RESOLUTIONS - 1);

    int targetW = RESOLUTIONS[selectedResolutionIndex].width;
    int targetH = RESOLUTIONS[selectedResolutionIndex].height;
    bool currentlyFullscreen = IsWindowFullscreen();

    if (!isWindowedMode)
    {
        SetWindowSize(targetW, targetH);
        if (!currentlyFullscreen) ToggleFullscreen();
    }
    else
    {
        if (currentlyFullscreen) ToggleFullscreen();
        SetWindowSize(targetW, targetH);
        int monitor = GetCurrentMonitor();
        int posX = std::max(0, (GetMonitorWidth(monitor) - targetW) / 2);
        int posY = std::max(30, (GetMonitorHeight(monitor) - targetH) / 2);
        SetWindowPosition(posX, posY);
    }
    SaveSettingsToIni();
}

void UISystem::RegisterImGuiSettingsHandler()
{
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx) return;

    SanitizeSettings();

    ImGuiSettingsHandler iniHandler{};
    iniHandler.TypeName = "BilliardsSettings";
    iniHandler.TypeHash = ImHashStr("BilliardsSettings");
    iniHandler.UserData = this;
    iniHandler.ReadOpenFn = [](ImGuiContext*, ImGuiSettingsHandler* h, const char*) -> void* { return h->UserData; };
    iniHandler.ReadLineFn = [](ImGuiContext*, ImGuiSettingsHandler*, void* entry, const char* line) {
        auto* ui = static_cast<UISystem*>(entry);
        if (!ui) return;
        if (std::strncmp(line, "Windowed=", 9) == 0)
        {
            char* endPtr = nullptr;
            long val = std::strtol(line + 9, &endPtr, 10);
            if (endPtr == line + 9 || (val != 0 && val != 1))
            {
                ui->isWindowedMode = DEFAULT_WINDOWED_MODE;
                ui->iniHadInvalidValues = true;
            }
            else
            {
                ui->isWindowedMode = (val != 0);
            }
        }
        else if (std::strncmp(line, "ResolutionIndex=", 16) == 0)
        {
            char* endPtr = nullptr;
            long val = std::strtol(line + 16, &endPtr, 10);
            if (endPtr == line + 16 || val < 0 || val >= NUM_RESOLUTIONS)
            {
                ui->selectedResolutionIndex = DEFAULT_RESOLUTION_INDEX;
                ui->iniHadInvalidValues = true;
            }
            else
            {
                ui->selectedResolutionIndex = static_cast<int>(val);
            }
        }
        else if (std::strncmp(line, "BgmVolume=", 10) == 0)
        {
            char* endPtr = nullptr;
            float val = std::strtof(line + 10, &endPtr);
            if (endPtr == line + 10 || !std::isfinite(val) || val < 0.0f || val > 1.0f)
            {
                ui->savedBgmVolume = DEFAULT_BGM_VOLUME;
                ui->iniHadInvalidValues = true;
            }
            else
            {
                ui->savedBgmVolume = val;
            }
        }
        else if (std::strncmp(line, "SfxVolume=", 10) == 0)
        {
            char* endPtr = nullptr;
            float val = std::strtof(line + 10, &endPtr);
            if (endPtr == line + 10 || !std::isfinite(val) || val < 0.0f || val > 1.0f)
            {
                ui->savedSfxVolume = DEFAULT_SFX_VOLUME;
                ui->iniHadInvalidValues = true;
            }
            else
            {
                ui->savedSfxVolume = val;
            }
        }
    };
    iniHandler.WriteAllFn = [](ImGuiContext*, ImGuiSettingsHandler* h, ImGuiTextBuffer* buf) {
        if (auto* ui = static_cast<UISystem*>(h->UserData))
        {
            ui->SanitizeSettings();
        }

        int safeResIdx = std::clamp(sPersistedSettings.resolutionIndex, 0, NUM_RESOLUTIONS - 1);
        float safeBgm  = std::isfinite(sPersistedSettings.bgmVolume)
            ? std::clamp(sPersistedSettings.bgmVolume, 0.0f, 1.0f)
            : DEFAULT_BGM_VOLUME;
        float safeSfx  = std::isfinite(sPersistedSettings.sfxVolume)
            ? std::clamp(sPersistedSettings.sfxVolume, 0.0f, 1.0f)
            : DEFAULT_SFX_VOLUME;

        buf->appendf("[BilliardsSettings][Config]\nWindowed=%d\nResolutionIndex=%d\nBgmVolume=%.3f\nSfxVolume=%.3f\n\n",
                     sPersistedSettings.isWindowedMode ? 1 : 0, safeResIdx, safeBgm, safeSfx);
    };
    ctx->SettingsHandlers.push_back(iniHandler);

    if (ImGui::GetIO().IniFilename && FileExists(ImGui::GetIO().IniFilename))
    {
        iniHadInvalidValues = false;
        ImGui::LoadIniSettingsFromDisk(ImGui::GetIO().IniFilename);
        SanitizeSettings();
        ApplyDisplaySettings();
        if (iniHadInvalidValues)
        {
            SaveSettingsToIni();
            iniHadInvalidValues = false;
        }
    }
}

void UISystem::UnregisterImGuiSettingsHandler()
{
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx) return;

    // Detach UISystem* so ImGui's final shutdown save writes from sPersistedSettings
    // instead of dereferencing freed UISystem memory.
    const ImGuiID targetHash = ImHashStr("BilliardsSettings");
    for (int i = 0; i < ctx->SettingsHandlers.Size; ++i)
    {
        if (ctx->SettingsHandlers[i].TypeHash == targetHash)
        {
            ctx->SettingsHandlers[i].UserData = nullptr;
        }
    }
}

void UISystem::SaveSettingsToIni()
{
    SanitizeSettings();
    selectedResolutionIndex = std::clamp(selectedResolutionIndex, 0, NUM_RESOLUTIONS - 1);
    savedBgmVolume = std::clamp(savedBgmVolume, 0.0f, 1.0f);
    savedSfxVolume = std::clamp(savedSfxVolume, 0.0f, 1.0f);

    if (!ImGui::GetCurrentContext()) return;
    ImGui::MarkIniSettingsDirty();
    if (ImGui::GetIO().IniFilename) ImGui::SaveIniSettingsToDisk(ImGui::GetIO().IniFilename);
}

const char* UISystem::GetBallSpritePath(int number) 
{
    switch (number) {
        case 0:  return "Assets/UI/CueBallSprite.png";
        case 1:  return "Assets/UI/OneBallSprite.png";
        case 2:  return "Assets/UI/TwoBallSprite.png";
        case 3:  return "Assets/UI/ThreeBallSprite.png";
        case 4:  return "Assets/UI/FourBallSprite.png";
        case 5:  return "Assets/UI/FiveBallSprite.png";
        case 6:  return "Assets/UI/SixBallSprite.png";
        case 7:  return "Assets/UI/SevenBallSprite.png";
        case 8:  return "Assets/UI/EightBallSprite.png";
        case 9:  return "Assets/UI/NineBallSprite.png";
        case 10: return "Assets/UI/TenBallSprite.png";
        case 11: return "Assets/UI/ElevenBallSprite.png";
        case 12: return "Assets/UI/TwelveBallSprite.png";
        case 13: return "Assets/UI/ThirteenBallSprite.png";
        case 14: return "Assets/UI/FourteenBallSprite.png";
        case 15: return "Assets/UI/FifteenBallSprite.png";
        default: return "Assets/UI/CueBallSprite.png";
    }
}

void UISystem::Init()
{
    std::string fontPath = "Assets/UI/Fonts/Niagaraphobia.otf";
    if (EmbeddedAssets::Exists(fontPath.c_str()) || FileExists(fontPath.c_str())) {
        UiAssets.customFont = LoadFontEx(fontPath.c_str(), 128, nullptr, 0);
        SetTextureFilter(UiAssets.customFont.texture, TEXTURE_FILTER_BILINEAR);
    } else {
        UiAssets.customFont = GetFontDefault();
    }

    auto loadSmooth = [](const char* p) -> Texture2D {
        Texture2D t = LoadTexture(p);
        if (t.id > 0) SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
        return t;
    };

    UiAssets.nameTagTexture       = loadSmooth("Assets/UI/NameTagGrey.png");
    UiAssets.nameTagTextureActive = loadSmooth("Assets/UI/NameTagActive.png");
    UiAssets.ballSlotsTexture     = loadSmooth("Assets/UI/BallGroupUIPane.png");
    UiAssets.pauseMenuBg          = loadSmooth("Assets/UI/GlassMainMenu.png");
    UiAssets.buttonNormal         = loadSmooth("Assets/UI/GlassButtonDisabled.png");
    UiAssets.buttonHover          = loadSmooth("Assets/UI/GlassButtonHovered.png");

    for (int i = 1; i <= 15; ++i) UiAssets.ballIcons[i] = loadSmooth(GetBallSpritePath(i));

    int initH = GetScreenHeight();
    if (initH >= 2160)      selectedResolutionIndex = 3;
    else if (initH >= 1440) selectedResolutionIndex = 2;
    else if (initH >= 1080) selectedResolutionIndex = 1;
    else                    selectedResolutionIndex = 0;

    isWindowedMode = !IsWindowFullscreen();
    UiAssets.isLoaded = true;
    RegisterImGuiSettingsHandler();
}

void UISystem::Update(entt::registry& registry, PhysicsSetup* setup, NetworkSetup* netSetup, NetworkSystem* netSys)
{
    auto& game = registry.ctx().get<GameStateResource>();
    auto& audio = registry.ctx().get<AudioStateResource>();
    auto& binds = registry.ctx().get<InputBindingsResource>();

    if (!audioSettingsSynced)
    {
        audio.bgmVolume = savedBgmVolume;
        audio.sfxVolume = savedSfxVolume;
        audioSettingsSynced = true;
    }

    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && activeSliderID != 0)
    {
        savedBgmVolume = audio.bgmVolume;
        savedSfxVolume = audio.sfxVolume;
        SaveSettingsToIni();
        activeSliderID = 0;
    }

    if (IsKeyPressed(binds.keyDebugUI)) IsDebug = !IsDebug;

    // Handle Main Menu State
    if (game.currentGameState == GameplayState::MENU)
    {
        RenderMainMenuFlow(registry, setup, netSetup, netSys);
        if (IsDebug) RenderDebugImGui(registry, setup);
        return;
    }

    // In-Game Pause Toggle
    if (IsKeyPressed(binds.keyPause) && !game.isGameEnded && activeTextInputID == 0)
    {
        if (game.isGamePaused)
        {
            if (currentMenu == MenuScreen::OPTIONS_GRAPHICS ||
                currentMenu == MenuScreen::OPTIONS_SOUND ||
                currentMenu == MenuScreen::OPTIONS_CONTROLS)
            {
                currentMenu = MenuScreen::OPTIONS_ROOT;
                isResDropdownOpen = false;
            }
            else if (currentMenu == MenuScreen::OPTIONS_ROOT)
            {
                currentMenu = MenuScreen::MAIN_ROOT;
            }
            else
            {
                game.isGamePaused = false;
            }
        }
        else
        {
            game.isGamePaused = true;
            currentMenu = MenuScreen::MAIN_ROOT;
            isResDropdownOpen = false;
        }
    }

    RenderGameplayHUD(registry);

#if !defined(__EMSCRIPTEN__)
    if (game.clientLostConnection)
    {
        RenderClientConnectionLostPopup(registry, netSetup);
    }
    else if (game.disconnectedSlotIndex >= 0 && netSetup && netSetup->GetRole() == NetworkRole::HOST)
    {
        RenderDisconnectPopup(registry, netSetup, netSys);
    }
    else if (game.isGamePaused)
#else
    if (game.isGamePaused)
#endif
    {
        if (currentMenu == MenuScreen::OPTIONS_ROOT)          RenderOptionsMenu(registry);
        else if (currentMenu == MenuScreen::OPTIONS_GRAPHICS) RenderGraphicsSettingsMenu(registry);
        else if (currentMenu == MenuScreen::OPTIONS_SOUND)    RenderSoundSettingsMenu(registry);
        else if (currentMenu == MenuScreen::OPTIONS_CONTROLS) RenderControlsSettingsMenu(registry);
        else                                                  RenderPauseMainMenu(registry, setup, netSetup);
    }
    else if (game.currentGameState == GameplayState::PLAYER_DECISION && game.pendingDecision == PendingDecision::CHOOSE_GROUP)
    {
        RenderChooseGroupPopup(registry, netSetup, netSys);
    }
    else if (game.currentGameState == GameplayState::GAME_RESULT)
    {
        RenderEndGamePopup(registry, setup, netSetup);
    }

    if (IsDebug) 
    {
        RenderDebugImGui(registry, setup);
    }
}

void UISystem::DrawMenuPanel(float& outBgX, float& outBgY, float& outBgW, float& outBgH)
{
    const float s = GetUIScale();
    float screenW = (float)GetScreenWidth();
    float screenH = (float)GetScreenHeight();
    DrawRectangle(0, 0, (int)screenW, (int)screenH, Fade(BLACK, 0.58f));

    outBgW = UiAssets.pauseMenuBg.width * s;
    outBgH = UiAssets.pauseMenuBg.height * s;
    outBgX = (screenW - outBgW) * 0.5f;
    outBgY = (screenH - outBgH) * 0.5f;
    DrawTextureScaled(UiAssets.pauseMenuBg, { outBgX, outBgY }, s);
}

void UISystem::DrawTextureScaled(Texture2D texture, Vector2 pos, float scale, Color tint)
{
    Rectangle src = { 0.0f, 0.0f, (float)texture.width, (float)texture.height };
    Rectangle dst = { pos.x, pos.y, (float)texture.width * scale, (float)texture.height * scale };
    DrawTexturePro(texture, src, dst, { 0.0f, 0.0f }, 0.0f, tint);
}

void UISystem::RenderMainMenuFlow(entt::registry& registry, PhysicsSetup* setup, NetworkSetup* netSetup, NetworkSystem* netSys)
{
    auto& game = registry.ctx().get<GameStateResource>();
    const float s = GetUIScale();
    float screenW = (float)GetScreenWidth();

    if (currentMenu == MenuScreen::OPTIONS_ROOT)          { RenderOptionsMenu(registry); return; }
    if (currentMenu == MenuScreen::OPTIONS_GRAPHICS)      { RenderGraphicsSettingsMenu(registry); return; }
    if (currentMenu == MenuScreen::OPTIONS_SOUND)         { RenderSoundSettingsMenu(registry); return; }
    if (currentMenu == MenuScreen::OPTIONS_CONTROLS)      { RenderControlsSettingsMenu(registry); return; }

    float bgX, bgY, bgW, bgH;
    DrawMenuPanel(bgX, bgY, bgW, bgH);

    float btnW = UiAssets.buttonNormal.width * s;
    float btnH = UiAssets.buttonNormal.height * s;
    float centerBtnX = (screenW - btnW) * 0.5f;
    float spacing = 14.0f * s;

    const char* diffNames[3] = { "EASY", "MEDIUM", "HARD" };

    if (currentMenu == MenuScreen::MAIN_ROOT)
    {
        DrawCenteredText(UiAssets.customFont, "BILLIARDS", { screenW * 0.5f, bgY + 45.0f * s }, 38.0f * s, 2.0f * s, GOLD);
        float startY = bgY + 115.0f * s;

        if (DrawCustomButton(registry, { centerBtnX, startY, btnW, btnH }, "PLAY", 24.0f * s))
            currentMenu = MenuScreen::PLAY_MODE_SELECT;
        if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing), btnW, btnH }, "OPTIONS", 24.0f * s))
        {
            openedOptionsFromPause = false;
            currentMenu = MenuScreen::OPTIONS_ROOT;
        }
        if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing) * 2.0f, btnW, btnH }, "QUIT", 24.0f * s))
            game.shouldQuit = true;
    }
    else if (currentMenu == MenuScreen::PLAY_MODE_SELECT)
    {
        DrawCenteredText(UiAssets.customFont, "SELECT MODE", { screenW * 0.5f, bgY + 42.0f * s }, 34.0f * s, 2.0f * s, GOLD);
        float startY = bgY + 95.0f * s;

        if (DrawCustomButton(registry, { centerBtnX, startY, btnW, btnH }, "SINGLE PLAYER", 22.0f * s))
            currentMenu = MenuScreen::SINGLE_PLAYER_LOBBY;
        if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing), btnW, btnH }, "LOCAL MULTIPLAYER", 22.0f * s))
            currentMenu = MenuScreen::LOCAL_MP_LOBBY;
#if !defined(__EMSCRIPTEN__)
        if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing) * 2.0f, btnW, btnH }, "LAN MULTIPLAYER", 22.0f * s))
            currentMenu = MenuScreen::LAN_SELECT;
        if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing) * 3.0f, btnW, btnH }, "BACK", 22.0f * s))
            currentMenu = MenuScreen::MAIN_ROOT;
#else
        if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing) * 2.0f, btnW, btnH }, "BACK", 22.0f * s))
            currentMenu = MenuScreen::MAIN_ROOT;
#endif
    }
    else if (currentMenu == MenuScreen::SINGLE_PLAYER_LOBBY)
    {
        DrawCenteredText(UiAssets.customFont, "SINGLE PLAYER", { screenW * 0.5f, bgY + 40.0f * s }, 32.0f * s, 2.0f * s, GOLD);

        DrawCustomTextInput(1, { centerBtnX, bgY + 95.0f * s, btnW, 38.0f * s }, "YOUR NAME:", p1NameBuf, 32, 20.0f * s);

        std::string diffLabel = std::string("AI: ") + diffNames[spDifficultyIdx];
        if (DrawCustomButton(registry, { centerBtnX, bgY + 150.0f * s, btnW, btnH }, diffLabel.c_str(), 22.0f * s))
            spDifficultyIdx = (spDifficultyIdx + 1) % 3;

        if (DrawCustomButton(registry, { centerBtnX, bgY + 150.0f * s + (btnH + spacing), btnW, btnH }, "START MATCH", 24.0f * s))
        {
            game.matchMode = MatchMode::SINGLE_PLAYER;
            for (int i = 0; i < 4; ++i) game.lobbySlots[i] = PlayerSlotConfig{};
            game.lobbySlots[0] = { true, false, true, false, "", TeamID::TEAM_1, AIDifficulty::MEDIUM, 0 };
            std::snprintf(game.lobbySlots[0].name, 32, "%s", p1NameBuf);
            game.lobbySlots[1] = { true, true, true, false, "AI Opponent", TeamID::TEAM_2, (AIDifficulty)spDifficultyIdx, 0 };
            RulesSystem::ConfigureMatchPlayers(registry, setup);
        }
        if (DrawCustomButton(registry, { centerBtnX, bgY + 150.0f * s + (btnH + spacing) * 2.0f, btnW, btnH }, "BACK", 22.0f * s))
            currentMenu = MenuScreen::PLAY_MODE_SELECT;
    }
    else if (currentMenu == MenuScreen::LOCAL_MP_LOBBY)
    {
        DrawCenteredText(UiAssets.customFont, "LOCAL MULTIPLAYER", { screenW * 0.5f, bgY + 36.0f * s }, 30.0f * s, 2.0f * s, GOLD);

        DrawCustomTextInput(2, { centerBtnX, bgY + 82.0f * s, btnW, 34.0f * s }, "PLAYER 1:", p1NameBuf, 32, 18.0f * s);
        DrawCustomTextInput(3, { centerBtnX, bgY + 138.0f * s, btnW, 34.0f * s }, "PLAYER 2:", p2NameBuf, 32, 18.0f * s);

        const char* modeStr = localCoOpMode ? "MODE: CO-OP VS AI" : "MODE: HEAD TO HEAD";
        if (DrawCustomButton(registry, { centerBtnX, bgY + 185.0f * s, btnW, btnH * 0.85f }, modeStr, 19.0f * s))
            localCoOpMode = !localCoOpMode;

        if (localCoOpMode)
        {
            std::string diffLabel = std::string("AI DIFFICULTY: ") + diffNames[spDifficultyIdx];
            if (DrawCustomButton(registry, { centerBtnX, bgY + 232.0f * s, btnW, btnH * 0.85f }, diffLabel.c_str(), 19.0f * s))
                spDifficultyIdx = (spDifficultyIdx + 1) % 3;
        }

        if (DrawCustomButton(registry, { centerBtnX, bgY + bgH - (btnH * 1.9f) - 16.0f * s, btnW, btnH * 0.88f }, "START MATCH", 22.0f * s))
        {
            game.matchMode = MatchMode::LOCAL_MULTIPLAYER;
            for (int i = 0; i < 4; ++i) game.lobbySlots[i] = PlayerSlotConfig{};
            game.lobbySlots[0] = { true, false, true, false, "", TeamID::TEAM_1, AIDifficulty::MEDIUM, 0 };
            std::snprintf(game.lobbySlots[0].name, 32, "%s", p1NameBuf);

            if (localCoOpMode)
            {
                game.lobbySlots[1] = { true, false, true, false, "", TeamID::TEAM_1, AIDifficulty::MEDIUM, 0 };
                std::snprintf(game.lobbySlots[1].name, 32, "%s", p2NameBuf);
                game.lobbySlots[2] = { true, true, true, false, "AI Team", TeamID::TEAM_2, (AIDifficulty)spDifficultyIdx, 0 };
            }
            else
            {
                game.lobbySlots[1] = { true, false, true, false, "", TeamID::TEAM_2, AIDifficulty::MEDIUM, 0 };
                std::snprintf(game.lobbySlots[1].name, 32, "%s", p2NameBuf);
            }
            RulesSystem::ConfigureMatchPlayers(registry, setup);
        }
        if (DrawCustomButton(registry, { centerBtnX, bgY + bgH - btnH - 10.0f * s, btnW, btnH * 0.85f }, "BACK", 20.0f * s))
            currentMenu = MenuScreen::PLAY_MODE_SELECT;
    }
#if !defined(__EMSCRIPTEN__)
    else if (currentMenu == MenuScreen::LAN_SELECT)
    {
        DrawCenteredText(UiAssets.customFont, "LAN MULTIPLAYER", { screenW * 0.5f, bgY + 42.0f * s }, 32.0f * s, 2.0f * s, GOLD);
        float startY = bgY + 110.0f * s;

        if (DrawCustomButton(registry, { centerBtnX, startY, btnW, btnH }, "HOST SERVER", 24.0f * s))
        {
            for (int i = 0; i < 4; ++i) game.lobbySlots[i] = PlayerSlotConfig{};
            game.lobbySlots[0] = { true, false, false, false, "", TeamID::TEAM_1, AIDifficulty::MEDIUM, 0 };
            std::snprintf(game.lobbySlots[0].name, 32, "%s", p1NameBuf);

            uint16_t port = (uint16_t)std::atoi(portBuf);
            if (port == 0) port = NetworkSetup::DEFAULT_PORT;
            const auto& ips = netSetup->GetLocalIPs();
            netSetup->StartHost(ips[selectedBindIpIdx % ips.size()].c_str(), port);
            currentMenu = MenuScreen::LAN_HOST_LOBBY;
        }
        if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing), btnW, btnH }, "JOIN SERVER", 24.0f * s))
        {
            clientReadyState = false;
            netSetup->StartClientDiscoveryScan();
            currentMenu = MenuScreen::LAN_JOIN_LOBBY;
        }
        if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing) * 2.0f, btnW, btnH }, "BACK", 24.0f * s))
            currentMenu = MenuScreen::PLAY_MODE_SELECT;
    }
    else if (currentMenu == MenuScreen::LAN_HOST_LOBBY)
    {
        float panelW = 860.0f * s, panelH = 540.0f * s;
        float pX = (screenW - panelW) * 0.5f, pY = ((float)GetScreenHeight() - panelH) * 0.5f;
        DrawRectangleRec({ pX, pY, panelW, panelH }, Color{ 20, 25, 32, 245 });
        DrawRectangleLinesEx({ pX, pY, panelW, panelH }, 2.0f * s, GOLD);

        DrawCenteredText(UiAssets.customFont, "HOST LAN LOBBY", { screenW * 0.5f, pY + 30.0f * s }, 32.0f * s, 2.0f * s, GOLD);

        const auto& ips = netSetup->GetLocalIPs();
        std::string bindStr = "BIND IP: " + ips[selectedBindIpIdx % ips.size()];
        if (DrawCustomButton(registry, { pX + 25.0f * s, pY + 62.0f * s, 320.0f * s, 38.0f * s }, bindStr.c_str(), 18.0f * s))
        {
            selectedBindIpIdx = (selectedBindIpIdx + 1) % (int)ips.size();
            uint16_t port = (uint16_t)std::atoi(portBuf);
            netSetup->StartHost(ips[selectedBindIpIdx].c_str(), port ? port : NetworkSetup::DEFAULT_PORT);
        }

        if (DrawCustomTextInput(4, { pX + 430.0f * s, pY + 62.0f * s, 160.0f * s, 38.0f * s }, "PORT:", portBuf, 12, 18.0f * s))
        {
            uint16_t port = (uint16_t)std::atoi(portBuf);
            if (port > 1024) netSetup->StartHost(ips[selectedBindIpIdx % ips.size()].c_str(), port);
        }

        if (DrawCustomTextInput(5, { pX + 670.0f * s, pY + 62.0f * s, 165.0f * s, 38.0f * s }, "NAME:", game.lobbySlots[0].name, 32, 18.0f * s))
        {
            netSys->BroadcastLobbyState(registry, netSetup, false);
        }

        bool allOccupiedReady = true;
        int teamCount[2] = { 0, 0 };

        for (int i = 0; i < 4; ++i)
        {
            auto& slot = game.lobbySlots[i];
            float rowY = pY + (125.0f + i * 74.0f) * s;
            DrawRectangleRec({ pX + 25.0f * s, rowY, panelW - 50.0f * s, 62.0f * s }, Color{ 32, 38, 48, 230 });

            if (slot.isOccupied)
            {
                teamCount[(int)slot.team]++;
                if (!slot.isReady) allOccupiedReady = false;

                DrawTextEx(UiAssets.customFont, slot.name, { pX + 42.0f * s, rowY + 18.0f * s }, 24.0f * s, 1.0f * s, WHITE);

                const char* teamStr = (slot.team == TeamID::TEAM_1) ? "TEAM 1" : "TEAM 2";
                if (DrawCustomButton(registry, { pX + 310.0f * s, rowY + 11.0f * s, 130.0f * s, 40.0f * s }, teamStr, 18.0f * s))
                {
                    slot.team = (slot.team == TeamID::TEAM_1) ? TeamID::TEAM_2 : TeamID::TEAM_1;
                    netSys->BroadcastLobbyState(registry, netSetup, false);
                }

                if (slot.isAI)
                {
                    std::string aiLabel = std::string("AI: ") + diffNames[(int)slot.aiDifficulty];
                    if (DrawCustomButton(registry, { pX + 455.0f * s, rowY + 11.0f * s, 150.0f * s, 40.0f * s }, aiLabel.c_str(), 18.0f * s))
                    {
                        slot.aiDifficulty = (AIDifficulty)(((int)slot.aiDifficulty + 1) % 3);
                        netSys->BroadcastLobbyState(registry, netSetup, false);
                    }
                }

                if (i == 0 || slot.isAI)
                {
                    if (DrawCustomCheckbox(registry, { pX + 625.0f * s, rowY + 15.0f * s, 30.0f * s, 30.0f * s }, "READY", slot.isReady, 18.0f * s))
                        netSys->BroadcastLobbyState(registry, netSetup, false);
                }
                else
                {
                    DrawCenteredText(UiAssets.customFont, slot.isReady ? "READY" : "NOT READY",
                                     { pX + 675.0f * s, rowY + 31.0f * s }, 20.0f * s, 1.0f * s, slot.isReady ? GREEN : RED);
                }

                if (i > 0 && DrawCustomButton(registry, { pX + 740.0f * s, rowY + 11.0f * s, 85.0f * s, 40.0f * s }, "KICK", 18.0f * s))
                {
                    netSys->KickSlot(registry, netSetup, i);
                }
            }
            else
            {
                DrawTextEx(UiAssets.customFont, "OPEN SLOT", { pX + 42.0f * s, rowY + 18.0f * s }, 22.0f * s, 1.0f * s, GRAY);
                if (DrawCustomButton(registry, { pX + 310.0f * s, rowY + 11.0f * s, 160.0f * s, 40.0f * s }, "+ ADD AI BOT", 18.0f * s))
                {
                    slot.isOccupied = true;
                    slot.isAI = true;
                    slot.isReady = true;
                    slot.team = (i % 2 == 0) ? TeamID::TEAM_1 : TeamID::TEAM_2;
                    std::snprintf(slot.name, 32, "AI Bot %d", i);
                    netSys->BroadcastLobbyState(registry, netSetup, false);
                }
            }
        }

        bool canStart = allOccupiedReady && teamCount[0] >= 1 && teamCount[1] >= 1 && teamCount[0] <= 2 && teamCount[1] <= 2;
        if (canStart)
        {
            if (DrawCustomButton(registry, { pX + 140.0f * s, pY + panelH - 68.0f * s, 240.0f * s, 48.0f * s }, "START MATCH", 24.0f * s))
            {
                game.matchMode = MatchMode::LAN_MULTIPLAYER;
                netSys->BroadcastLobbyState(registry, netSetup, true);
                RulesSystem::ConfigureMatchPlayers(registry, setup);
            }
        }
        else
        {
            DrawCenteredText(UiAssets.customFont, "NEED READY PLAYERS ON BOTH TEAMS (MAX 2 PER TEAM)",
                             { pX + 260.0f * s, pY + panelH - 44.0f * s }, 18.0f * s, 1.0f * s, ORANGE);
        }

        if (DrawCustomButton(registry, { pX + panelW - 360.0f * s, pY + panelH - 68.0f * s, 240.0f * s, 48.0f * s }, "CLOSE SERVER", 22.0f * s))
        {
            netSetup->Disconnect();
            currentMenu = MenuScreen::LAN_SELECT;
        }
    }
    else if (currentMenu == MenuScreen::LAN_JOIN_LOBBY)
    {
        float panelW = 820.0f * s, panelH = 520.0f * s;
        float pX = (screenW - panelW) * 0.5f, pY = ((float)GetScreenHeight() - panelH) * 0.5f;
        DrawRectangleRec({ pX, pY, panelW, panelH }, Color{ 20, 25, 32, 245 });
        DrawRectangleLinesEx({ pX, pY, panelW, panelH }, 2.0f * s, GOLD);

        if (!netSetup->IsConnected())
        {
            netSetup->UpdateDiscovery(GetTime(), nullptr, 0);
            DrawCenteredText(UiAssets.customFont, "JOIN LAN SERVER", { screenW * 0.5f, pY + 34.0f * s }, 32.0f * s, 2.0f * s, GOLD);

            DrawCustomTextInput(6, { pX + 95.0f * s, pY + 75.0f * s, 240.0f * s, 38.0f * s }, "IP:", joinIpBuf, 32, 18.0f * s);
            DrawCustomTextInput(7, { pX + 425.0f * s, pY + 75.0f * s, 130.0f * s, 38.0f * s }, "PORT:", portBuf, 12, 18.0f * s);

            if (DrawCustomButton(registry, { pX + 580.0f * s, pY + 72.0f * s, 190.0f * s, 44.0f * s }, "CONNECT", 20.0f * s))
            {
                uint16_t port = (uint16_t)std::atoi(portBuf);
                netSetup->ConnectToHost(joinIpBuf, port ? port : NetworkSetup::DEFAULT_PORT);
            }

            DrawCenteredText(UiAssets.customFont, "AUTO-DISCOVERED LAN SERVERS:", { screenW * 0.5f, pY + 148.0f * s }, 22.0f * s, 1.5f * s, LIGHTGRAY);

            const auto& servers = netSetup->GetDiscoveredServers();
            if (servers.empty())
            {
                DrawCenteredText(UiAssets.customFont, "Scanning LAN on default port 54321...", { screenW * 0.5f, pY + 220.0f * s }, 20.0f * s, 1.0f * s, GRAY);
            }
            for (size_t i = 0; i < servers.size() && i < 4; ++i)
            {
                float rowY = pY + (175.0f + i * 56.0f) * s;
                DrawRectangleRec({ pX + 40.0f * s, rowY, panelW - 80.0f * s, 48.0f * s }, Color{ 35, 42, 55, 230 });
                char info[128];
                std::snprintf(info, sizeof(info), "%s  (%s:%d)  [%d/%d Players]",
                              servers[i].hostName.c_str(), servers[i].ipAddress.c_str(), servers[i].port,
                              servers[i].currentPlayers, servers[i].maxPlayers);
                DrawTextEx(UiAssets.customFont, info, { pX + 55.0f * s, rowY + 12.0f * s }, 20.0f * s, 1.0f * s, WHITE);

                if (DrawCustomButton(registry, { pX + panelW - 190.0f * s, rowY + 5.0f * s, 130.0f * s, 38.0f * s }, "JOIN", 18.0f * s))
                {
                    netSetup->ConnectToHost(servers[i].ipAddress.c_str(), servers[i].port);
                }
            }

            if (DrawCustomButton(registry, { (screenW - 220.0f * s) * 0.5f, pY + panelH - 64.0f * s, 220.0f * s, 46.0f * s }, "BACK", 22.0f * s))
            {
                netSetup->StopDiscoverySocket();
                netSetup->Disconnect();
                currentMenu = MenuScreen::LAN_SELECT;
            }
        }
        else
        {
            DrawCenteredText(UiAssets.customFont, "CONNECTED TO LOBBY", { screenW * 0.5f, pY + 34.0f * s }, 32.0f * s, 2.0f * s, GOLD);

            if (DrawCustomTextInput(8, { pX + 160.0f * s, pY + 72.0f * s, 260.0f * s, 38.0f * s }, "YOUR NAME:", p2NameBuf, 32, 18.0f * s))
            {
                netSys->SendClientLobbyUpdate(netSetup, p2NameBuf, clientReadyState);
            }
            if (DrawCustomCheckbox(registry, { pX + 480.0f * s, pY + 76.0f * s, 32.0f * s, 32.0f * s }, "READY", clientReadyState, 22.0f * s))
            {
                netSys->SendClientLobbyUpdate(netSetup, p2NameBuf, clientReadyState);
            }

            for (int i = 0; i < 4; ++i)
            {
                const auto& slot = game.lobbySlots[i];
                float rowY = pY + (130.0f + i * 68.0f) * s;
                DrawRectangleRec({ pX + 40.0f * s, rowY, panelW - 80.0f * s, 56.0f * s }, Color{ 32, 38, 48, 230 });
                if (slot.isOccupied)
                {
                    char rowText[128];
                    std::snprintf(rowText, sizeof(rowText), "%s   -   %s   (%s)",
                                  slot.name, (slot.team == TeamID::TEAM_1) ? "TEAM 1" : "TEAM 2",
                                  slot.isReady ? "READY" : "WAITING");
                    DrawTextEx(UiAssets.customFont, rowText, { pX + 60.0f * s, rowY + 16.0f * s }, 22.0f * s, 1.0f * s, slot.isReady ? GREEN : WHITE);
                }
                else
                {
                    DrawTextEx(UiAssets.customFont, "OPEN SLOT", { pX + 60.0f * s, rowY + 16.0f * s }, 22.0f * s, 1.0f * s, GRAY);
                }
            }

            if (DrawCustomButton(registry, { (screenW - 240.0f * s) * 0.5f, pY + panelH - 64.0f * s, 240.0f * s, 46.0f * s }, "LEAVE LOBBY", 22.0f * s))
            {
                netSetup->Disconnect();
                currentMenu = MenuScreen::LAN_SELECT;
            }
        }
    }
#endif
}

void UISystem::RenderGameplayHUD(entt::registry& registry)
{
    const float s            = GetUIScale();
    const float screenWidth  = (float)GetScreenWidth();
    const float marginX      = 24.0f * s;
    const float marginY      = 18.0f * s;
    const float tagGapY      = 8.0f * s;
    const float slotOffsetY  = 25.0f * s;
    const float slotBallSize = 50.0f * s;
    const float slotSpacing  = 57.0f * s;
    const float slotPadX     = 25.0f * s;

    const float tagW  = UiAssets.nameTagTexture.width * s;
    const float tagH  = UiAssets.nameTagTexture.height * s;
    const float slotW = UiAssets.ballSlotsTexture.width * s;
    const float slotH = UiAssets.ballSlotsTexture.height * s;

    auto& game = registry.ctx().get<GameStateResource>();
    if (game.activePlayers.size() < 2) return;

    std::vector<entt::entity> team1Members;
    std::vector<entt::entity> team2Members;
    for (entt::entity pEnt : game.activePlayers)
    {
        if (!registry.valid(pEnt)) continue;
        const auto& pComp = registry.get<PlayerComponent>(pEnt);
        if (pComp.team == TeamID::TEAM_1) team1Members.push_back(pEnt);
        else                              team2Members.push_back(pEnt);
    }

    bool isTeamMatch = (team1Members.size() > 1 || team2Members.size() > 1);

    auto drawTeamPanel = [&](const std::vector<entt::entity>& members, const char* teamLabel, bool alignRight)
    {
        if (members.empty()) return;

        float tagX  = alignRight ? (screenWidth - tagW - marginX) : marginX;
        float slotX = alignRight ? (screenWidth - slotW - marginX) : marginX;
        float curY  = marginY;

        if (isTeamMatch)
        {
            bool teamIsActive = false;
            for (entt::entity m : members)
            {
                if (m == game.activePlayer) { teamIsActive = true; break; }
            }
            DrawCenteredText(
                UiAssets.customFont,
                teamLabel,
                { tagX + tagW * 0.5f, curY + 8.0f * s },
                18.0f * s,
                1.5f * s,
                teamIsActive ? GOLD : LIGHTGRAY
            );
            curY += 22.0f * s;
        }

        std::vector<int> teamBalls;
        for (size_t idx = 0; idx < members.size(); ++idx)
        {
            entt::entity m = members[idx];
            const auto& pComp = registry.get<PlayerComponent>(m);
            bool isActive = (game.activePlayer == m);

            Vector2 tagPos = { tagX, curY };
            DrawTextureScaled(
                isActive ? UiAssets.nameTagTextureActive : UiAssets.nameTagTexture,
                tagPos,
                s
            );

            Vector2 tagCenter = { tagPos.x + tagW * 0.5f, tagPos.y + tagH * 0.5f };
            Color nameColor = (!isTeamMatch || isActive) ? WHITE : LIGHTGRAY;
            DrawCenteredText(UiAssets.customFont, pComp.name, tagCenter, 22.0f * s, 1.0f * s, nameColor);

            curY += tagH;
            if (idx + 1 < members.size()) curY += tagGapY;

            for (int ballNum : pComp.ballsSunk)
            {
                if (ballNum >= 1 && ballNum <= 15 &&
                    std::find(teamBalls.begin(), teamBalls.end(), ballNum) == teamBalls.end())
                {
                    teamBalls.push_back(ballNum);
                }
            }
        }

        Vector2 slotPos = { slotX, curY + slotOffsetY };
        DrawTextureScaled(UiAssets.ballSlotsTexture, slotPos, s);

        for (size_t i = 0; i < teamBalls.size() && i < 7; ++i)
        {
            int ballNum = teamBalls[i];
            Rectangle src = { 0.0f, 0.0f, (float)UiAssets.ballIcons[ballNum].width, (float)UiAssets.ballIcons[ballNum].height };
            Rectangle dest = {
                slotPos.x + slotPadX + (i * slotSpacing),
                slotPos.y + (slotH - slotBallSize) * 0.5f,
                slotBallSize,
                slotBallSize
            };
            DrawTexturePro(UiAssets.ballIcons[ballNum], src, dest, { 0, 0 }, 0.0f, WHITE);
        }
    };

    // Team 1: Top Left, Team 2: Top Right
    drawTeamPanel(team1Members, "TEAM 1", false);
    drawTeamPanel(team2Members, "TEAM 2", true);

    // Game messages in the top center
    if (!game.isGamePaused)
    {
        if (game.currentGameState == GameplayState::FOUL)
        {
            const char* prompt = game.restrictBallInHandToKitchen
                ? "FOUL! BALL IN HAND (PLACE BEHIND HEAD STRING)"
                : "FOUL! BALL IN HAND (CLICK TO PLACE)";
            DrawCenteredText(UiAssets.customFont, prompt, { screenWidth * 0.5f, 42.0f * s }, 28.0f * s, 1.5f * s, GOLD);
        }
        else if (game.currentGameState == GameplayState::PLAYER_DECISION &&
                 game.pendingDecision == PendingDecision::CALL_POCKET)
        {
            DrawCenteredText(UiAssets.customFont, "CALL YOUR POCKET FOR THE 8-BALL", { screenWidth * 0.5f, 42.0f * s }, 28.0f * s, 1.5f * s, GOLD);
        }
    }
}

void UISystem::RenderPauseMainMenu(entt::registry& registry, PhysicsSetup* setup, NetworkSetup* netSetup)
{
    auto& game = registry.ctx().get<GameStateResource>();
    const float s = GetUIScale();
    float screenW = (float)GetScreenWidth();

    float bgX, bgY, bgW, bgH;
    DrawMenuPanel(bgX, bgY, bgW, bgH);

    DrawCenteredText(UiAssets.customFont, "PAUSED", { screenW * 0.5f, bgY + 42.0f * s }, 36.0f * s, 2.0f * s, GOLD);

    float btnW = UiAssets.buttonNormal.width * s;
    float btnH = (UiAssets.buttonNormal.height * 0.88f) * s;
    float centerBtnX = (screenW - btnW) * 0.5f;
    float startY = bgY + 88.0f * s;
    float spacing = 12.0f * s;

    if (DrawCustomButton(registry, { centerBtnX, startY, btnW, btnH }, "RESUME", 22.0f * s))
    {
        game.isGamePaused = false;
    }
    if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing) * 1.0f, btnW, btnH }, "OPTIONS", 22.0f * s))
    {
        openedOptionsFromPause = true;
        currentMenu = MenuScreen::OPTIONS_ROOT;
    }
    if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing) * 2.0f, btnW, btnH }, "MAIN MENU", 22.0f * s))
    {
        game.isGamePaused = false;
#if !defined(__EMSCRIPTEN__)
        if (netSetup) netSetup->Disconnect();
#endif
        game.currentGameState = GameplayState::MENU;
        currentMenu = MenuScreen::MAIN_ROOT;
    }
    if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing) * 3.0f, btnW, btnH }, "QUIT GAME", 22.0f * s))
    {
        game.shouldQuit = true;
    }
}

void UISystem::RenderOptionsMenu(entt::registry& registry)
{
    const float s = GetUIScale();
    float screenW = (float)GetScreenWidth();

    float bgX, bgY, bgW, bgH;
    DrawMenuPanel(bgX, bgY, bgW, bgH);

    DrawCenteredText(UiAssets.customFont, "OPTIONS", { screenW * 0.5f, bgY + 42.0f * s }, 36.0f * s, 2.0f * s, GOLD);

    float btnW = UiAssets.buttonNormal.width * s;
    float btnH = (UiAssets.buttonNormal.height * 0.88f) * s;
    float centerBtnX = (screenW - btnW) * 0.5f;
    float startY = bgY + 88.0f * s;
    float spacing = 12.0f * s;

    if (DrawCustomButton(registry, { centerBtnX, startY, btnW, btnH }, "GRAPHICS", 22.0f * s))
    {
        currentMenu = MenuScreen::OPTIONS_GRAPHICS;
        isResDropdownOpen = false;
        isWindowedMode = !IsWindowFullscreen();
    }
    if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing) * 1.0f, btnW, btnH }, "SOUND", 22.0f * s))
    {
        currentMenu = MenuScreen::OPTIONS_SOUND;
    }
    if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing) * 2.0f, btnW, btnH }, "CONTROLS", 22.0f * s))
    {
        currentMenu = MenuScreen::OPTIONS_CONTROLS;
    }
    if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing) * 3.0f, btnW, btnH }, "BACK", 22.0f * s))
    {
        currentMenu = MenuScreen::MAIN_ROOT;
    }
}

void UISystem::RenderGraphicsSettingsMenu(entt::registry& registry)
{
    const float s = GetUIScale();
    float screenW = (float)GetScreenWidth();

    float bgX, bgY, bgW, bgH;
    DrawMenuPanel(bgX, bgY, bgW, bgH);

    DrawCenteredText(UiAssets.customFont, "GRAPHICS", { screenW * 0.5f, bgY + 42.0f * s }, 32.0f * s, 2.0f * s, GOLD);

    float btnW = UiAssets.buttonNormal.width * s;
    float btnH = UiAssets.buttonNormal.height * s;
    float checkSize = 32.0f * s;

    Rectangle checkBounds = { (screenW - btnW) * 0.5f + 10.0f * s, bgY + 95.0f * s, checkSize, checkSize };
    if (DrawCustomCheckbox(registry, checkBounds, "WINDOWED MODE", isWindowedMode, 22.0f * s))
    {
        ApplyDisplaySettings();
    }

    DrawCenteredText(UiAssets.customFont, "RESOLUTION", { screenW * 0.5f, bgY + 158.0f * s }, 20.0f * s, 1.5f * s, LIGHTGRAY);

    Rectangle dropdownHeaderRect = { (screenW - btnW) * 0.5f, bgY + 178.0f * s, btnW, btnH };
    Rectangle backRect = { (screenW - btnW) * 0.5f, bgY + bgH - btnH - (28.0f * s), btnW, btnH };

    if (!isResDropdownOpen)
    {
        if (DrawCustomButton(registry, backRect, "BACK", 24.0f * s))
        {
            currentMenu = MenuScreen::OPTIONS_ROOT;
            isResDropdownOpen = false;
        }
    }

    std::string headerText = std::string(RESOLUTIONS[selectedResolutionIndex].label) + (isResDropdownOpen ? "  ^" : "  v");
    if (DrawCustomButton(registry, dropdownHeaderRect, headerText.c_str(), 20.0f * s))
    {
        isResDropdownOpen = !isResDropdownOpen;
    }

    if (isResDropdownOpen)
    {
        float itemH = 38.0f * s;
        Vector2 mousePos = GetMousePosition();

        for (int i = 0; i < NUM_RESOLUTIONS; ++i)
        {
            Rectangle itemRect = {
                dropdownHeaderRect.x,
                dropdownHeaderRect.y + dropdownHeaderRect.height + (i * itemH),
                dropdownHeaderRect.width,
                itemH
            };

            bool hovered = CheckCollisionPointRec(mousePos, itemRect);
            Color bgCol = (i == selectedResolutionIndex) ? Color{ 45, 75, 95, 245 }
                        : (hovered ? Color{ 60, 60, 75, 245 } : Color{ 25, 28, 34, 240 });

            DrawRectangleRec(itemRect, bgCol);
            DrawRectangleLinesEx(itemRect, 1.0f, Fade(WHITE, 0.35f));

            Vector2 itemCenter = { itemRect.x + itemRect.width * 0.5f, itemRect.y + itemRect.height * 0.5f };
            DrawCenteredText(UiAssets.customFont, RESOLUTIONS[i].label, itemCenter, 19.0f * s, 1.0f * s, hovered ? YELLOW : WHITE);

            if (hovered && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
            {
                registry.ctx().get<AudioStateResource>().PlaySFX(SoundEffectType::UI_CLICK);
                selectedResolutionIndex = i;
                isResDropdownOpen = false;
                ApplyDisplaySettings();
            }
        }
    }
}

void UISystem::RenderSoundSettingsMenu(entt::registry& registry)
{
    auto& audio = registry.ctx().get<AudioStateResource>();
    const float s = GetUIScale();
    float screenW = (float)GetScreenWidth();

    float bgX, bgY, bgW, bgH;
    DrawMenuPanel(bgX, bgY, bgW, bgH);

    DrawCenteredText(UiAssets.customFont, "SOUND SETTINGS", { screenW * 0.5f, bgY + 42.0f * s }, 32.0f * s, 2.0f * s, GOLD);

    float btnW = UiAssets.buttonNormal.width * s;
    float btnH = UiAssets.buttonNormal.height * s;
    float sliderH = 22.0f * s;

    Rectangle bgmSliderRect = { (screenW - btnW) * 0.5f, bgY + 125.0f * s, btnW, sliderH };
    DrawCustomSlider(1, bgmSliderRect, "BGM VOLUME", audio.bgmVolume, 22.0f * s);

    Rectangle sfxSliderRect = { (screenW - btnW) * 0.5f, bgY + 210.0f * s, btnW, sliderH };
    bool wasDraggingSfx = (activeSliderID == 2);
    DrawCustomSlider(2, sfxSliderRect, "SFX VOLUME", audio.sfxVolume, 22.0f * s);
    if (wasDraggingSfx && IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
    {
        audio.PlaySFX(SoundEffectType::BALL_CLACK, 0.9f);
    }

    Rectangle backRect = { (screenW - btnW) * 0.5f, bgY + bgH - btnH - (28.0f * s), btnW, btnH };
    if (DrawCustomButton(registry, backRect, "BACK", 24.0f * s))
    {
        currentMenu = MenuScreen::OPTIONS_ROOT;
    }
}

void UISystem::RenderControlsSettingsMenu(entt::registry& registry)
{
    auto& binds = registry.ctx().get<InputBindingsResource>();
    const float s = GetUIScale();
    float screenW = (float)GetScreenWidth();

    float bgX, bgY, bgW, bgH;
    DrawMenuPanel(bgX, bgY, bgW, bgH);

    DrawCenteredText(UiAssets.customFont, "CONTROLS", { screenW * 0.5f, bgY + 40.0f * s }, 32.0f * s, 2.0f * s, GOLD);

    if (binds.actionBeingRebound >= 0)
    {
        int key = GetKeyPressed();
        if (key != 0)
        {
            if (binds.actionBeingRebound == 0) binds.keyAimLeft = key;
            else if (binds.actionBeingRebound == 1) binds.keyAimRight = key;
            else if (binds.actionBeingRebound == 2) binds.keyShootHold = key;
            binds.actionBeingRebound = -1;
        }
    }

    float btnW = UiAssets.buttonNormal.width * s;
    float btnH = (UiAssets.buttonNormal.height * 0.82f) * s;
    float centerBtnX = (screenW - btnW) * 0.5f;
    float startY = bgY + 85.0f * s;
    float spacing = 12.0f * s;

    auto keyLabel = [&](int actionIdx, const char* prefix, int keyCode) -> std::string {
        if (binds.actionBeingRebound == actionIdx) return std::string(prefix) + ": [PRESS KEY...]";
        const char* kName = GetKeyName(keyCode);
        char buf[64];
        if (kName && kName[0] != '\0') std::snprintf(buf, sizeof(buf), "%s: %s", prefix, kName);
        else std::snprintf(buf, sizeof(buf), "%s: KEY %d", prefix, keyCode);
        return std::string(buf);
    };

    if (DrawCustomButton(registry, { centerBtnX, startY, btnW, btnH }, keyLabel(0, "AIM LEFT", binds.keyAimLeft).c_str(), 19.0f * s))
        binds.actionBeingRebound = 0;

    if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing), btnW, btnH }, keyLabel(1, "AIM RIGHT", binds.keyAimRight).c_str(), 19.0f * s))
        binds.actionBeingRebound = 1;

    if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing) * 2.0f, btnW, btnH }, keyLabel(2, "SHOOT KEY", binds.keyShootHold).c_str(), 19.0f * s))
        binds.actionBeingRebound = 2;

    DrawCenteredText(UiAssets.customFont, "GAMEPAD & TOUCH ENABLED AUTOMATICALLY",
                     { screenW * 0.5f, startY + (btnH + spacing) * 3.2f }, 17.0f * s, 1.0f * s, LIGHTGRAY);

    if (DrawCustomButton(registry, { centerBtnX, bgY + bgH - btnH - 22.0f * s, btnW, btnH }, "BACK", 22.0f * s))
    {
        binds.actionBeingRebound = -1;
        currentMenu = MenuScreen::OPTIONS_ROOT;
    }
}

void UISystem::RenderChooseGroupPopup(entt::registry& registry, NetworkSetup* netSetup, NetworkSystem* netSys)
{
    auto& game = registry.ctx().get<GameStateResource>();
    const auto& activePlayer = registry.get<PlayerComponent>(game.activePlayer);
    const float s = GetUIScale();
    float screenW = (float)GetScreenWidth();

    float bgX, bgY, bgW, bgH;
    DrawMenuPanel(bgX, bgY, bgW, bgH);

    DrawCenteredText(UiAssets.customFont, "CHOOSE YOUR GROUP", { screenW * 0.5f, bgY + 42.0f * s }, 32.0f * s, 2.0f * s, GOLD);
    DrawCenteredText(UiAssets.customFont, activePlayer.name, { screenW * 0.5f, bgY + 78.0f * s }, 22.0f * s, 1.0f * s, WHITE);

    float btnW = UiAssets.buttonNormal.width * s;
    float btnH = UiAssets.buttonNormal.height * s;
    float startY = bgY + 120.0f * s;
    float spacing = 22.0f * s;

    Rectangle solidsRect = { (screenW - btnW) * 0.5f, startY, btnW, btnH };
    if (DrawCustomButton(registry, solidsRect, "SOLIDS (1 - 7)", 24.0f * s))
    {
#if !defined(__EMSCRIPTEN__)
        if (netSetup && netSetup->GetRole() == NetworkRole::CLIENT)
            netSys->SendDecisionPacket(netSetup, PendingDecision::CHOOSE_GROUP, (uint8_t)BallGroup::SOLID);
#endif
        RulesSystem::AssignPlayerGroups(registry, game.activePlayer, BallGroup::SOLID);
        RulesSystem::TransitionToPlayerTurnStart(registry, game);
    }

    Rectangle stripesRect = { (screenW - btnW) * 0.5f, startY + btnH + spacing, btnW, btnH };
    if (DrawCustomButton(registry, stripesRect, "STRIPES (9 - 15)", 24.0f * s))
    {
#if !defined(__EMSCRIPTEN__)
        if (netSetup && netSetup->GetRole() == NetworkRole::CLIENT)
            netSys->SendDecisionPacket(netSetup, PendingDecision::CHOOSE_GROUP, (uint8_t)BallGroup::STRIPE);
#endif
        RulesSystem::AssignPlayerGroups(registry, game.activePlayer, BallGroup::STRIPE);
        RulesSystem::TransitionToPlayerTurnStart(registry, game);
    }
}

void UISystem::RenderEndGamePopup(entt::registry& registry, PhysicsSetup* setup, NetworkSetup* netSetup)
{
    auto& game = registry.ctx().get<GameStateResource>();
    const float s = GetUIScale();
    float screenW = (float)GetScreenWidth();

    float bgX, bgY, bgW, bgH;
    DrawMenuPanel(bgX, bgY, bgW, bgH);

    DrawCenteredText(UiAssets.customFont, "GAME OVER", { screenW * 0.5f, bgY + 45.0f * s }, 36.0f * s, 2.0f * s, GOLD);

    if (registry.valid(game.winningPlayer))
    {
        const auto& winner = registry.get<PlayerComponent>(game.winningPlayer);
        std::string winText = std::string(winner.name) + " Wins!";
        DrawCenteredText(UiAssets.customFont, winText.c_str(), { screenW * 0.5f, bgY + 88.0f * s }, 26.0f * s, 1.5f * s, GREEN);
    }

    float btnW = UiAssets.buttonNormal.width * s;
    float btnH = UiAssets.buttonNormal.height * s;
    float startY = bgY + 135.0f * s;
    float spacing = 22.0f * s;

    Rectangle playAgainRect = { (screenW - btnW) * 0.5f, startY, btnW, btnH };
    if (DrawCustomButton(registry, playAgainRect, "PLAY AGAIN", 24.0f * s))
    {
        RulesSystem::ResetRack(registry, setup);
    }

    Rectangle menuRect = { (screenW - btnW) * 0.5f, startY + btnH + spacing, btnW, btnH };
    if (DrawCustomButton(registry, menuRect, "MAIN MENU", 24.0f * s))
    {
#if !defined(__EMSCRIPTEN__)
        if (netSetup) netSetup->Disconnect();
#endif
        game.isGameEnded = false;
        game.currentGameState = GameplayState::MENU;
        currentMenu = MenuScreen::MAIN_ROOT;
    }
}

#if !defined(__EMSCRIPTEN__)
void UISystem::RenderDisconnectPopup(entt::registry& registry, NetworkSetup* netSetup, NetworkSystem* netSys)
{
    auto& game = registry.ctx().get<GameStateResource>();
    const float s = GetUIScale();
    float screenW = (float)GetScreenWidth();

    float bgX, bgY, bgW, bgH;
    DrawMenuPanel(bgX, bgY, bgW, bgH);

    DrawCenteredText(UiAssets.customFont, "PLAYER DISCONNECTED", { screenW * 0.5f, bgY + 40.0f * s }, 30.0f * s, 1.5f * s, RED);
    DrawCenteredText(UiAssets.customFont, game.lobbySlots[game.disconnectedSlotIndex].name,
                     { screenW * 0.5f, bgY + 75.0f * s }, 22.0f * s, 1.0f * s, WHITE);
    DrawCenteredText(UiAssets.customFont, "Waiting for rejoin or select action:",
                     { screenW * 0.5f, bgY + 102.0f * s }, 18.0f * s, 1.0f * s, LIGHTGRAY);

    float btnW = UiAssets.buttonNormal.width * s;
    float btnH = (UiAssets.buttonNormal.height * 0.85f) * s;
    float centerBtnX = (screenW - btnW) * 0.5f;
    float startY = bgY + 130.0f * s;
    float spacing = 14.0f * s;

    if (DrawCustomButton(registry, { centerBtnX, startY, btnW, btnH }, "REPLACE WITH AI", 20.0f * s))
    {
        netSys->ReplaceDisconnectedWithAI(registry, netSetup, AIDifficulty::MEDIUM);
    }
    if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing), btnW, btnH }, "CLOSE SERVER", 20.0f * s))
    {
        game.disconnectedSlotIndex = -1;
        netSetup->Disconnect();
        game.currentGameState = GameplayState::MENU;
        currentMenu = MenuScreen::MAIN_ROOT;
    }
    if (DrawCustomButton(registry, { centerBtnX, startY + (btnH + spacing) * 2.0f, btnW, btnH }, "QUIT GAME", 20.0f * s))
    {
        game.shouldQuit = true;
    }
}
#endif // !defined(__EMSCRIPTEN__)

bool UISystem::DrawCustomButton(entt::registry& registry, Rectangle bounds, const char* text, float fontSize)
{
    Vector2 mousePos = GetMousePosition();
    bool hovered = CheckCollisionPointRec(mousePos, bounds);
    bool clicked = hovered && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);

    if (clicked)
    {
        registry.ctx().get<AudioStateResource>().PlaySFX(SoundEffectType::UI_CLICK);
    }

    Texture2D currentTexture = hovered ? UiAssets.buttonHover : UiAssets.buttonNormal;
    Rectangle src = { 0.0f, 0.0f, (float)currentTexture.width, (float)currentTexture.height };
    DrawTexturePro(currentTexture, src, bounds, { 0, 0 }, 0.0f, WHITE);

    Vector2 center = { bounds.x + bounds.width * 0.5f, bounds.y + bounds.height * 0.5f };
    DrawCenteredText(UiAssets.customFont, text, center, fontSize, 1.0f, hovered ? YELLOW : WHITE);

    return clicked;
}

bool UISystem::DrawCustomCheckbox(entt::registry& registry, Rectangle boxBounds, const char* label, bool& isChecked, float fontSize)
{
    const float s = GetUIScale();
    Vector2 labelDims = MeasureTextEx(UiAssets.customFont, label, fontSize, 1.0f * s);
    float totalWidth = boxBounds.width + (14.0f * s) + labelDims.x;

    Rectangle hitArea = { boxBounds.x, boxBounds.y, totalWidth, boxBounds.height };
    Vector2 mousePos = GetMousePosition();
    bool hovered = CheckCollisionPointRec(mousePos, hitArea);
    bool clicked = hovered && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);

    if (clicked)
    {
        isChecked = !isChecked;
        registry.ctx().get<AudioStateResource>().PlaySFX(SoundEffectType::UI_CLICK);
    }

    DrawRectangleRec(boxBounds, hovered ? Color{ 55, 65, 80, 220 } : Color{ 25, 30, 38, 220 });
    DrawRectangleLinesEx(boxBounds, 2.0f * s, hovered ? YELLOW : LIGHTGRAY);

    if (isChecked)
    {
        float pad = 6.0f * s;
        Rectangle inner = {
            boxBounds.x + pad,
            boxBounds.y + pad,
            boxBounds.width - pad * 2.0f,
            boxBounds.height - pad * 2.0f
        };
        DrawRectangleRec(inner, GOLD);
    }

    Vector2 textOrigin = {
        boxBounds.x + boxBounds.width + (14.0f * s),
        boxBounds.y + (boxBounds.height - labelDims.y) * 0.5f
    };
    DrawTextEx(UiAssets.customFont, label, textOrigin, fontSize, 1.0f * s, hovered ? YELLOW : WHITE);

    return clicked;
}

bool UISystem::DrawCustomSlider(int sliderID, Rectangle barBounds, const char* label, float& value, float fontSize)
{
    const float s = GetUIScale();
    Vector2 mousePos = GetMousePosition();

    Rectangle hitBounds = {
        barBounds.x - 8.0f * s,
        barBounds.y - 8.0f * s,
        barBounds.width + 16.0f * s,
        barBounds.height + 16.0f * s
    };

    bool hovered = CheckCollisionPointRec(mousePos, hitBounds);
    if (hovered && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        activeSliderID = sliderID;
    }

    bool changed = false;
    if (activeSliderID == sliderID && IsMouseButtonDown(MOUSE_BUTTON_LEFT))
    {
        float newValue = (mousePos.x - barBounds.x) / barBounds.width;
        newValue = std::clamp(newValue, 0.0f, 1.0f);
        if (newValue != value)
        {
            value = newValue;
            changed = true;
        }
    }

    char headerBuf[64];
    std::snprintf(headerBuf, sizeof(headerBuf), "%s: %d%%", label, (int)(value * 100.0f + 0.5f));
    Vector2 labelCenter = { barBounds.x + barBounds.width * 0.5f, barBounds.y - 20.0f * s };
    DrawCenteredText(
        UiAssets.customFont,
        headerBuf,
        labelCenter,
        fontSize,
        1.2f * s,
        (hovered || activeSliderID == sliderID) ? YELLOW : WHITE
    );

    DrawRectangleRec(barBounds, Color{ 22, 26, 34, 230 });
    Rectangle fillRect = { barBounds.x, barBounds.y, barBounds.width * value, barBounds.height };
    DrawRectangleRec(fillRect, GOLD);
    DrawRectangleLinesEx(barBounds, 2.0f * s, LIGHTGRAY);

    float knobW = 14.0f * s;
    float knobH = barBounds.height + (10.0f * s);
    Rectangle knobRect = {
        barBounds.x + (barBounds.width * value) - (knobW * 0.5f),
        barBounds.y - 5.0f * s,
        knobW,
        knobH
    };
    DrawRectangleRec(knobRect, (hovered || activeSliderID == sliderID) ? YELLOW : WHITE);
    DrawRectangleLinesEx(knobRect, 1.5f * s, BLACK);

    return changed;
}

bool UISystem::DrawCustomTextInput(int inputID, Rectangle boxBounds, const char* label, char* buffer, size_t maxLen, float fontSize)
{
    const float s = GetUIScale();
    Vector2 mousePos = GetMousePosition();
    bool hovered = CheckCollisionPointRec(mousePos, boxBounds);

    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
    {
        if (hovered) activeTextInputID = inputID;
        else if (activeTextInputID == inputID) activeTextInputID = 0;
    }

    bool modified = false;
    if (activeTextInputID == inputID)
    {
        int ch = GetCharPressed();
        while (ch > 0)
        {
            size_t len = std::strlen(buffer);
            if (ch >= 32 && ch <= 125 && len + 1 < maxLen)
            {
                buffer[len] = (char)ch;
                buffer[len + 1] = '\0';
                modified = true;
            }
            ch = GetCharPressed();
        }
        if (IsKeyPressed(KEY_BACKSPACE))
        {
            size_t len = std::strlen(buffer);
            if (len > 0) { buffer[len - 1] = '\0'; modified = true; }
        }
    }

    Vector2 labelDims = MeasureTextEx(UiAssets.customFont, label, fontSize, 1.0f * s);
    DrawTextEx(UiAssets.customFont, label,
               { boxBounds.x - labelDims.x - 10.0f * s, boxBounds.y + (boxBounds.height - labelDims.y) * 0.5f },
               fontSize, 1.0f * s, LIGHTGRAY);

    DrawRectangleRec(boxBounds, (activeTextInputID == inputID) ? Color{ 40, 50, 68, 240 } : Color{ 22, 26, 34, 230 });
    DrawRectangleLinesEx(boxBounds, 2.0f * s, (activeTextInputID == inputID) ? GOLD : GRAY);

    std::string displayStr = std::string(buffer) + ((activeTextInputID == inputID && ((int)(GetTime() * 2.0) % 2 == 0)) ? "|" : "");
    DrawTextEx(UiAssets.customFont, displayStr.c_str(),
               { boxBounds.x + 10.0f * s, boxBounds.y + (boxBounds.height - fontSize) * 0.5f },
               fontSize, 1.0f * s, WHITE);

    return modified;
}

void UISystem::DrawCenteredText(Font font, const char* text, Vector2 center, float fontSize, float spacing, Color tint)
{
    Vector2 dims = MeasureTextEx(font, text, fontSize, spacing);
    Vector2 origin = { center.x - (dims.x * 0.5f), center.y - (dims.y * 0.5f) };
    DrawTextEx(font, text, origin, fontSize, spacing, tint);
}

void UISystem::RenderDebugImGui(entt::registry& registry, PhysicsSetup* setup)
{
    auto& game = registry.ctx().get<GameStateResource>();
    auto& renderSettings = registry.ctx().get<RenderSettingsResource>();

    ImGui::Begin("ECS Engine & Rules Debug");
    ImGui::Text("FPS: %i", GetFPS());
    ImGui::Text("UI Scale: %.2fx (%dx%d)", GetUIScale(), GetScreenWidth(), GetScreenHeight());

    ImGui::Separator();
    ImGui::Text("Rendering & Performance");
    ImGui::Checkbox("Enable Shadows", &renderSettings.shadowsEnabled);

    if (ImGui::Checkbox("V-Sync", &renderSettings.vsyncEnabled))
    {
        if (renderSettings.vsyncEnabled) SetWindowState(FLAG_VSYNC_HINT);
        else                             ClearWindowState(FLAG_VSYNC_HINT);
    }

    if (ImGui::SliderInt("Target FPS", &renderSettings.targetFPS, 30, 5000))
    {
        renderSettings.targetFPS = std::clamp(renderSettings.targetFPS, 30, 5000);
        SetTargetFPS(renderSettings.targetFPS);
    }

    ImGui::Separator();
    if (registry.valid(game.activePlayer))
    {
        const auto& activePlayer = registry.get<PlayerComponent>(game.activePlayer);
        ImGui::Text("Active Turn: %s", activePlayer.name);
    }
    ImGui::Text("Table Status: %s", game.isTableOpen ? "OPEN" : "CLOSED");

    if (ImGui::Button("Reset Rack")) {
        RulesSystem::ResetRack(registry, setup);
    }
    ImGui::End();
}

void UISystem::UnloadUITextures()
{
    if (!UiAssets.isLoaded) return;

    if (UiAssets.customFont.baseSize != 0 && UiAssets.customFont.texture.id != GetFontDefault().texture.id) {
        UnloadFont(UiAssets.customFont);
    }

    UnloadTexture(UiAssets.nameTagTexture);
    UnloadTexture(UiAssets.nameTagTextureActive);
    UnloadTexture(UiAssets.ballSlotsTexture);
    UnloadTexture(UiAssets.pauseMenuBg);
    UnloadTexture(UiAssets.buttonNormal);
    UnloadTexture(UiAssets.buttonHover);

    for (int i = 1; i <= 15; ++i) {
        UnloadTexture(UiAssets.ballIcons[i]);
    }

    UiAssets.isLoaded = false;
}

#if !defined(__EMSCRIPTEN__)
void UISystem::RenderClientConnectionLostPopup(entt::registry& registry, NetworkSetup* netSetup)
{
    auto& game = registry.ctx().get<GameStateResource>();
    const float s = GetUIScale();
    float screenW = (float)GetScreenWidth();

    float bgX, bgY, bgW, bgH;
    DrawMenuPanel(bgX, bgY, bgW, bgH);

    DrawCenteredText(UiAssets.customFont, "CONNECTION LOST", { screenW * 0.5f, bgY + 45.0f * s }, 34.0f * s, 1.5f * s, RED);
    DrawCenteredText(UiAssets.customFont, "Lost connection to the Host server.",
                     { screenW * 0.5f, bgY + 88.0f * s }, 20.0f * s, 1.0f * s, LIGHTGRAY);

    float btnW = UiAssets.buttonNormal.width * s;
    float btnH = UiAssets.buttonNormal.height * s;
    float centerBtnX = (screenW - btnW) * 0.5f;
    float startY = bgY + 135.0f * s;
    float spacing = 20.0f * s;

    if (DrawCustomButton(registry, { centerBtnX, startY, btnW, btnH }, "RETRY CONNECTION", 22.0f * s))
    {
        if (netSetup && netSetup->ReconnectToLastHost())
        {
            game.clientLostConnection = false;
        }
    }

    if (DrawCustomButton(registry, { centerBtnX, startY + btnH + spacing, btnW, btnH }, "MAIN MENU", 22.0f * s))
    {
        game.clientLostConnection = false;
        if (netSetup) netSetup->Disconnect();
        game.currentGameState = GameplayState::MENU;
        currentMenu = MenuScreen::MAIN_ROOT;
    }
}
#endif // !defined(__EMSCRIPTEN__)
