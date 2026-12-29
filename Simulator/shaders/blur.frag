#version 410 core

uniform ivec2 activeSize;

in vec2 vTexCoord;

out vec4 fColor;

uniform sampler2D image;
uniform bool horizontal;

void main() {
    // Sigma ~1.1 half-resolution pixels approximates two full-size blurs.
    float weights[4] = float[](0.36304, 0.24015, 0.06952, 0.00881);
    vec2 size = vec2(horizontal ? activeSize : (activeSize + 1) / 2);
    vec2 texel = 1.0 / vec2(textureSize(image, 0));
    vec2 uv = vTexCoord * size * texel;
    vec2 upper = (size - 0.5) * texel;
    // Horizontal input is full size. Linear filtering averages a 2x2 footprint.
    vec2 direction = horizontal ? vec2(2.0 * texel.x, 0.0) : vec2(0.0, texel.y);

    vec3 result = texture(image, min(uv, upper)).rgb * weights[0];
    for (int i = 1; i < 4; ++i) {
        result += texture(image, min(uv + direction * float(i), upper)).rgb * weights[i];
        result += texture(image, min(uv - direction * float(i), upper)).rgb * weights[i];
    }
    fColor = vec4(result, 1.0);
}
