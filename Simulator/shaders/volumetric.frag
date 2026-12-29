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
    float d = max(length(toSpot), 0.001);
    float cone = smoothstep(spotOuterCos, spotInnerCos, dot(-toSpot / d, spotLightDirection));
    sum += spotLightColor * cone * phase(dot(ray, toSpot) / d, 0.3)
         / (1.0 + 0.02 * d + 0.002 * d * d);
    return sum;
}

vec4 lightMedium(vec3 ray, float distanceAlongRay, vec3 sun, int tile, uint mask) {
    vec3 p = cameraPos + ray * distanceAlongRay;

    // World-space noise drifts independently of the camera.
    float patches = 1.0;
    if (variation > 0.0) {
        vec3 coord = (p - vec3(55.0, 0.0, 24.0) * drift) / vec3(560.0, 230.0, 560.0);
        float noise = 0.7 * texture(noiseVolume, coord).r + 0.3 * texture(noiseVolume, coord * 3.2).r;
        patches = mix(1.0, smoothstep(0.15, 0.85, noise) * 2.0, variation);
    }
    float extinction = density * patches * exp(-max(p.y, 0.0) * heightFalloff);
    vec3 illumination = 0.78 * fogColor + 0.12 * ambientColor;
    if (shaftStrength > 0.0 && extinction > 1e-7) {
        vec3 directional = any(greaterThan(sun, vec3(0.0))) ? sun * visibility(p) : vec3(0.0);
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
    if (shaftStrength > 0.0) {
        // The first plane holds surface counts. The remaining planes hold fog masks.
        int offset = index + (1 + row * bandsPerRow) * stride;
        mask = uint(texelFetch(tileCounts, offset).r);
        if (bandsPerRow == 2) mask |= uint(texelFetch(tileCounts, offset + stride).r);
        sun = dirLightColor * phase(dot(ray, -dirLightDirection), 0.52);
    }

    // Geometric spacing, with an exact restart at every row boundary.
    float edge = 4.0 * exp2(float(row * bandsPerRow));
    float ratio = exp2(float(bandsPerRow) / 8.0);
    float midpoint = sqrt(ratio);
    for (int i = 0; i < 8; ++i) {
        vec4 medium = lightMedium(ray, edge * midpoint - 4.0, sun, index, mask);
        float through = exp(-medium.a * edge * (ratio - 1.0));
        sum.rgb += sum.a * (1.0 - through) * medium.rgb;
        sum.a *= through;
        integrated[i] = sum;
        edge *= ratio;
    }
}
