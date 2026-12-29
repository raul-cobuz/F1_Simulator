#version 410 core

uniform sampler2D sceneTexture;
uniform ivec2 sceneSize;

in vec2 vTexCoord;
out float fLogLuma;

// Downsample HDR scene into a 64x64 log2-luminance buffer for hardware mipmap averaging.
// Subtle center-bottom weighting prioritizes the road, cars and tunnel ahead over bright sky.
void main() {
    vec2 cap = vec2(textureSize(sceneTexture, 0));
    vec2 uv = clamp(vTexCoord * vec2(sceneSize), vec2(0.5), vec2(sceneSize) - 0.5) / cap;
    vec3 hdr = max(texture(sceneTexture, uv).rgb, vec3(0.0));
    float luma = dot(hdr, vec3(0.2126, 0.7152, 0.0722));

    // Gently reduce top-sky dominance so tunnel exits and night floodlights adapt naturally.
    float skyAtten = mix(1.0, 0.65, smoothstep(0.55, 0.95, vTexCoord.y));
    float clamped = clamp(luma * skyAtten, 0.015, 16.0);
    fLogLuma = log2(clamped);
}
