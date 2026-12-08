#pragma once

// For setting up render settings like supported aspect ratios and display settings (V-sync, ani-ailiasing, etc...)
#include <raylib.h>

struct Light
{   
    int type;
    bool enabled;
    Vector3 position;
    Vector3 target;
    Color color;
    float attenuation;
    
    // Shader locations
    int enabledLoc;
    int typeLoc;
    int positionLoc;
    int targetLoc;
    int colorLoc;
    int attenuationLoc;
};

// Light type
enum LightType
{
    LIGHT_DIRECTIONAL = 0,
    LIGHT_POINT
};

class RenderSetup
{
public:
    RenderSetup();
    ~RenderSetup();

    void Begin();
    void End();
    void FinalizeFrame();
    void Resize();
    static constexpr int MAX_BALL_SHADOWS = 16;

    void AssignShaderToMaterial(Model& inModel);
    void UpdateLightShader();
    void UpdateBallShadows(const Vector4* ballData, int count, bool enabled);

    Camera& GetCamera() { return camera; }

private:
    Camera camera = { 0 };
    RenderTexture2D canvas;
    Shader lightShader;
    Shader cavityShader;
    int depthLoc;
    int lightLoc;
    int viewPosLoc;
    int viewCenterLoc;
    int ambientLoc;
    int ballShadowsLoc = -1;
    int shadowsEnabledLoc = -1;
    float cameraPos[3] = {0.0f, 0.0f, 0.0f};
    float cameraTarget[3]= {0.0f, 0.0f, 0.0f};
    Vector4 ambientStrength = {0.05f, 0.05f, 0.05f, 1.0f};
    int lightsCount = 0;    // Counter for creating lights
    static const int MAX_LIGHTS = 4;

    Light CreateLight(int type, Vector3 position, Vector3 target, Color color, Shader shader);
    void UpdateLightValues(Shader shader, Light light);
};


