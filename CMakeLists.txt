cmake_minimum_required(VERSION 3.15)
project(RayJoltPool)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ==============================================================================
# CROSS-PLATFORM COMPILER FIXES
# ==============================================================================
if(MSVC)
    # Windows/MSVC only: Force static runtime to prevent linker mismatch errors
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
#    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
# Enable stuff below if memory leak debugging is desired
# ==============================================================================
# MEMORY LEAK DETECTION (Address Sanitizer)
# Note: On Windows, you must have the "C++ AddressSanitizer" component 
# installed via the Visual Studio Installer for this to work.
# ==============================================================================
#set(ENABLE_ASAN OFF CACHE BOOL "Enable Address Sanitizer for memory debugging")
#
#if(ENABLE_ASAN)
#    if(MSVC)
#        add_compile_options(/fsanitize=address)
#    else()
#        add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
#        add_link_options(-fsanitize=address)
#    endif()
#endif()

# ==============================================================================
# Ubuntu 24.04 requirements
# Vulkan SDK is required for jolt physics
# wget -qO- https://packages.lunarg.com/lunarg-signing-key-pub.asc | sudo tee /etc/apt/trusted.gpg.d/lunarg.asc
# sudo wget -qO /etc/apt/sources.list.d/lunarg-vulkan-noble.list http://packages.lunarg.com/vulkan/lunarg-vulkan-noble.list
# sudo apt update
# sudo apt install vulkan-sdk
# note: vulkan sdk install is own version of glslc, if it's installed remove it first
# ==============================================================================
if(UNIX AND NOT APPLE)
    # Linux only: Ensure we compile with position-independent code
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()
if(WIN32)
    # Prevents Windows.h from defining min/max macros
    add_definitions(-DNOMINMAX)
    # Strips out rarely used Windows APIs (helps with Raylib collisions)
    add_definitions(-DWIN32_LEAN_AND_MEAN)
endif()
# ==============================================================================
# DEPENDENCIES
# ==============================================================================

# --- 1. RAYLIB ---
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_USE_HYBRID_HPG ON CACHE BOOL "" FORCE)
if(EMSCRIPTEN)
    set(PLATFORM "Web" CACHE STRING "" FORCE)
endif()
add_subdirectory(raylib)

# --- 2. JOLT PHYSICS ---
set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
set(TARGET_VIEWER OFF CACHE BOOL "" FORCE)
#set(TARGET_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(TARGET_HELLO_WORLD OFF CACHE BOOL "" FORCE)
#set(TARGET_PERFORMANCE_TEST OFF CACHE BOOL "" FORCE)
#set(TARGET_TEST_FRAMEWORK OFF CACHE BOOL "" FORCE)
#set(GENERATE_SHADERS OFF CACHE BOOL "" FORCE)
add_subdirectory(JoltPhysics/Build)

#add enet networking (desktop only)
if(NOT EMSCRIPTEN)
    add_subdirectory(enet)
endif()

# --- 3. IMGUI & RLIMGUI ---
# Grab all the core ImGui source files
file(GLOB IMGUI_SOURCES "imgui/*.cpp")
# We also need to compile the rlImGui bridge file
set(RLIMGUI_SOURCE "rlImGui/rlImGui.cpp")

# Custom stuff being added:
file(GLOB_RECURSE LEARNING_SOURCES 
        # "LearningStuff/*.cpp"
        # "LearningStuff/*.h"
        "BilliardsGame/*.cpp"
        "BilliardsGame/*.h"
        "BilliardsGame/Config/*.h"
        "BilliardsGame/Config/*.cpp"
)

# ==============================================================================
# EMBEDDED ASSETS (Standalone Desktop Executable)
# ==============================================================================
option(EMBED_ASSETS "Embed runtime Assets/ into the desktop executable (zero external asset files)" ON)
if(EMSCRIPTEN)
    # Emscripten bundles Assets/ into index.data via --preload-file
    set(EMBED_ASSETS OFF CACHE BOOL "" FORCE)
endif()

