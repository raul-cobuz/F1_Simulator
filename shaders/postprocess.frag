#version 410 core

in vec2 vTexCoord;

out vec4 fColor;

uniform sampler2D sceneTexture;
uniform sampler2D bloomTexture;
uniform sampler2D shaftTexture;
uniform sampler2D depthTexture;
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

// Camera reprojection: static geometry gets a correct screen velocity, moving cars do not.
vec2 screenVelocity(vec2 uv) {
    float depth = texture(depthTexture, uv).r;
    if (depth >= 0.9999) return vec2(0.0);
    vec4 w = invViewProjection * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 p = prevViewProjection * vec4(w.xyz / w.w, 1.0);
    vec2 puv = p.xy / p.w * 0.5 + 0.5;
    return clamp(uv - puv, vec2(-0.04), vec2(0.04));
}

void main() {
    vec3 scene;
    if (motionBlur > 0.001) {
        vec2 velocity = screenVelocity(vTexCoord) * motionBlur;
        scene = vec3(0.0);
        for (int i = 0; i < 6; ++i) {
            float t = float(i) / 5.0 - 0.5;
            scene += texture(sceneTexture, vTexCoord + velocity * t).rgb;
        }
        scene /= 6.0;
    } else {
        scene = texture(sceneTexture, vTexCoord).rgb;
    }

    vec3 bloom = texture(bloomTexture, vTexCoord).rgb;
    vec3 shafts = texture(shaftTexture, vTexCoord).rgb;
    vec3 hdr = scene + bloom * bloomStrength + shafts * lightShaftStrength;
    vec3 mapped = acesToneMap(hdr * exposure);
    mapped = pow(mapped, vec3(1.0 / 2.2));
    fColor = vec4(mapped, 1.0);
}
