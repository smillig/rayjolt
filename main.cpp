// network includes first so we can fix Windows quirks
// Define Windows guards before conflicts from ENet
#include <complex>
#if defined(_WIN32)
    #define WIN32_LEAN_AND_MEAN
    #define NOMINMAX
    #define NOGDI             // This prevents wingdi.h from defining Rectangle()
    #define NOUSER            // This prevents winuser.h from defining CloseWindow/ShowCursor
#endif
#if !defined(__EMSCRIPTEN__)
#include <enet/enet.h>
#endif
// Undefine specific Windows macros that confilct between Raylib and Jolt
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
#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/Memory.h>

#include <memory>

#include "BilliardsGame/Core/BilliardsGame.h"
#include "BilliardsGame/Core/EmbeddedAssets.h"

#if defined(_MSC_VER) && defined(NDEBUG)
    // Ensure Windows Release builds use the GUI subsystem (no console window) with int main()
    #pragma comment(linker, "/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup")
#endif

int main() 
{
#if !defined(__EMSCRIPTEN__)
    const char* appDir = GetApplicationDirectory();
    if (appDir && DirectoryExists(TextFormat("%sAssets", appDir)))
    {
        ChangeDirectory(appDir);
    }
#endif

    EmbeddedAssets::RegisterRaylibCallbacks();

    JPH::RegisterDefaultAllocator();
    
    JPH::Factory::sInstance = new JPH::Factory();
    
    JPH::RegisterTypes();

#if !defined(__EMSCRIPTEN__)
    if (enet_initialize() != 0) {
        TraceLog(LOG_FATAL, "ENet failed to init");
        return 1;
    }
#endif

    {
        BilliardsGame game;
        game.Run();
    }

#if !defined(__EMSCRIPTEN__)
    enet_deinitialize();
#endif
    delete JPH::Factory::sInstance;
    JPH::Factory::sInstance = nullptr;
    
    return 0;
}