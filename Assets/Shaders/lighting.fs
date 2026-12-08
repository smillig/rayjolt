#version 330

// Input vertex attributes (from vertex shader)
in vec3 fragPosition;
in vec2 fragTexCoord;
in vec4 fragColor;
in vec3 fragNormal;

// Input uniform values
uniform sampler2D texture0;
uniform vec4 colDiffuse;

// Output fragment color
out vec4 finalColor;

// NOTE: Add your custom variables here

#define     MAX_LIGHTS              4
#define     LIGHT_DIRECTIONAL       0
#define     LIGHT_POINT             1
#define     MAX_BALL_SHADOWS        16

struct Light {
    int enabled;
    int type;
    vec3 position;
    vec3 target;
    vec4 color;
};

// Input lighting values
uniform Light lights[MAX_LIGHTS];
uniform vec4 ambient;
uniform vec3 viewPos;

// Analytical sphere shadows (xyz = world position, w = radius; w <= 0 = inactive)
uniform vec4 ballShadows[MAX_BALL_SHADOWS];
uniform int shadowsEnabled;

float ComputeSphereAO(vec3 pos, vec3 normal)
{
    float ao = 1.0;
    for (int j = 0; j < MAX_BALL_SHADOWS; j++)
    {
        vec4 s = ballShadows[j];
        if (s.w <= 0.001) continue;

        vec3 toSphere = s.xyz - pos;
        float dist = length(toSphere);
        // Skip self-occlusion for fragments on this sphere's own surface
        if (dist < s.w * 1.015) continue;

        vec3 dir = toSphere / dist;
        float cosTheta = max(dot(normal, dir), 0.0);
        float ratio = s.w / dist;
        float sphereAO = clamp(1.0 - (ratio * ratio) * cosTheta * 1.15, 0.0, 1.0);
        ao *= mix(0.32, 1.0, sphereAO);
    }
    return ao;
}

float ComputeSphereShadow(vec3 pos, vec3 lightDir)
{
    float shadow = 1.0;
    for (int j = 0; j < MAX_BALL_SHADOWS; j++)
    {
        vec4 s = ballShadows[j];
        if (s.w <= 0.001) continue;

        vec3 toSphere = s.xyz - pos;
        float dist = length(toSphere);
        // Skip self-shadowing for fragments on this sphere's own surface
        if (dist < s.w * 1.015) continue;

        float t = dot(toSphere, lightDir);
        if (t <= 0.0) continue;

        float d2 = dot(toSphere, toSphere) - t * t;
        float d = sqrt(max(d2, 0.0));
        float penumbra = 0.06 + 0.14 * t;
        float vis = smoothstep(s.w - penumbra * 0.4, s.w + penumbra, d);
        shadow = min(shadow, mix(0.25, 1.0, vis));
    }
    return shadow;
}

void main()
{
    vec4 texelColor = texture(texture0, fragTexCoord);
    vec3 normal = normalize(fragNormal);
    vec3 viewD = normalize(viewPos - fragPosition);
    
    vec3 diffuse = vec3(0.0);
    vec3 specular = vec3(0.0);
    vec4 tint = colDiffuse * fragColor;

    float ao = (shadowsEnabled == 1) ? ComputeSphereAO(fragPosition, normal) : 1.0;

    for (int i = 0; i < MAX_LIGHTS; i++)
    {
        if (lights[i].enabled == 1)
        {
            vec3 lightDir = vec3(0.0);
            if (lights[i].type == LIGHT_DIRECTIONAL)
                lightDir = -normalize(lights[i].target - lights[i].position);
            else
                lightDir = normalize(lights[i].position - fragPosition);

            float shadow = (shadowsEnabled == 1) ? ComputeSphereShadow(fragPosition, lightDir) : 1.0;

            // Diffuse
            float NdotL = max(dot(normal, lightDir), 0.0);
            diffuse += lights[i].color.rgb * NdotL * shadow;

            // Specular (Blinn-Phong for better billiard ball shine)
            if (NdotL > 0.0) {
                vec3 halfDir = normalize(lightDir + viewD);
                float specCo = pow(max(dot(normal, halfDir), 0.0), 256.0);
                specular += lights[i].color.rgb * specCo * shadow;
            }
        }
    }

    // Combine: (Texture * (Ambient * AO + Diffuse * softAO)) + Specular
    vec3 finalRGB = (texelColor.rgb * (ambient.rgb * ao + diffuse * mix(0.65, 1.0, ao))) + specular;
    
    // Apply Tint
    finalRGB *= tint.rgb;

    // Gamma correction (Required for realistic lighting)
    finalColor = vec4(pow(finalRGB, vec3(1.0/2.2)), texelColor.a);
}