set(EMBEDDED_ASSET_SOURCES "")
if(EMBED_ASSETS)
    file(GLOB_RECURSE RUNTIME_ASSET_FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Models/*.glb"
        "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/*.vs"
        "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/*.fs"
        "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Shaders/*.frag"
        "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Sounds/*.ogg"
        "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Sounds/*.wav"
        "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Sounds/*.mp3"
        "${CMAKE_CURRENT_SOURCE_DIR}/Assets/UI/*.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/Assets/UI/*.otf"
        "${CMAKE_CURRENT_SOURCE_DIR}/Assets/UI/*.ttf"
    )
    list(SORT RUNTIME_ASSET_FILES)

    set(GENERATED_ASSETS_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/assets")
    file(MAKE_DIRECTORY "${GENERATED_ASSETS_DIR}")

    set(ASSET_EXTERN_DECLS "")
    set(ASSET_TABLE_ENTRIES "")
    set(ASSET_INDEX 0)

    foreach(ASSET_ABS ${RUNTIME_ASSET_FILES})
        file(RELATIVE_PATH ASSET_REL "${CMAKE_CURRENT_SOURCE_DIR}" "${ASSET_ABS}")
        string(REPLACE "\\" "/" ASSET_REL "${ASSET_REL}")

        set(ASSET_SYM "res_${ASSET_INDEX}")
        set(ASSET_CPP "${GENERATED_ASSETS_DIR}/${ASSET_SYM}.cpp")

        add_custom_command(
            OUTPUT "${ASSET_CPP}"
            COMMAND ${CMAKE_COMMAND}
                "-DINPUT_FILE=${ASSET_ABS}"
                "-DOUTPUT_FILE=${ASSET_CPP}"
                "-DSYMBOL_NAME=${ASSET_SYM}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/BilliardsGame/Config/EmbedAssetFile.cmake"
            DEPENDS "${ASSET_ABS}" "${CMAKE_CURRENT_SOURCE_DIR}/BilliardsGame/Config/EmbedAssetFile.cmake"
            COMMENT "Embedding asset ${ASSET_REL}"
            VERBATIM
        )

        list(APPEND EMBEDDED_ASSET_SOURCES "${ASSET_CPP}")
        string(APPEND ASSET_EXTERN_DECLS
            "extern const unsigned char g_asset_${ASSET_SYM}[];\n"
            "extern const size_t g_asset_${ASSET_SYM}_size;\n"
        )
        string(APPEND ASSET_TABLE_ENTRIES
            "    { \"${ASSET_REL}\", g_asset_${ASSET_SYM}, g_asset_${ASSET_SYM}_size },\n"
        )
        math(EXPR ASSET_INDEX "${ASSET_INDEX} + 1")
    endforeach()

    set(ASSET_TABLE_CPP "${GENERATED_ASSETS_DIR}/EmbeddedAssetsTable.cpp")
    string(CONCAT ASSET_TABLE_CONTENT
        "// Auto-generated asset lookup table\n"
        "#include <cstddef>\n\n"
        "struct EmbeddedAssetRecord\n"
        "{\n"
        "    const char* path;\n"
        "    const unsigned char* data;\n"
        "    size_t size;\n"
        "};\n\n"
        "${ASSET_EXTERN_DECLS}\n"
        "extern const EmbeddedAssetRecord g_embeddedAssetTable[] = {\n"
        "${ASSET_TABLE_ENTRIES}"
        "};\n"
        "extern const size_t g_embeddedAssetTableCount = ${ASSET_INDEX};\n"
    )
    file(GENERATE OUTPUT "${ASSET_TABLE_CPP}" CONTENT "${ASSET_TABLE_CONTENT}")
    list(APPEND EMBEDDED_ASSET_SOURCES "${ASSET_TABLE_CPP}")
endif()

# ==============================================================================
# MAIN EXECUTABLE
# ==============================================================================

# Compile our main file alongside the ImGui UI files
add_executable(${PROJECT_NAME} main.cpp ${IMGUI_SOURCES} ${RLIMGUI_SOURCE} ${LEARNING_SOURCES} ${EMBEDDED_ASSET_SOURCES})

if(EMBED_ASSETS)
    target_compile_definitions(${PROJECT_NAME} PRIVATE EMBED_ASSETS=1)
endif()

# Tell the compiler where to find all the #include headers
target_include_directories(${PROJECT_NAME} PRIVATE 
    entt/src 
    imgui 
    rlImGui 
    # TinySoundFont
    enet/include
    LearningStuff
)

# Link the compiled engines to our executable
target_link_libraries(${PROJECT_NAME} PRIVATE
        raylib
        Jolt
)

if(NOT EMSCRIPTEN)
    target_link_libraries(${PROJECT_NAME} PRIVATE enet)
endif()

# ENet specifically needs these on Windows
if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE ws2_32 winmm)
endif()

# ==============================================================================
# RELEASE OPTIMIZATION & PLATFORM LINKER FLAGS
# ==============================================================================
if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE $<$<CONFIG:Release>:/O2>)
else()
    target_compile_options(${PROJECT_NAME} PRIVATE $<$<CONFIG:Release>:-O2>)
endif()

if(WIN32)
    # Hide the console window in all non-Debug Windows builds (Release, RelWithDebInfo, MinSizeRel)
    # For single-config generators (e.g. Ninja), set WIN32_EXECUTABLE so CMake does not emit /subsystem:console
    if(NOT CMAKE_CONFIGURATION_TYPES AND CMAKE_BUILD_TYPE AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
        set_target_properties(${PROJECT_NAME} PROPERTIES WIN32_EXECUTABLE TRUE)
    endif()

    if(MSVC)
        target_link_options(${PROJECT_NAME} PRIVATE
            $<$<NOT:$<CONFIG:Debug>>:/SUBSYSTEM:WINDOWS>
            $<$<NOT:$<CONFIG:Debug>>:/ENTRY:mainCRTStartup>
        )
    else()
        # MinGW / Clang on Windows
        target_link_options(${PROJECT_NAME} PRIVATE
            $<$<NOT:$<CONFIG:Debug>>:-mwindows>
        )
    endif()
endif()

# ==============================================================================
# DESKTOP ASSETS COPY (Only needed when EMBED_ASSETS is OFF)
# ==============================================================================
if(NOT EMSCRIPTEN AND NOT EMBED_ASSETS)
    # Copy Assets/ next to the executable so loose-file builds work out of the box
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/Assets"
            "$<TARGET_FILE_DIR:${PROJECT_NAME}>/Assets"
        COMMENT "Copying Assets/ next to executable"
    )
endif()

# ==============================================================================
# HTML5 WEB BUILD (itch.io Release)
# ==============================================================================
# Setup:
#   1. Activate emsdk: source ./emsdk_env.sh  (or emsdk_env.bat on Windows)
#   2. Build Web Release:
#        emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release
#        cmake --build build-web --parallel
#      Output: build-web/index.{html,js,wasm,data} and build-web/MockupEngine-web.zip
if(EMSCRIPTEN)
    set_target_properties(${PROJECT_NAME} PROPERTIES
        OUTPUT_NAME "index"
        SUFFIX ".html"
    )

    target_link_options(${PROJECT_NAME} PRIVATE
        $<$<CONFIG:Release>:-O2>
        "-sUSE_GLFW=3"
        "-sWASM=1"
        "-sALLOW_MEMORY_GROWTH=1"
        "--preload-file=${CMAKE_SOURCE_DIR}/Assets@Assets"
        "--shell-file=${CMAKE_SOURCE_DIR}/shell.html"
    )

    # Package index.html, index.js, index.wasm, index.data into an itch.io-ready zip
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:${PROJECT_NAME}>"
        COMMAND ${CMAKE_COMMAND} -E tar cf
            "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}-web.zip"
            --format=zip
            index.html index.js index.wasm index.data
        COMMENT "Packaging itch.io Web release zip (${PROJECT_NAME}-web.zip)"
    )
endif()