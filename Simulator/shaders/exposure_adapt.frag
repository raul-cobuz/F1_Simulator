#version 410 core

uniform sampler2D lumaTexture;
uniform sampler2D prevExposureTexture;
uniform float dt;
uniform float reset;

out float fExposure;

// 1x1 GPU eye adaptation: reads the 1x1 mip (level 6) of the 64x64 log2-luminance pyramid
// and smoothly adapts exposure with faster bright adaptation and slower dark adaptation.
void main() {
    vec2 meter = textureLod(lumaTexture, vec2(0.5), 6.0).rg;
    float avgLogLuma = meter.x / max(meter.y, 0.001);
    float avgLuma = exp2(avgLogLuma);

    // Key value calibrated to match natural daytime contrast (~1.0x) while lifting dark tunnels/night.
    const float keyValue = 0.16;
    float target = clamp(keyValue / max(avgLuma, 0.02), 0.55, 1.65);

    if (reset > 0.5) {
        fExposure = target;
        return;
    }

    float prev = texelFetch(prevExposureTexture, ivec2(0), 0).r;
    if (!(prev > 0.0) || prev > 10.0) prev = target;

    float speed = target > prev ? 1.35 : 3.2;
    float factor = 1.0 - exp(-clamp(dt, 0.0, 0.2) * speed);
    fExposure = prev + (target - prev) * factor;
}
