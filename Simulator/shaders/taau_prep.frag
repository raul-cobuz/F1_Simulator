#version 410 core

uniform ivec2 activeSize;
uniform ivec2 outputSize;

uniform sampler2D currentTexture;
uniform sampler2D depthTexture;
uniform sampler2D velocityTexture;
uniform sampler2D reactiveTexture; // hdrBrightTex: .a holds translucent/particle reactivity

// Ultra-compact 2x GL_RGBA8 (8 bytes/pixel) render-resolution pre-pass outputs:
// - Attachment 0: encoded YCoCg boxMin in .rgb, closest 5-tap depth offset index (0..8) in .a
// - Attachment 1: encoded YCoCg boxMax in .rgb, 5-tap dilated reactive mask in .a
layout(location = 0) out vec4 fBoxMinOffset;
layout(location = 1) out vec4 fBoxMax;

float luminance(vec3 c) {
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec3 tonemap(vec3 c) {
    return c / (1.0 + max(luminance(c), 0.0));
}

vec3 rgbToYCoCg(vec3 c) {
    float y  =  0.25 * c.r + 0.5 * c.g + 0.25 * c.b;
    float co =  0.5  * c.r             - 0.5  * c.b;
    float cg = -0.25 * c.r + 0.5 * c.g - 0.25 * c.b;
    return vec3(y, co, cg);
}

void main() {
    ivec2 centerPx = clamp(ivec2(gl_FragCoord.xy), ivec2(0), activeSize - 1);

    vec3 m1 = vec3(0.0);
    vec3 m2 = vec3(0.0);
    vec3 min3 = vec3(1e6), max3 = vec3(-1e6);
    vec3 min5 = vec3(1e6), max5 = vec3(-1e6);

    float closestDepth = 1.0;
    ivec2 closestOffset = ivec2(0);
    float maxReactive = 0.0;

    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            ivec2 q = clamp(centerPx + ivec2(dx, dy), ivec2(0), activeSize - 1);
            vec3 c = max(texelFetch(currentTexture, q, 0).rgb, vec3(0.0));
            vec3 cY = rgbToYCoCg(tonemap(c));
            m1 += cY;
            m2 += cY * cY;
            min3 = min(min3, cY);
            max3 = max(max3, cY);

            if (abs(dx) + abs(dy) <= 1) {
                min5 = min(min5, cY);
                max5 = max(max5, cY);
                float d = texelFetch(depthTexture, q, 0).r;
                if (d < closestDepth) {
                    closestDepth = d;
                    closestOffset = ivec2(dx, dy);
                }
                maxReactive = max(maxReactive, texelFetch(reactiveTexture, q, 0).a);
            }
        }
    }

    ivec2 closestPx = clamp(centerPx + closestOffset, ivec2(0), activeSize - 1);
    vec2 velocity = closestDepth >= 0.9999
        ? vec2(0.0)
        : texelFetch(velocityTexture, closestPx, 0).rg;

    vec3 mu = m1 / 9.0;
    vec3 sigma = sqrt(max(m2 / 9.0 - mu * mu, vec3(0.0)));
    float velocityPx = length(velocity * vec2(outputSize));
    float motionFactor = clamp(velocityPx / 16.0, 0.0, 1.0);
    float gamma = mix(1.22, 0.90, motionFactor);

    vec3 softMin = 0.5 * (min3 + min5);
    vec3 softMax = 0.5 * (max3 + max5);
    vec3 boxMin = max(softMin, mu - gamma * sigma);
    vec3 boxMax = min(softMax, mu + gamma * sigma);

    int offsetIdx = (closestOffset.x + 1) + 3 * (closestOffset.y + 1);
    fBoxMinOffset = vec4(clamp(boxMin + vec3(0.0, 0.5, 0.5), 0.0, 1.0), float(offsetIdx) / 8.0);
    fBoxMax = vec4(clamp(boxMax + vec3(0.0, 0.5, 0.5), 0.0, 1.0), clamp(maxReactive, 0.0, 1.0));
}
