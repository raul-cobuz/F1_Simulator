#version 410 core

uniform ivec2 activeSize;
uniform ivec2 outputSize;
uniform vec2 jitterOffset; // Current frame sub-pixel jitter in render-pixel units [-0.5, 0.5].
uniform float historyValid;
uniform float scaleChanged;
uniform vec2 depthParams;  // (projection[3][2], projection[2][2])

uniform sampler2D currentTexture;    // Render-res HDR color (GL_LINEAR)
#ifndef TAAU_DIRECT
uniform sampler2D prepBoxMinTexture; // Render-res GL_RGBA8: YCoCg boxMin + closest depth offset idx
uniform sampler2D prepBoxMaxTexture; // Render-res GL_RGBA8: YCoCg boxMax + dilated reactive mask
#else
uniform sampler2D reactiveTexture;   // hdrBrightTex: .a holds translucent/particle reactivity
#endif
uniform sampler2D depthTexture;      // Render-res hardware depth (GL_NEAREST)
uniform sampler2D velocityTexture;   // Render-res RG16F velocity (GL_NEAREST)
uniform sampler2D historyTexture;    // Native-res HDR color + age in .a (GL_LINEAR)
uniform sampler2D prevDepthTexture;  // Native-res R16F linear depth history (GL_NEAREST)
uniform mat4 invUnjitteredVP;
uniform mat4 prevUnjitteredVP;

in vec2 vTexCoord;

layout(location = 0) out vec4 fColor;
layout(location = 1) out float fDepth;

float luminance(vec3 c) {
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec3 tonemap(vec3 c) {
    return c / (1.0 + max(luminance(c), 0.0));
}

vec3 untonemap(vec3 c) {
    return c / max(1.0 - max(luminance(c), 0.0), 1e-4);
}

vec3 rgbToYCoCg(vec3 c) {
    float y  =  0.25 * c.r + 0.5 * c.g + 0.25 * c.b;
    float co =  0.5  * c.r             - 0.5  * c.b;
    float cg = -0.25 * c.r + 0.5 * c.g - 0.25 * c.b;
    return vec3(y, co, cg);
}

vec3 ycocgToRgb(vec3 c) {
    float tmp = c.x - c.z;
    return vec3(tmp + c.y, c.x + c.z, tmp - c.y);
}

float linearizeDepth(float depth) {
    if (depth >= 0.9999) return 2000.0;
    float ndc = depth * 2.0 - 1.0;
    return clamp(depthParams.x / (ndc + depthParams.y), 0.01, 2000.0);
}

// 5-tap Catmull-Rom bicubic history filter (preserves native sub-pixel sharpness).
vec4 sampleHistoryCatmullRom(vec2 uv, vec2 texSize) {
    vec2 samplePos = uv * texSize;
    vec2 texPos1 = floor(samplePos - 0.5) + 0.5;
    vec2 f = samplePos - texPos1;

    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);

    vec2 w12 = w1 + w2;
    vec2 offset12 = w2 / max(w12, vec2(1e-5));

    vec2 invSize = 1.0 / texSize;
    vec2 lo = 0.5 * invSize;
    vec2 hi = 1.0 - lo;

    vec2 tc0  = clamp((texPos1 - 1.0) * invSize, lo, hi);
    vec2 tc3  = clamp((texPos1 + 2.0) * invSize, lo, hi);
    vec2 tc12 = clamp((texPos1 + offset12) * invSize, lo, hi);

    vec4 centerTap = texture(historyTexture, vec2(tc12.x, tc12.y));
    vec3 result = vec3(0.0);
    result += texture(historyTexture, vec2(tc12.x, tc0.y)).rgb  * (w12.x * w0.y);
    result += texture(historyTexture, vec2(tc0.x,  tc12.y)).rgb * (w0.x  * w12.y);
    result += centerTap.rgb                                     * (w12.x * w12.y);
    result += texture(historyTexture, vec2(tc3.x,  tc12.y)).rgb * (w3.x  * w12.y);
    result += texture(historyTexture, vec2(tc12.x, tc3.y)).rgb  * (w12.x * w3.y);

    float weightSum = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return vec4(max(result / max(weightSum, 1e-5), vec3(0.0)), clamp(centerTap.a, 0.0, 1.0));
}

