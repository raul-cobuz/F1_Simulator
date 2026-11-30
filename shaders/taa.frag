#version 410 core

in vec2 vTexCoord;
out vec4 fColor;

uniform sampler2D currentTexture;
uniform sampler2D historyTexture;
uniform sampler2D depthTexture;
uniform mat4 invViewProjection;
uniform mat4 prevViewProjection;
uniform float blend;

// shortcut: camera-only reprojection (no motion vectors), so fast cars ghost slightly.
// Upgrade to a velocity buffer if object ghosting becomes distracting.
void main() {
    vec3 current = texture(currentTexture, vTexCoord).rgb;
    if (blend <= 0.001) { fColor = vec4(current, 1.0); return; }

    float depth = texture(depthTexture, vTexCoord).r;
    vec4 worldH = invViewProjection * vec4(vTexCoord * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 prevClip = prevViewProjection * vec4(worldH.xyz / worldH.w, 1.0);
    vec2 prevUV = prevClip.xy / prevClip.w * 0.5 + 0.5;

    vec3 history = current;
    if (prevUV.x > 0.0 && prevUV.x < 1.0 && prevUV.y > 0.0 && prevUV.y < 1.0)
        history = texture(historyTexture, prevUV).rgb;

    vec2 texel = 1.0 / vec2(textureSize(currentTexture, 0));
    vec3 lo = current, hi = current;
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y) {
            vec3 c = texture(currentTexture, vTexCoord + vec2(x, y) * texel).rgb;
            lo = min(lo, c);
            hi = max(hi, c);
        }
    history = clamp(history, lo, hi);
    fColor = vec4(mix(current, history, blend), 1.0);
}
