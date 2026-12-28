#version 410 core

in vec2 vTexCoord;

out vec4 fColor;

uniform sampler2D image;
uniform bool horizontal;

void main() {
    float weights[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);
    vec2 texel = 1.0 / vec2(textureSize(image, 0));
    vec2 direction = horizontal ? vec2(texel.x, 0.0) : vec2(0.0, texel.y);

    vec3 result = texture(image, vTexCoord).rgb * weights[0];
    for (int i = 1; i < 5; ++i) {
        result += texture(image, vTexCoord + direction * float(i)).rgb * weights[i];
        result += texture(image, vTexCoord - direction * float(i)).rgb * weights[i];
    }
    fColor = vec4(result, 1.0);
}