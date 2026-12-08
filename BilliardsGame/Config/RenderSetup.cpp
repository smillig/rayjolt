#include "RenderSetup.h"
#include "rlgl.h"
#include "rlImGui.h"

// have to write a custom depth texture handler since RenderTexture2D's depth isn't reliable
static RenderTexture2D LoadRenderTextureDepthTex(int width, int height) {
    RenderTexture2D target = { 0 };
    target.id = rlLoadFramebuffer();
    if (target.id > 0) {
        rlEnableFramebuffer(target.id);

        target.texture.id = rlLoadTexture(0, width, height, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8, 1);
        target.texture.width = width;
        target.texture.height = height;
        target.texture.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
        target.texture.mipmaps = 1;

        target.depth.id = rlLoadTextureDepth(width, height, false);
        target.depth.width = width;
        target.depth.height = height;
        target.depth.format = 19; // DEPTH_COMPONENT_24BIT
        target.depth.mipmaps = 1;

        rlFramebufferAttach(target.id, target.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
        rlFramebufferAttach(target.id, target.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
        rlDisableFramebuffer();
    }
    return target;
}

static void UnloadRenderTextureDepthTex(RenderTexture2D target) {
    if (target.id > 0) {
        rlUnloadTexture(target.texture.id);
        rlUnloadTexture(target.depth.id);
        rlUnloadFramebuffer(target.id);
    }
}

RenderSetup::RenderSetup() {
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);

    InitWindow(1280, 720, "Ray Jolt Pool");
    SetTargetFPS(10000);

    SetExitKey(KEY_NULL);

    canvas = LoadRenderTexture(GetScreenWidth(), GetScreenHeight());

    camera.position = { 0.0f, 15.0f, 17.0f };
    camera.target = { 0.0f, 0.0f, 0.0f };
    camera.up = { 0.0f, 1.0f, 0.0f };
    camera.fovy = 45.0f;
    camera.projection = CAMERA_PERSPECTIVE;

    cameraPos[0] = camera.position.x;
    cameraPos[1] = camera.position.y;
    cameraPos[2] = camera.position.z;
    cameraTarget[0] = camera.target.x;
    cameraTarget[1] = camera.target.y;
    cameraTarget[2] = camera.target.z;

    // Load your RenderTextureDepthTex and Shader logic here
#if defined(__EMSCRIPTEN__)
    lightShader = LoadShader("Assets/Shaders/lighting_web.vs", "Assets/Shaders/lighting_web.fs");
#else
    cavityShader = LoadShader(0, "Assets/Shaders/cavity.frag");
    lightShader = LoadShader("Assets/Shaders/lighting.vs", "Assets/Shaders/lighting.fs");
    depthLoc = GetShaderLocation(cavityShader, "texture1");
#endif
    lightLoc = GetShaderLocation(lightShader, "texture0");
    ambientLoc = GetShaderLocation(lightShader, "ambient");
    viewPosLoc = GetShaderLocation(lightShader, "viewPos");
    viewCenterLoc = GetShaderLocation(lightShader, "viewCenter");
    ballShadowsLoc = GetShaderLocation(lightShader, "ballShadows");
    if (ballShadowsLoc == -1) ballShadowsLoc = GetShaderLocation(lightShader, "ballShadows[0]");
    shadowsEnabledLoc = GetShaderLocation(lightShader, "shadowsEnabled");
    int initShadows = 1;
    if (shadowsEnabledLoc != -1)
    {
        SetShaderValue(lightShader, shadowsEnabledLoc, &initShadows, SHADER_UNIFORM_INT);
    }
    // Lighting is currently statick so we can do all setup here
    SetShaderValue(lightShader, ambientLoc, &ambientStrength, SHADER_UNIFORM_VEC4);

    Color DimmedWhite = Color{ 24, 24, 24, 16 };
    // Create lights
    Light lights[MAX_LIGHTS] = { 0 };
    lights[0] = CreateLight(LightType::LIGHT_POINT, Vector3{ 0.0f, 55.0f, 0.0f }, Vector3{ 0.0f, 0.0f, 0.0f }, DimmedWhite, lightShader);
    lights[1] = CreateLight(LightType::LIGHT_POINT, Vector3{ 1.0f, 10.0f, 0.0f }, Vector3{ 0.0f, 0.0f, 0.0f }, DimmedWhite, lightShader);
    lights[2] = CreateLight(LightType::LIGHT_POINT, Vector3{ -1.0f, 10.0f, 0.0f }, Vector3{ 0.0f, 0.0f, 0.0f }, DimmedWhite, lightShader);
    lights[3] = CreateLight(LightType::LIGHT_POINT, Vector3{ 0.0f, 1.0f, 0.0f }, Vector3{ 0.0f, 0.0f, 0.0f }, DimmedWhite, lightShader);

    lights[0].enabled = true;
    lights[1].enabled = false;
    lights[2].enabled = false;
    lights[3].enabled = false;
    
    rlImGuiSetup(true);
}

RenderSetup::~RenderSetup()
{
    rlImGuiShutdown();
#if !defined(__EMSCRIPTEN__)
    UnloadShader(cavityShader);
#endif
    UnloadShader(lightShader);
    UnloadRenderTexture(canvas);
    CloseWindow();
}

void RenderSetup::Begin() {
    UpdateLightShader();
    // BeginTextureMode(canvas);
    ClearBackground(DARKGRAY);
    BeginMode3D(camera);
}

void RenderSetup::End() {
    EndMode3D();
    // EndTextureMode();

    BeginDrawing();
    // TODO: Eventually some post processing will be added
    // ClearBackground(BLACK);
        
    //     // Disable cavityShader for now
    //     BeginShaderMode(lightShader);

    //         SetShaderValueTexture(lightShader, lightLoc, canvas.texture);
            
            // DrawTextureRec(
            //     canvas.texture,
            //     Rectangle{ 0, 0, (float)canvas.texture.width, (float)-canvas.texture.height },
            //     Vector2{ 0, 0 },
            //     WHITE
            // );
    //     EndShaderMode();

        rlImGuiBegin();
}

void RenderSetup::FinalizeFrame() {
        rlImGuiEnd();
    EndDrawing();
}

void RenderSetup::Resize() {
    UnloadRenderTexture(canvas);
    canvas = LoadRenderTexture(GetScreenWidth(), GetScreenHeight());
    
    lightLoc = GetShaderLocation(lightShader, "texture0");
}


// Create a light and get shader locations
Light RenderSetup::CreateLight(int type, Vector3 position, Vector3 target, Color color, Shader shader)
{
    Light light = { 0 };

    if (lightsCount < MAX_LIGHTS)
    {
        light.enabled = true;
        light.type = type;
        light.position = position;
        light.target = target;
        light.color = color;

        // NOTE: Lighting shader naming must be the provided ones
        light.enabledLoc = GetShaderLocation(shader, TextFormat("lights[%i].enabled", lightsCount));
        light.typeLoc = GetShaderLocation(shader, TextFormat("lights[%i].type", lightsCount));
        light.positionLoc = GetShaderLocation(shader, TextFormat("lights[%i].position", lightsCount));
        light.targetLoc = GetShaderLocation(shader, TextFormat("lights[%i].target", lightsCount));
        light.colorLoc = GetShaderLocation(shader, TextFormat("lights[%i].color", lightsCount));

        UpdateLightValues(shader, light);
        
        lightsCount++;
    }

    return light;
}

// Send light properties to shader
// NOTE: Light shader locations should be available 
void RenderSetup::UpdateLightValues(Shader shader, Light light)
{
    // Send to shader light enabled state and type
    SetShaderValue(shader, light.enabledLoc, &light.enabled, SHADER_UNIFORM_INT);
    SetShaderValue(shader, light.typeLoc, &light.type, SHADER_UNIFORM_INT);

    // Send to shader light position values
    float position[3] = { light.position.x, light.position.y, light.position.z };
    SetShaderValue(shader, light.positionLoc, position, SHADER_UNIFORM_VEC3);

    // Send to shader light target position values
    float target[3] = { light.target.x, light.target.y, light.target.z };
    SetShaderValue(shader, light.targetLoc, target, SHADER_UNIFORM_VEC3);

    // Send to shader light color values
    float color[4] = { (float)light.color.r/(float)255, (float)light.color.g/(float)255, 
                       (float)light.color.b/(float)255, (float)light.color.a/(float)255 };
    SetShaderValue(shader, light.colorLoc, color, SHADER_UNIFORM_VEC4);
}

void RenderSetup::AssignShaderToMaterial(Model& inModel)
{
    if (lightShader.id == 0 || lightShader.id == rlGetShaderIdDefault())
    {
        return;
    }

    if (inModel.materialCount > 0)
    {
        for (int i = 0; i < inModel.materialCount; i++)
        {
            inModel.materials[i].shader = lightShader;
        }
    }
}

void RenderSetup::UpdateLightShader()
{
    cameraPos[0] = camera.position.x;
    cameraPos[1] = camera.position.y;
    cameraPos[2] = camera.position.z;
    cameraTarget[0] = camera.target.x;
    cameraTarget[1] = camera.target.y;
    cameraTarget[2] = camera.target.z;

    SetShaderValue(lightShader, viewPosLoc, cameraPos, SHADER_UNIFORM_VEC3);
    SetShaderValue(lightShader, viewCenterLoc, cameraTarget, SHADER_UNIFORM_VEC3);
    SetShaderValue(lightShader, ambientLoc, &ambientStrength, SHADER_UNIFORM_VEC4);
}

void RenderSetup::UpdateBallShadows(const Vector4* ballData, int count, bool enabled)
{
    if (lightShader.id == 0 || lightShader.id == rlGetShaderIdDefault())
    {
        return;
    }

    int enabledInt = enabled ? 1 : 0;
    if (shadowsEnabledLoc != -1)
    {
        SetShaderValue(lightShader, shadowsEnabledLoc, &enabledInt, SHADER_UNIFORM_INT);
    }

    if (enabled && ballShadowsLoc != -1 && ballData != nullptr && count > 0)
    {
        int clampedCount = (count > MAX_BALL_SHADOWS) ? MAX_BALL_SHADOWS : count;
        SetShaderValueV(lightShader, ballShadowsLoc, ballData, SHADER_UNIFORM_VEC4, clampedCount);
    }
}