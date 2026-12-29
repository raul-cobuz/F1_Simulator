#version 410 core

uniform ivec2 activeSize;

out vec4 fColor;
uniform sampler2D sceneTexture;
uniform sampler2D depthTexture;
uniform sampler2D traceTexture;
uniform vec2 depthParams;
uniform float wetness;

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec4 scene = texelFetch(sceneTexture, pixel, 0);
    float z = texelFetch(depthTexture, pixel, 0).r;
    float weight = clamp(2.0 - scene.a, 0.0, 1.0);
    fColor = vec4(scene.rgb, 1.0);
    if (z >= 0.9999 || weight < 0.01) return;

    float depth = depthParams.x / (z * 2.0 - 1.0 + depthParams.y);
    float invTolerance = 1.0 / (0.04 + 0.025 * depth);
    ivec2 limit = (activeSize + 1) / 2 - 1;
    ivec2 base = pixel / 2;
    vec2 fraction = vec2(pixel - 2 * base) * 0.5;
    vec3 sum = vec3(0.0);
    float total = 0.0;
    // Trace samples sit on even full-resolution pixels. Reject missing rays
    // and attenuate isolated samples instead of stretching them across edges.
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) {
            ivec2 q = min(base + ivec2(x, y), limit);
            vec4 r = texelFetch(traceTexture, q, 0);
            vec2 spatial = mix(1.0 - fraction, fraction, vec2(x, y));
            float dz = (r.a - depth) * invTolerance;
            float w = spatial.x * spatial.y * exp2(-dz * dz);
            sum += r.rgb * w;
            total += w;
        }
    }
    fColor.rgb += sum * (0.85 * wetness * weight / max(total, 0.2));
}
