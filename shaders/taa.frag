#version 410 core

in vec2 vTexCoord;
out vec4 fColor;

uniform sampler2D currentTexture;
uniform sampler2D historyTexture;
uniform sampler2D depthTexture;
uniform sampler2D velocityTexture;
uniform mat4 invViewProjection;
uniform mat4 prevViewProjection;
uniform float blend;

// Per-object velocity-buffer reprojection with 3x3 closest-depth velocity dilation
// to eliminate ghosting on fast-moving F1 cars and spinning wheels.
void main() {
    vec3 current = texture(currentTexture, vTexCoord).rgb;
    if (blend <= 0.001) { fColor = vec4(current, 1.0); return; }

    vec2 texel = 1.0 / vec2(textureSize(currentTexture, 0));

    // Closest-depth 3x3 dilation: pick the foreground velocity on moving object silhouettes.
    float closestDepth = 1.0;
    vec2 bestOffset = vec2(0.0);
    vec3 lo = current, hi = current;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            vec2 offset = vec2(x, y) * texel;
            vec2 sampleUV = vTexCoord + offset;
            vec3 c = texture(currentTexture, sampleUV).rgb;
            lo = min(lo, c);
            hi = max(hi, c);
            float d = texture(depthTexture, sampleUV).r;
            if (d < closestDepth) {
                closestDepth = d;
                bestOffset = offset;
            }
        }
    }

    vec2 prevUV;
    if (closestDepth >= 0.9999) {
        // Skybox fallback: camera-only reprojection at far plane.
        vec4 worldH = invViewProjection * vec4(vTexCoord * 2.0 - 1.0, closestDepth * 2.0 - 1.0, 1.0);
        vec4 prevClip = prevViewProjection * vec4(worldH.xyz / worldH.w, 1.0);
        prevUV = prevClip.xy / prevClip.w * 0.5 + 0.5;
    } else {
        vec2 velocity = texture(velocityTexture, vTexCoord + bestOffset).rg;
        prevUV = vTexCoord - velocity;
    }

    vec3 history = current;
    bool validHistory = prevUV.x > 0.0 && prevUV.x < 1.0 && prevUV.y > 0.0 && prevUV.y < 1.0;
    if (validHistory) {
        history = texture(historyTexture, prevUV).rgb;
    }
    history = clamp(history, lo, hi);

    float effectiveBlend = validHistory ? blend : 0.0;
    fColor = vec4(mix(current, history, effectiveBlend), 1.0);
}
