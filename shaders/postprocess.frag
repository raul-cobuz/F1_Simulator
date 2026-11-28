#version 410 core

in vec2 vTexCoord;

out vec4 fColor;

uniform sampler2D sceneTexture;
uniform sampler2D bloomTexture;
uniform float exposure;
uniform float bloomStrength;

vec3 acesToneMap(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
    vec3 scene = texture(sceneTexture, vTexCoord).rgb;
    vec3 bloom = texture(bloomTexture, vTexCoord).rgb;
    vec3 hdr = scene + bloom * bloomStrength;
    vec3 mapped = acesToneMap(hdr * exposure);
    mapped = pow(mapped, vec3(1.0 / 2.2));
    fColor = vec4(mapped, 1.0);
}