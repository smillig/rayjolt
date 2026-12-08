#version 100

precision mediump float;

varying vec3 fragPosition;
varying vec2 fragTexCoord;
varying vec4 fragColor;
varying vec3 fragNormal;

uniform sampler2D texture0;
uniform vec4 colDiffuse;

#define MAX_LIGHTS 4
#define LIGHT_DIRECTIONAL 0
#define LIGHT_POINT 1
#define MAX_BALL_SHADOWS 16

struct Light {
    int enabled;
    int type;
    vec3 position;
    vec3 target;
    vec4 color;
};

uniform Light lights[MAX_LIGHTS];
uniform vec4 ambient;
uniform vec3 viewPos;
uniform vec3 viewCenter;

// Analytical sphere shadows (xyz = world position, w = radius; w <= 0 = inactive)
uniform vec4 ballShadows[MAX_BALL_SHADOWS];
uniform int shadowsEnabled;

float ComputeSphereAO(vec3 pos, vec3 normal)
{
    float ao = 1.0;
    for (int j = 0; j < MAX_BALL_SHADOWS; j++)
    {
        vec4 s = ballShadows[j];
        if (s.w > 0.001)
        {
            vec3 toSphere = s.xyz - pos;
            float dist = length(toSphere);
            if (dist >= s.w * 1.015)
            {
                vec3 dir = toSphere / dist;
                float cosTheta = max(dot(normal, dir), 0.0);
                float ratio = s.w / dist;
                float sphereAO = clamp(1.0 - (ratio * ratio) * cosTheta * 1.15, 0.0, 1.0);
                ao *= mix(0.32, 1.0, sphereAO);
            }
        }
    }
    return ao;
}

float ComputeSphereShadow(vec3 pos, vec3 lightDir)
{
    float shadow = 1.0;
    for (int j = 0; j < MAX_BALL_SHADOWS; j++)
    {
        vec4 s = ballShadows[j];
        if (s.w > 0.001)
        {
            vec3 toSphere = s.xyz - pos;
            float dist = length(toSphere);
            if (dist >= s.w * 1.015)
            {
                float t = dot(toSphere, lightDir);
                if (t > 0.0)
                {
                    float d2 = dot(toSphere, toSphere) - t * t;
                    float d = sqrt(max(d2, 0.0));
                    float penumbra = 0.06 + 0.14 * t;
                    float vis = smoothstep(s.w - penumbra * 0.4, s.w + penumbra, d);
                    shadow = min(shadow, mix(0.25, 1.0, vis));
                }
            }
        }
    }
    return shadow;
}

void main()
{
    vec4 texelColor = texture2D(texture0, fragTexCoord);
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

            float NdotL = max(dot(normal, lightDir), 0.0);
            diffuse += lights[i].color.rgb * NdotL * shadow;

            if (NdotL > 0.0)
            {
                vec3 halfDir = normalize(lightDir + viewD);
                float specCo = pow(max(dot(normal, halfDir), 0.0), 64.0);
                specular += lights[i].color.rgb * specCo * shadow;
            }
        }
    }

    vec3 finalRGB = (texelColor.rgb * (ambient.rgb * ao + diffuse * mix(0.65, 1.0, ao))) + specular;
    finalRGB *= tint.rgb;

    gl_FragColor = vec4(pow(finalRGB, vec3(1.0 / 2.2)), texelColor.a * tint.a);
}
