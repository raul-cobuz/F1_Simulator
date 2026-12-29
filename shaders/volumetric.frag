#version 410 core

// One fragment per low-resolution ray. Each draw writes eight consecutive
// slice endpoints, carrying the last endpoint into the next draw.
layout(location = 0) out vec4 integrated[8];
uniform sampler2DArray previous;
uniform int row;
uniform ivec2 grid;
uniform mat4 invViewProjection;
uniform mat4 lightSpaceMatrix;
uniform vec3 cameraPos;
uniform sampler2D shadowMap;
uniform sampler3D noiseVolume;
uniform float density;
uniform float heightFalloff;
uniform float variation;
uniform float drift;
uniform vec3 fogColor;
uniform float shaftStrength;

uniform vec3 ambientColor;
uniform vec3 dirLightDirection;
uniform vec3 dirLightColor;
uniform vec3 spotLightPos;
uniform vec3 spotLightDirection;
uniform vec3 spotLightColor;
uniform float spotInnerCos;
uniform float spotOuterCos;
uniform samplerBuffer lightPositions;
uniform samplerBuffer lightColors;
uniform isamplerBuffer tileCounts;
uniform isamplerBuffer tileIndices;
uniform ivec2 tileGrid;
uniform int maxTileLights;

// Henyey-Greenstein phase function for forward scattering in water droplets.
float phase(float cosine, float g) {
    float q = 1.0 + g * g - 2.0 * g * clamp(cosine, -1.0, 1.0);
    return (1.0 - g * g) / (12.56637 * q * sqrt(q));
}

float visibility(vec3 p) {
    vec4 clip = lightSpaceMatrix * vec4(p, 1.0);
    vec3 uvz = 0.5 + 0.5 * clip.xyz / clip.w;
    vec3 border = min(uvz, 1.0 - uvz);
    float fade = smoothstep(0.0, 0.04, min(border.x, min(border.y, border.z)));
    if (fade <= 0.0) return 1.0;
    vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0));
    float lit = 0.0;
    for (int i = 0; i < 4; ++i) {
        vec2 offset = vec2(i & 1, i >> 1) - 0.5;
        lit += step(uvz.z - 0.0007, textureLod(shadowMap, uvz.xy + offset * texel, 0.0).r);
    }
    return mix(1.0, lit * 0.25, fade);
}

vec3 localLights(vec3 p, vec3 ray, vec2 uv) {
    ivec2 tile = ivec2(uv * vec2(tileGrid));
    int index = tile.y * tileGrid.x + tile.x;
    int count = min(texelFetch(tileCounts, index).r, maxTileLights);
    vec3 sum = vec3(0.0);
    for (int i = 0; i < count; ++i) {
        int id = texelFetch(tileIndices, index * maxTileLights + i).r;
        vec4 light = texelFetch(lightPositions, id);
        vec3 delta = light.xyz - p;
        float d2 = dot(delta, delta);
        if (d2 >= light.w * light.w) continue;
        float d = sqrt(max(d2, 1e-6));
        vec4 power = texelFetch(lightColors, id);
        float attenuation = (1.0 - smoothstep(0.65 * light.w, light.w, d))
                          / (1.0 + 0.02 * d + 0.0016 * d2);
        sum += power.rgb * power.w * attenuation * phase(dot(ray, delta) / d, 0.45);
    }
    vec3 toSpot = spotLightPos - p;
    float d = max(length(toSpot), 0.001);
    float cone = smoothstep(spotOuterCos, spotInnerCos, dot(-toSpot / d, spotLightDirection));
    sum += spotLightColor * cone * phase(dot(ray, toSpot) / d, 0.3)
         / (1.0 + 0.02 * d + 0.002 * d * d);
    return sum;
}

vec4 lightMedium(vec3 ray, vec2 uv, int layer) {
    float distanceAlongRay = 4.0 * (exp2((float(layer) + 0.5) / 8.0) - 1.0);
    vec3 p = cameraPos + ray * distanceAlongRay;

    // World-space noise drifts independently of the camera.
    vec3 coord = (p - vec3(55.0, 0.0, 24.0) * drift) / vec3(560.0, 230.0, 560.0);
    float noise = 0.7 * texture(noiseVolume, coord).r + 0.3 * texture(noiseVolume, coord * 3.2).r;
    float patches = mix(1.0, smoothstep(0.15, 0.85, noise) * 2.0, variation);
    float extinction = density * patches * exp(-max(p.y, 0.0) * heightFalloff);
    vec3 illumination = 0.78 * fogColor + 0.12 * ambientColor;
    if (shaftStrength > 0.0 && extinction > 1e-7) {
        vec3 directional = dirLightColor * visibility(p) * phase(dot(ray, -dirLightDirection), 0.52);
        illumination += shaftStrength * (directional + localLights(p, ray, uv));
    }
    return vec4(illumination, extinction);
}

void main() {
    vec2 uv = gl_FragCoord.xy / vec2(grid);
    vec4 world = invViewProjection * vec4(uv * 2.0 - 1.0, 0.0, 1.0);
    vec3 ray = normalize(world.xyz / world.w - cameraPos);
    ivec2 cell = ivec2(gl_FragCoord.xy);
    vec4 sum = vec4(0.0, 0.0, 0.0, 1.0);
    if (row > 0)
        sum = texelFetch(previous, ivec3(cell, ((row - 1) / 2) * 8 + 7), 0);

    float nearEdge = 4.0 * (exp2(float(row)) - 1.0);
    for (int i = 0; i < 8; ++i) {
        float farEdge = 4.0 * (exp2(float(row) + float(i + 1) / 8.0) - 1.0);
        vec4 medium = lightMedium(ray, uv, row * 8 + i);
        float through = exp(-medium.a * (farEdge - nearEdge));
        sum.rgb += sum.a * (1.0 - through) * medium.rgb;
        sum.a *= through;
        integrated[i] = sum;
        nearEdge = farEdge;
    }
}
