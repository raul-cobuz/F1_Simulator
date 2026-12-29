#version 410 core

uniform ivec2 activeSize;
uniform ivec2 sceneSize;
uniform ivec2 outputSize;

in vec2 vTexCoord;

out vec4 fColor;

uniform sampler2D sceneTexture;
uniform sampler2D bloomTexture;
uniform sampler2D velocityTexture;
uniform sampler2D exposureTexture;
uniform float exposure;
uniform float autoExposure;
uniform float bloomStrength;
uniform float motionBlur;

vec3 acesToneMap(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

vec2 sampleUV(vec2 uv, ivec2 size, ivec2 capacity) {
    return clamp(uv * vec2(size), vec2(0.5), vec2(size) - 0.5) / vec2(capacity);
}

vec2 sceneUV(vec2 uv) {
    return sampleUV(uv, sceneSize, textureSize(sceneTexture, 0));
}

vec2 activeUV(vec2 uv) {
    return sampleUV(uv, activeSize, textureSize(velocityTexture, 0));
}

void main() {
    ivec2 outPixel = clamp(ivec2(gl_FragCoord.xy), ivec2(0), outputSize - 1);
    bool nativeScene = sceneSize == outputSize;

    // Velocity buffer is cleared to (0, 0) on sky pixels, avoiding a redundant depth fetch.
    vec2 velocity = motionBlur > 0.001
        ? clamp(texture(velocityTexture, activeUV(vTexCoord)).rg, vec2(-0.045), vec2(0.045)) * motionBlur
        : vec2(0.0);
    float blurPx = length(velocity * vec2(sceneSize));

    vec3 scene;
    if (blurPx < 0.75) {
        scene = nativeScene
            ? texelFetch(sceneTexture, outPixel, 0).rgb
            : texture(sceneTexture, sceneUV(vTexCoord)).rgb;
    } else {
        int taps = blurPx < 2.5 ? 3 : (blurPx < 6.0 ? 5 : 8);
        scene = vec3(0.0);
        float invSpan = 1.0 / float(taps - 1);
        for (int i = 0; i < taps; ++i) {
            float t = float(i) * invSpan - 0.5;
            scene += texture(sceneTexture, sceneUV(vTexCoord + velocity * t)).rgb;
        }
        scene /= float(taps);
    }

    vec3 hdr = scene;
    if (bloomStrength > 0.0001) {
        hdr += texture(bloomTexture, sampleUV(vTexCoord, (activeSize + 1) / 2, textureSize(bloomTexture, 0))).rgb * bloomStrength;
    }
    float effectiveExposure = exposure * (autoExposure > 0.5 ? texelFetch(exposureTexture, ivec2(0), 0).r : 1.0);
    vec3 mapped = pow(acesToneMap(hdr * effectiveExposure), vec3(1.0 / 2.2));
    fColor = vec4(mapped, 1.0);
}
