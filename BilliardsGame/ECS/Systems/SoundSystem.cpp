#include "SoundSystem.h"
#include "../../Core/EmbeddedAssets.h"
#include <cmath>
#include <cstdlib>
#include <vector>

SoundSystem::SoundSystem()
{
    Init();
}

SoundSystem::~SoundSystem()
{
    Shutdown();
}

void SoundSystem::Init()
{
    if (!IsAudioDeviceReady())
    {
        InitAudioDevice();
    }

    // LofiLoop by omfgdude on opengameart.org
    // Load Background Music (embedded memory first, then disk fallback)
    const char* bgmOgg = "Assets/Sounds/Music/LofiLoop.ogg";
    EmbeddedAssetView bgmView{};
    if (EmbeddedAssets::Find(bgmOgg, bgmView))
    {
        bgmMusic = LoadMusicStreamFromMemory(".ogg", bgmView.data, static_cast<int>(bgmView.size));
        hasBgm = (bgmMusic.stream.buffer != nullptr);
    }
    else if (FileExists(bgmOgg))
    {
        bgmMusic = LoadMusicStream(bgmOgg);
        hasBgm = (bgmMusic.stream.buffer != nullptr);
    }
    // else if (FileExists(bgmMp3))
    // {
    //     bgmMusic = LoadMusicStream(bgmMp3);
    //     hasBgm = (bgmMusic.stream.buffer != nullptr);
    // }

    if (hasBgm)
    {
        bgmMusic.looping = true;
#if !defined(__EMSCRIPTEN__)
        PlayMusicStream(bgmMusic);
#endif
    }

    // Load SFX (automatically falls back to procedural sounds if files aren't on disk yet)
    sfxCueHit       = LoadOrGenerateFallback("Assets/Sounds/SFX/thwack-04.wav",     SoundEffectType::CUE_HIT);
    sfxBallClackBase = LoadOrGenerateFallback("Assets/Sounds/SFX/pingpongboard.ogg", SoundEffectType::BALL_CLACK);
    sfxRailThudBase  = LoadOrGenerateFallback("Assets/Sounds/SFX/thwack-03.wav",  SoundEffectType::RAIL_THUD);
    sfxPocketDrop   = LoadOrGenerateFallback("Assets/Sounds/SFX/success.ogg", SoundEffectType::POCKET_DROP);
    sfxUiClick      = LoadOrGenerateFallback("Assets/Sounds/SFX/click4.ogg",    SoundEffectType::UI_CLICK);

    // Create voice pools for overlapping multi-ball collisions on the break
    sfxBallClackPool[0] = sfxBallClackBase;
    for (int i = 1; i < CLACK_POOL_SIZE; ++i)
    {
        sfxBallClackPool[i] = LoadSoundAlias(sfxBallClackBase);
    }

    sfxRailThudPool[0] = sfxRailThudBase;
    for (int i = 1; i < RAIL_POOL_SIZE; ++i)
    {
        sfxRailThudPool[i] = LoadSoundAlias(sfxRailThudBase);
    }

    isInitialized = true;
}

void SoundSystem::Update(entt::registry& registry)
{
    if (!isInitialized) return;

    auto& audio = registry.ctx().get<AudioStateResource>();

#if defined(__EMSCRIPTEN__)
    // Browsers suspend WebAudio until the first user interaction (click, keypress, or touch)
    if (!webAudioUnlocked)
    {
        bool userInteracted = IsMouseButtonPressed(MOUSE_BUTTON_LEFT) ||
                              IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) ||
                              GetKeyPressed() != 0 ||
                              GetTouchPointCount() > 0;
        if (userInteracted)
        {
            webAudioUnlocked = true;
            if (!IsAudioDeviceReady())
            {
                InitAudioDevice();
            }
            if (hasBgm)
            {
                SetMusicVolume(bgmMusic, audio.bgmVolume);
                if (!IsMusicStreamPlaying(bgmMusic)) PlayMusicStream(bgmMusic);
                else                                 ResumeMusicStream(bgmMusic);
            }
        }
    }

    if (hasBgm && webAudioUnlocked)
    {
        SetMusicVolume(bgmMusic, audio.bgmVolume);
        UpdateMusicStream(bgmMusic);
    }
#else
    // Update BGM Stream & Volume
    if (hasBgm)
    {
        SetMusicVolume(bgmMusic, audio.bgmVolume);
        UpdateMusicStream(bgmMusic);
    }
#endif

    // Process Queued Reactive SFX
    if (!audio.eventQueue.empty())
    {
        for (const auto& ev : audio.eventQueue)
        {
            TriggerSoundEvent(ev, audio.sfxVolume);
        }
        audio.eventQueue.clear();
    }
}

