#pragma once

#include <entt/entt.hpp>
#include <raylib.h>
#include "../Components/GenericComponents.h"

class SoundSystem
{
public:
    SoundSystem();
    ~SoundSystem();

    void Init();
    void Shutdown();
    void Update(entt::registry& registry);

private:
    static constexpr int CLACK_POOL_SIZE = 8;
    static constexpr int RAIL_POOL_SIZE  = 4;

    Music bgmMusic{};
    bool hasBgm = false;

    Sound sfxCueHit{};
    Sound sfxPocketDrop{};
    Sound sfxUiClick{};

    Sound sfxBallClackBase{};
    Sound sfxBallClackPool[CLACK_POOL_SIZE]{};
    int nextClackVoice = 0;

    Sound sfxRailThudBase{};
    Sound sfxRailThudPool[RAIL_POOL_SIZE]{};
    int nextRailVoice = 0;

    bool isInitialized = false;
#if defined(__EMSCRIPTEN__)
    bool webAudioUnlocked = false;
#endif

    Sound LoadOrGenerateFallback(const char* filePath, SoundEffectType fallbackType);
    void TriggerSoundEvent(const SoundEvent& ev, float masterSfxVolume);
};
