#version 410 core

uniform ivec2 activeSize;
uniform ivec2 historySize;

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
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec3 current = texelFetch(currentTexture, pixel, 0).rgb;
    if (blend <= 0.001) { fColor = vec4(current, 1.0); return; }


    // Closest-depth 3x3 dilation: pick the foreground velocity on moving object silhouettes.
    float closestDepth = 1.0;
    ivec2 closest = pixel;
    vec3 lo = current, hi = current;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            ivec2 q = clamp(pixel + ivec2(x, y), ivec2(0), activeSize - 1);
            vec3 c = texelFetch(currentTexture, q, 0).rgb;
            lo = min(lo, c);
            hi = max(hi, c);
            float d = texelFetch(depthTexture, q, 0).r;
            if (d < closestDepth) {
                closestDepth = d;
                closest = q;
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
        vec2 velocity = texelFetch(velocityTexture, closest, 0).rg;
        prevUV = vTexCoord - velocity;
    }

    vec3 history = current;
    bool validHistory = prevUV.x > 0.0 && prevUV.x < 1.0 && prevUV.y > 0.0 && prevUV.y < 1.0;
    if (validHistory) {
        vec2 pos = clamp(prevUV * vec2(historySize), vec2(0.5), vec2(historySize) - 0.5);
        history = texture(historyTexture, pos / vec2(textureSize(historyTexture, 0))).rgb;
    }
    history = clamp(history, lo, hi);

    float effectiveBlend = validHistory ? blend : 0.0;
    fColor = vec4(mix(current, history, effectiveBlend), 1.0);
}