void SoundSystem::TriggerSoundEvent(const SoundEvent& ev, float masterSfxVolume)
{
    if (masterSfxVolume <= 0.001f) return;

    float finalVolume = std::clamp(masterSfxVolume * ev.intensity, 0.0f, 1.0f);
    // Slight random pitch shift (0.95 to 1.05) so rapid ball collisions sound organic
    float randomPitch = 0.95f + ((float)(std::rand() % 100) / 1000.0f);

    switch (ev.type)
    {
        case SoundEffectType::CUE_HIT:
        {
            SetSoundVolume(sfxCueHit, finalVolume);
            SetSoundPitch(sfxCueHit, randomPitch);
            PlaySound(sfxCueHit);
            break;
        }
        case SoundEffectType::BALL_CLACK:
        {
            Sound& voice = sfxBallClackPool[nextClackVoice];
            nextClackVoice = (nextClackVoice + 1) % CLACK_POOL_SIZE;
            SetSoundVolume(voice, finalVolume);
            SetSoundPitch(voice, randomPitch);
            PlaySound(voice);
            break;
        }
        case SoundEffectType::RAIL_THUD:
        {
            Sound& voice = sfxRailThudPool[nextRailVoice];
            nextRailVoice = (nextRailVoice + 1) % RAIL_POOL_SIZE;
            SetSoundVolume(voice, finalVolume);
            SetSoundPitch(voice, randomPitch);
            PlaySound(voice);
            break;
        }
        case SoundEffectType::POCKET_DROP:
        {
            SetSoundVolume(sfxPocketDrop, finalVolume);
            SetSoundPitch(sfxPocketDrop, 1.0f);
            PlaySound(sfxPocketDrop);
            break;
        }
        case SoundEffectType::UI_CLICK:
        {
            SetSoundVolume(sfxUiClick, masterSfxVolume * 0.7f);
            SetSoundPitch(sfxUiClick, 1.0f);
            PlaySound(sfxUiClick);
            break;
        }
    }
}

Sound SoundSystem::LoadOrGenerateFallback(const char* filePath, SoundEffectType fallbackType)
{
    if (EmbeddedAssets::Exists(filePath) || FileExists(filePath))
    {
        return LoadSound(filePath);
    }

    // Procedural fallback synthesis so audio works out-of-the-box before assets are added
    constexpr int sampleRate = 44100;
    float duration = 0.08f;
    float baseFreq = 800.0f;
    float decayRate = 45.0f;

    switch (fallbackType)
    {
        case SoundEffectType::CUE_HIT:     duration = 0.09f; baseFreq = 520.0f;  decayRate = 40.0f; break;
        case SoundEffectType::BALL_CLACK:  duration = 0.06f; baseFreq = 1650.0f; decayRate = 75.0f; break;
        case SoundEffectType::RAIL_THUD:   duration = 0.12f; baseFreq = 140.0f;  decayRate = 28.0f; break;
        case SoundEffectType::POCKET_DROP: duration = 0.18f; baseFreq = 260.0f;  decayRate = 18.0f; break;
        case SoundEffectType::UI_CLICK:    duration = 0.04f; baseFreq = 1100.0f; decayRate = 95.0f; break;
    }

    int sampleCount = (int)(sampleRate * duration);
    short* pcm = (short*)RL_CALLOC(sampleCount, sizeof(short));

    for (int i = 0; i < sampleCount; ++i)
    {
        float t = (float)i / (float)sampleRate;
        float env = std::exp(-t * decayRate);
        // Combine fundamental + overtone for a woody/resin percussive timbre
        float signal = 0.7f * std::sin(2.0f * PI * baseFreq * t) +
                       0.3f * std::sin(2.0f * PI * (baseFreq * 2.4f) * t);
        pcm[i] = (short)(signal * env * 28000.0f);
    }

    Wave wave{};
    wave.frameCount = sampleCount;
    wave.sampleRate = sampleRate;
    wave.sampleSize = 16;
    wave.channels   = 1;
    wave.data       = pcm;

    Sound generated = LoadSoundFromWave(wave);
    UnloadWave(wave);
    return generated;
}

void SoundSystem::Shutdown()
{
    if (!isInitialized) return;

    for (int i = 1; i < CLACK_POOL_SIZE; ++i) UnloadSoundAlias(sfxBallClackPool[i]);
    for (int i = 1; i < RAIL_POOL_SIZE; ++i)  UnloadSoundAlias(sfxRailThudPool[i]);

    UnloadSound(sfxBallClackBase);
    UnloadSound(sfxRailThudBase);
    UnloadSound(sfxCueHit);
    UnloadSound(sfxPocketDrop);
    UnloadSound(sfxUiClick);

    if (hasBgm)
    {
        UnloadMusicStream(bgmMusic);
        hasBgm = false;
    }

    if (IsAudioDeviceReady())
    {
        CloseAudioDevice();
    }

    isInitialized = false;
}