// Clip history toward the neighborhood center along the ray to prevent hue shifts and corner stalling.
vec3 clipAABB(vec3 boxMin, vec3 boxMax, vec3 center, vec3 history) {
    vec3 clamped = clamp(history, boxMin, boxMax);
    if (all(lessThanEqual(abs(history - clamped), vec3(1e-6)))) return history;

    vec3 dir = history - center;
    vec3 tMin = (boxMin - center) / dir;
    vec3 tMax = (boxMax - center) / dir;
    float t = 1.0;
    if (abs(dir.x) > 1e-6) t = min(t, max(0.0, dir.x > 0.0 ? tMax.x : tMin.x));
    if (abs(dir.y) > 1e-6) t = min(t, max(0.0, dir.y > 0.0 ? tMax.y : tMin.y));
    if (abs(dir.z) > 1e-6) t = min(t, max(0.0, dir.z > 0.0 ? tMax.z : tMin.z));
    return center + dir * clamp(t, 0.0, 1.0);
}

void main() {
    ivec2 outPixel = ivec2(gl_FragCoord.xy);
    vec2 outSizeF = vec2(outputSize);
    vec2 outUV = (vec2(outPixel) + 0.5) / outSizeF;
    vec2 renderPos = outUV * vec2(activeSize);
    ivec2 centerPx = clamp(ivec2(floor(renderPos)), ivec2(0), activeSize - 1);

    // 1-fetch jitter-aware sub-pixel sample from current HDR buffer.
    vec2 unjitteredPos = renderPos - jitterOffset;
    vec2 clampedPos = clamp(unjitteredPos, vec2(0.5), vec2(activeSize) - 0.5);
    vec3 currentRGB = max(texture(currentTexture, clampedPos / vec2(textureSize(currentTexture, 0))).rgb, vec3(0.0));
    vec3 currentTM = tonemap(currentRGB);
    vec3 currentY = rgbToYCoCg(currentTM);

    vec2 fracDist = fract(unjitteredPos) - 0.5;
    float minDist2 = dot(fracDist, fracDist);

#ifdef TAAU_DIRECT
    // Single-pass path used near native resolution (>82% scale) to avoid extra MRT bandwidth.
    vec3 m1 = vec3(0.0), m2 = vec3(0.0);
    vec3 min3 = vec3(1e6), max3 = vec3(-1e6);
    vec3 min5 = vec3(1e6), max5 = vec3(-1e6);
    float closestDepth = 1.0;
    ivec2 closestPx = centerPx;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            ivec2 q = clamp(centerPx + ivec2(dx, dy), ivec2(0), activeSize - 1);
            vec3 cY = rgbToYCoCg(tonemap(max(texelFetch(currentTexture, q, 0).rgb, vec3(0.0))));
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
                    closestPx = q;
                }
            }
        }
    }
#else
    // Pre-pass path used at <=82% scale: decode pre-computed closest-depth offset and YCoCg bounds.
    vec4 prepMin = texelFetch(prepBoxMinTexture, centerPx, 0);
    int offsetIdx = int(floor(prepMin.a * 8.0 + 0.5));
    ivec2 closestOffset = ivec2(offsetIdx % 3 - 1, offsetIdx / 3 - 1);
    ivec2 closestPx = clamp(centerPx + closestOffset, ivec2(0), activeSize - 1);
    float closestDepth = texelFetch(depthTexture, closestPx, 0).r;
#endif
    float currLinDepth = linearizeDepth(closestDepth);

    if (historyValid < 0.5) {
        fColor = vec4(currentRGB, 0.0);
        fDepth = currLinDepth;
        return;
    }

#ifndef TAAU_DIRECT
    vec4 prepMax = texelFetch(prepBoxMaxTexture, centerPx, 0);
