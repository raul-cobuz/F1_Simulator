#version 410 core

// One fragment per low-resolution ray. Each draw writes eight consecutive
// slice endpoints, carrying the last endpoint into the next draw.
layout(location = 0) out vec4 integrated[8];
uniform sampler2DArray previous;
uniform int row;
uniform int bandsPerRow;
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

float visibility(vec3 shadowOrigin, vec3 shadowDir, float dist) {
    vec3 uvz = shadowOrigin + shadowDir * dist;
    vec3 border = min(uvz, 1.0 - uvz);
    float fade = smoothstep(0.0, 0.04, min(border.x, min(border.y, border.z)));
    if (fade <= 0.0) return 1.0;
    float lit = step(uvz.z - 0.0007, textureLod(shadowMap, uvz.xy, 0.0).r);
    return mix(1.0, lit, fade);
}

vec3 localLights(vec3 p, vec3 ray, int index, uint mask) {
    vec3 sum = vec3(0.0);
    while (mask != 0u) {
        int i = findLSB(mask);
        mask &= mask - 1u;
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
    if (all(equal(spotLightColor, vec3(0.0)))) return sum;
    vec3 toSpot = spotLightPos - p;
    float d2 = dot(toSpot, toSpot);
    if (d2 > 32400.0) return sum;
    float d = sqrt(max(d2, 1e-6));
    float cone = smoothstep(spotOuterCos, spotInnerCos, dot(-toSpot / d, spotLightDirection));
    if (cone <= 0.0) return sum;
    sum += spotLightColor * cone * phase(dot(ray, toSpot) / d, 0.3)
         / (1.0 + 0.02 * d + 0.002 * d2);
    return sum;
}

vec4 lightMedium(vec3 ray, float distanceAlongRay, vec3 sun, bool hasSun,
                 vec3 shadowOrigin, vec3 shadowDir, int tile, uint mask) {
    vec3 p = cameraPos + ray * distanceAlongRay;
    float baseExt = density * exp(-max(p.y, 0.0) * heightFalloff);
    vec3 illumination = 0.78 * fogColor + 0.12 * ambientColor;
    if (baseExt < 1e-6) {
        return vec4(illumination, 0.0);
    }

    // World-space noise drifts independently of the camera.
    float patches = 1.0;
    if (variation > 0.0) {
        vec3 coord = (p - vec3(55.0, 0.0, 24.0) * drift) * vec3(1.0 / 560.0, 1.0 / 230.0, 1.0 / 560.0);
        float noise = textureLod(noiseVolume, coord, 0.0).r;
        if (distanceAlongRay < 140.0) {
            float detail = textureLod(noiseVolume, coord * 3.2, 0.0).r;
            float w = 0.3 * (1.0 - smoothstep(90.0, 140.0, distanceAlongRay));
            noise = mix(noise, detail, w);
        }
        patches = mix(1.0, smoothstep(0.15, 0.85, noise) * 2.0, variation);
    }
    float extinction = baseExt * patches;
    if (shaftStrength > 0.0 && extinction > 1e-7) {
        vec3 directional = hasSun ? sun * visibility(shadowOrigin, shadowDir, distanceAlongRay) : vec3(0.0);
        illumination += shaftStrength * (directional + localLights(p, ray, tile, mask));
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

    ivec2 tile = ivec2(uv * vec2(tileGrid));
    int index = tile.y * tileGrid.x + tile.x;
    int stride = tileGrid.x * tileGrid.y;
    uint mask = 0u;
    vec3 sun = vec3(0.0);
    bool hasSun = false;
    vec3 shadowOrigin = vec3(0.0);
    vec3 shadowDir = vec3(0.0);
    if (shaftStrength > 0.0) {
        // The first plane holds surface counts. The remaining planes hold fog masks.
        int offset = index + (1 + row * bandsPerRow) * stride;
        mask = uint(texelFetch(tileCounts, offset).r);
        if (bandsPerRow == 2) mask |= uint(texelFetch(tileCounts, offset + stride).r);
        sun = dirLightColor * phase(dot(ray, -dirLightDirection), 0.52);
        hasSun = any(greaterThan(sun, vec3(0.0)));
        if (hasSun) {
            shadowOrigin = 0.5 + 0.5 * (lightSpaceMatrix * vec4(cameraPos, 1.0)).xyz;
            shadowDir = 0.5 * (lightSpaceMatrix * vec4(ray, 0.0)).xyz;
        }
    }

    // Static per-cell interleaved gradient noise breaks up slice-stepping without flicker.
    float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));

    // Geometric spacing, with an exact restart at every row boundary.
    float edge = 4.0 * exp2(float(row * bandsPerRow));
    float ratio = exp2(float(bandsPerRow) / 8.0);
    float samplePos = mix(1.0, ratio, 0.25 + 0.5 * ign);
    float spanFactor = ratio - 1.0;
    for (int i = 0; i < 8; ++i) {
        float dist = edge * samplePos - 4.0;
        vec4 medium = lightMedium(ray, dist, sun, hasSun, shadowOrigin, shadowDir, index, mask);
        if (medium.a <= 0.0 && ray.y >= 0.0) {
            for (int j = i; j < 8; ++j) integrated[j] = sum;
            break;
        }
        float through = exp(-medium.a * edge * spanFactor);
        sum.rgb += sum.a * (1.0 - through) * medium.rgb;
        sum.a *= through;
        integrated[i] = sum;
        edge *= ratio;
    }
}
