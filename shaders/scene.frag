#version 430 core

in vec3 fPosition;
in vec3 fNormal;
in vec2 fTexCoords;
in vec4 fFragPosLightSpace;
in vec4 fCurrClip;
in vec4 fPrevClip;

layout(location = 0) out vec4 fColor;
layout(location = 1) out vec4 fBrightColor;
layout(location = 2) out vec2 fVelocity;

uniform vec3 viewPos;
uniform vec3 ambientColor;
uniform vec3 dirLightDirection;
uniform vec3 dirLightColor;

layout(std430, binding = 4) readonly buffer LightPositions { vec4 lightPosRadius[]; };
layout(std430, binding = 5) readonly buffer LightColors { vec4 lightColorIntensity[]; };
layout(std430, binding = 6) readonly buffer TileCounts { int tileCount[]; };
layout(std430, binding = 7) readonly buffer TileIndices { int tileIndices[]; };

uniform ivec2 tileGrid;
uniform vec2 tilePixelSize;
const int MAX_TILE_LIGHTS = 32; // keep in sync with main.cpp

uniform vec3 spotLightPos;
uniform vec3 spotLightDirection;
uniform vec3 spotLightColor;
uniform float spotInnerCos;
uniform float spotOuterCos;

uniform sampler2D diffuseTexture;
uniform sampler2D specularTexture;
uniform vec3 accentColor;
uniform float accentMix;
uniform vec3 emissiveColor;
uniform sampler2D shadowMap;
uniform bool flatShading;

uniform vec3 fogColor;
uniform float fogDensity;
uniform bool fogEnabled;
uniform float wetness;
uniform float parallaxStrength;
uniform float objectAlpha;

vec3 blinnPhong(vec3 N, vec3 V, vec3 L, vec3 lightColor, vec3 albedo, vec3 specMask) {
    float diffuse = max(dot(N, L), 0.0);
    vec3 halfVector = normalize(V + L);
    float shininess = mix(80.0, 220.0, wetness);
    float specular = pow(max(dot(N, halfVector), 0.0), shininess) * mix(0.35, 0.95, wetness);
    return (albedo * diffuse + specMask * specular) * lightColor;
}

float shadowFactor(vec3 N, vec3 L) {
    vec3 proj = fFragPosLightSpace.xyz / fFragPosLightSpace.w;
    proj = proj * 0.5 + 0.5;
    if (proj.z > 1.0) return 0.0;

    float bias = max(0.0015 * (1.0 - dot(N, L)), 0.0004);
    vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0));
    float shadow = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float closest = texture(shadowMap, proj.xy + vec2(x, y) * texel).r;
            shadow += proj.z - bias > closest ? 1.0 : 0.0;
        }
    }
    return shadow / 9.0;
}

