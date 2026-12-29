#version 410 core

uniform ivec2 activeSize;

uniform sampler2D depthTexture;
uniform sampler2D aoTexture;
uniform sampler2D ambientTexture;
uniform vec2 depthParams;
uniform float strength;
out vec4 blockedLight;

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    float z = texelFetch(depthTexture, pixel, 0).r;
    float depth = depthParams.x / (z * 2.0 - 1.0 + depthParams.y);
    if (depth >= 80.0) discard;

    // Joint bilateral upsampling rejects samples across depth discontinuities.
    ivec2 size = (activeSize + 1) / 2;
    float tolerance = 0.025 + 0.012 * depth;
    float sum = 0.0, weights = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            ivec2 q = clamp(pixel / 2 + ivec2(x, y), ivec2(0), size - 1);
            vec2 sampleAO = texelFetch(aoTexture, q, 0).rg;
            vec2 offset = vec2(q * 2 - pixel);
            float dz = (sampleAO.y - depth) / tolerance;
            float w = exp2(-0.2 * dot(offset, offset) - dz * dz);
            sum += sampleAO.x * w;
            weights += w;
        }
    }
    float occlusion = min(0.9, strength * sum / max(weights, 0.001));
    blockedLight = vec4(texelFetch(ambientTexture, pixel, 0).rgb * occlusion, 0.0);
}
