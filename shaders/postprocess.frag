#version 410 core

in vec2 vTexCoord;

out vec4 fColor;

uniform sampler2D sceneTexture;
uniform sampler2D bloomTexture;
uniform sampler2D shaftTexture;
uniform sampler2D depthTexture;
uniform sampler2D velocityTexture;
uniform mat4 invViewProjection;
uniform mat4 prevViewProjection;
uniform float exposure;
uniform float bloomStrength;
uniform float motionBlur;
uniform float lightShaftStrength;

vec3 acesToneMap(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

// Per-object + camera screen-space velocity from the RG16F velocity buffer.
vec2 screenVelocity(vec2 uv) {
    float depth = texture(depthTexture, uv).r;
    if (depth >= 0.9999) return vec2(0.0);
    return clamp(texture(velocityTexture, uv).rg, vec2(-0.045), vec2(0.045));
}

void main() {
    vec3 scene;
    if (motionBlur > 0.001) {
        vec2 velocity = screenVelocity(vTexCoord) * motionBlur;
        if (dot(velocity, velocity) > 1e-7) {
            scene = vec3(0.0);
            const int SAMPLES = 8;
            for (int i = 0; i < SAMPLES; ++i) {
                float t = float(i) / float(SAMPLES - 1) - 0.5;
                scene += texture(sceneTexture, clamp(vTexCoord + velocity * t, vec2(0.001), vec2(0.999))).rgb;
            }
            scene /= float(SAMPLES);
        } else {
            scene = texture(sceneTexture, vTexCoord).rgb;
        }
    } else {
        scene = texture(sceneTexture, vTexCoord).rgb;
    }

    vec3 hdr = scene;
    if (bloomStrength > 0.0001) hdr += texture(bloomTexture, vTexCoord).rgb * bloomStrength;
    if (lightShaftStrength > 0.0001) hdr += texture(shaftTexture, vTexCoord).rgb * lightShaftStrength;
    vec3 mapped = acesToneMap(hdr * exposure);
    mapped = pow(mapped, vec3(1.0 / 2.2));
    fColor = vec4(mapped, 1.0);
}