void main() {
    vec3 N = normalize(fNormal);
    vec3 V = normalize(viewPos - fPosition);

    if (flatShading) {
        vec3 faceNormal = cross(dFdx(fPosition), dFdy(fPosition));
        float faceLength = length(faceNormal);
        if (faceLength > 1e-8) {
            faceNormal /= faceLength;
            N = dot(faceNormal, V) < 0.0 ? -faceNormal : faceNormal;
        }
    }

    // shortcut: single-step parallax using the specular map as a pseudo height (no real height
    // texture). Upgrade to steep parallax / relief with self-shadowing if surfaces need depth.
    vec2 texCoords = fTexCoords;
    if (parallaxStrength > 0.0001) {
        vec3 dp1 = dFdx(fPosition);
        vec3 dp2 = dFdy(fPosition);
        vec2 duv1 = dFdx(fTexCoords);
        vec2 duv2 = dFdy(fTexCoords);
        vec3 tangent = dp1 * duv2.y - dp2 * duv1.y;
        vec3 bitangent = -dp1 * duv2.x + dp2 * duv1.x;
        // Box-projected UVs can collapse on a vertical wall.
        if (dot(tangent,tangent) > 1e-14 && dot(bitangent,bitangent) > 1e-14) {
            vec3 T = normalize(tangent), B = normalize(bitangent);
            vec3 Vt = vec3(dot(V,T), dot(V,B), dot(V,cross(T,B)));
            float height = texture(specularTexture, fTexCoords).r;
            texCoords -= (Vt.xy / max(Vt.z,0.3)) * height * parallaxStrength;
        }
    }

    vec3 albedo = texture(diffuseTexture, texCoords).rgb;
    albedo *= mix(1.0, 0.82, wetness);
    float luma = dot(albedo, vec3(0.299, 0.587, 0.114));
    if (accentMix >= 0.0) {
        albedo = mix(albedo, accentColor * (0.35 + 0.65 * luma), accentMix);
    } else {
        float stripeMask = smoothstep(0.45, 0.70, luma);
        albedo = mix(albedo, accentColor * (0.35 + 0.65 * luma), stripeMask * clamp(-accentMix, 0.0, 1.0));
    }
    vec3 specMask = texture(specularTexture, texCoords).rgb;
    vec3 color = ambientColor * albedo;

    vec3 dirToLight = normalize(-dirLightDirection);
    color += (1.0 - shadowFactor(N, dirToLight)) * blinnPhong(N, V, dirToLight, dirLightColor, albedo, specMask);

    ivec2 tile = clamp(ivec2(gl_FragCoord.xy / tilePixelSize), ivec2(0), tileGrid - 1);
    int tileIndex = tile.y * tileGrid.x + tile.x;
    int lightsInTile = min(tileCount[tileIndex], MAX_TILE_LIGHTS);
    for (int i = 0; i < lightsInTile; ++i) {
        int li = tileIndices[tileIndex * MAX_TILE_LIGHTS + i];
        vec3 toLight = lightPosRadius[li].xyz - fPosition;
        float distance = length(toLight);
        if (distance > lightPosRadius[li].w) continue;
        vec3 L = toLight / max(distance, 0.001);
        float attenuation = 1.0 / (1.0 + 0.02 * distance + 0.0016 * distance * distance);
        color += blinnPhong(N, V, L, lightColorIntensity[li].rgb * lightColorIntensity[li].w * attenuation, albedo, specMask);
    }

    vec3 toSpotLight = spotLightPos - fPosition;
    float spotDistance = length(toSpotLight);
    vec3 Lspot = toSpotLight / max(spotDistance, 0.001);
    float theta = dot(normalize(fPosition - spotLightPos), spotLightDirection);
    float spotMask = clamp((theta - spotOuterCos) / (spotInnerCos - spotOuterCos), 0.0, 1.0);
    spotMask = spotMask * spotMask * (3.0 - 2.0 * spotMask);
    float spotAttenuation = 1.0 / (1.0 + 0.02 * spotDistance + 0.002 * spotDistance * spotDistance);
    color += blinnPhong(N, V, Lspot, spotLightColor * spotMask * spotAttenuation, albedo, specMask);

    if (fTexCoords.x > 0.88 && fTexCoords.y > 0.88) {
        color += emissiveColor;
    }

    if (fogEnabled) {
        float fogAmount = 1.0 - exp(-pow(fogDensity * length(viewPos - fPosition), 2.0));
        color = mix(color, fogColor, fogAmount);
    }

    if (objectAlpha < 0.99) {
        float rim = pow(1.0 - max(dot(N, V), 0.0), 2.4);
        color = mix(color, vec3(0.45, 0.80, 1.0), 0.22) + vec3(0.35, 0.75, 1.0) * rim * 0.75;
    }

    fColor = vec4(color, objectAlpha);
    float brightness = dot(color, vec3(0.2126, 0.7152, 0.0722));
    fBrightColor = vec4(color * smoothstep(0.8, 1.6, brightness) * objectAlpha, objectAlpha);
    if (fCurrClip.w > 1e-5 && fPrevClip.w > 1e-5) {
        vec2 currUV = (fCurrClip.xy / fCurrClip.w) * 0.5 + 0.5;
        vec2 prevUV = (fPrevClip.xy / fPrevClip.w) * 0.5 + 0.5;
        fVelocity = currUV - prevUV;
    } else {
        fVelocity = vec2(0.0);
    }
}