#endif

    vec4 worldH = invUnjitteredVP * vec4(outUV * 2.0 - 1.0, closestDepth * 2.0 - 1.0, 1.0);
    vec4 prevCamClip = prevUnjitteredVP * vec4(worldH.xyz / max(worldH.w, 1e-6), 1.0);
    vec2 prevCamUV = (prevCamClip.xy / max(prevCamClip.w, 1e-6)) * 0.5 + 0.5;
    vec2 camVelocity = outUV - prevCamUV;

    vec2 velocity = closestDepth >= 0.9999
        ? camVelocity
        : texelFetch(velocityTexture, closestPx, 0).rg;
    vec2 prevUV = outUV - velocity;

    bool inBounds = prevUV.x > 0.0 && prevUV.x < 1.0 && prevUV.y > 0.0 && prevUV.y < 1.0;
    if (!inBounds) {
        fColor = vec4(currentRGB, 0.0);
        fDepth = currLinDepth;
        return;
    }

    // Depth-based disocclusion detection using hardware 2x2 textureGather.
    vec4 prevDepths = textureGather(prevDepthTexture, clamp(prevUV, 0.5 / outSizeF, 1.0 - 0.5 / outSizeF), 0);
    float prevDepthMin = min(min(prevDepths.x, prevDepths.y), min(prevDepths.z, prevDepths.w));
    float prevDepthMax = max(max(prevDepths.x, prevDepths.y), max(prevDepths.z, prevDepths.w));

    float objMotionPx = length((velocity - camVelocity) * outSizeF);
    bool isMovingObject = objMotionPx > 1.5 && closestDepth < 0.9999;
    float expectedPrevDepth = isMovingObject ? currLinDepth : max(prevCamClip.w, 0.01);

    float disocclusion = 0.0;
    bool currIsSky = closestDepth >= 0.9999;
    bool prevIsSky = prevDepthMin >= 1500.0;
    if (currIsSky != prevIsSky) {
        disocclusion = 1.0;
    } else if (!currIsSky) {
        float depthDist = 0.0;
        if (expectedPrevDepth < prevDepthMin) depthDist = prevDepthMin - expectedPrevDepth;
        else if (expectedPrevDepth > prevDepthMax) depthDist = expectedPrevDepth - prevDepthMax;
        float relErr = depthDist / max(expectedPrevDepth, 0.25);
        float loTol = isMovingObject ? 0.10 : 0.04;
        float hiTol = isMovingObject ? 0.24 : 0.12;
        disocclusion = smoothstep(loTol, hiTol, relErr);
    }

    vec4 historySample = sampleHistoryCatmullRom(prevUV, outSizeF);
    vec3 historyRGB = historySample.rgb;
    float prevAge = historySample.a;
    vec3 historyTM = tonemap(historyRGB);
    vec3 historyY = rgbToYCoCg(historyTM);

    float velocityPx = length(velocity * outSizeF);
    float motionFactor = clamp(velocityPx / 16.0, 0.0, 1.0);
#ifdef TAAU_DIRECT
    vec3 mu = m1 / 9.0;
    vec3 sigma = sqrt(max(m2 / 9.0 - mu * mu, vec3(0.0)));
    // Sample bilinearly from hdrBrightTex.a + center texel for 1-fetch reactive coverage.
    float reactive = clamp(max(texelFetch(reactiveTexture, centerPx, 0).a,
                               texture(reactiveTexture, clampedPos / vec2(textureSize(reactiveTexture, 0))).a),
                           0.0, 1.0);
    float gamma = mix(1.22, 0.85, max(max(motionFactor, disocclusion), reactive));
    vec3 boxMin = max(0.5 * (min3 + min5), mu - gamma * sigma);
    vec3 boxMax = min(0.5 * (max3 + max5), mu + gamma * sigma);
#else
    float reactive = clamp(prepMax.a, 0.0, 1.0);
    vec3 boxMin = prepMin.rgb - vec3(0.0, 0.5, 0.5);
    vec3 boxMax = prepMax.rgb - vec3(0.0, 0.5, 0.5);
    float boxTighten = 0.35 * max(disocclusion, reactive);
    boxMin = mix(boxMin, currentY, boxTighten);
    boxMax = mix(boxMax, currentY, boxTighten);
#endif
    boxMin = min(boxMin, currentY);
    boxMax = max(boxMax, currentY);

    vec3 clippedHistoryY = clipAABB(boxMin, boxMax, currentY, historyY);
    vec3 clippedHistoryTM = max(ycocgToRgb(clippedHistoryY), vec3(0.0));

    float renderScale = float(activeSize.x) / max(outSizeF.x, 1.0);
    float maxSamples = clamp(8.0 / max(renderScale * renderScale, 0.25), 8.0, 24.0);
    float reject = max(disocclusion, reactive * 0.85);
    float effectiveAge = prevAge * (1.0 - reject);

    float baseAlpha = 1.0 / (1.0 + effectiveAge * maxSamples);
    float minAlpha = mix(0.055, 0.095, clamp(renderScale, 0.5, 1.0));
    float sampleProximity = exp(-2.8 * minDist2);
    float alpha = max(baseAlpha, minAlpha * mix(0.75, 1.30, sampleProximity));
    alpha = max(alpha, mix(0.0, 0.22, motionFactor));
    if (scaleChanged > 0.5) alpha = max(alpha, 0.14);
    alpha = max(alpha, reactive * 0.90);
    alpha = mix(alpha, 1.0, disocclusion);
    alpha = clamp(alpha, 0.04, 1.0);

    vec3 blendedTM = mix(clippedHistoryTM, currentTM, alpha);
    vec3 outColor = max(untonemap(blendedTM), vec3(0.0));
    float outAge = min(effectiveAge + 1.0 / maxSamples, 1.0);

    fColor = vec4(outColor, outAge);
    fDepth = currLinDepth;
}
