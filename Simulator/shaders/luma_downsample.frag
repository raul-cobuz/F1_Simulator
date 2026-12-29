#version 410 core

uniform sampler2D sceneTexture;
uniform ivec2 sceneSize;

in vec2 vTexCoord;
out vec2 meter;

// Downsample HDR scene into a 64x64 log2-luminance buffer for hardware mipmap averaging.
// Subtle center-bottom weighting prioritizes the road, cars and tunnel ahead over bright sky.
void main() {
    vec2 cap = vec2(textureSize(sceneTexture, 0));
    vec2 uv = clamp(vTexCoord * vec2(sceneSize), vec2(0.5), vec2(sceneSize) - 0.5) / cap;
    vec3 hdr = max(texture(sceneTexture, uv).rgb, vec3(0.0));
    float luma = dot(hdr, vec3(0.2126, 0.7152, 0.0722));

    // Average weighted log luminance and weight together. Uniform scenes
    // retain the same reading regardless of sky coverage or aspect ratio.
    vec2 offset = (vTexCoord - vec2(0.5, 0.43)) * vec2(1.5, 2.0);
    float weight = 0.15 + 0.85 * exp(-3.0 * dot(offset, offset));
    meter = vec2(log2(clamp(luma, 0.015, 16.0)) * weight, weight);
}
