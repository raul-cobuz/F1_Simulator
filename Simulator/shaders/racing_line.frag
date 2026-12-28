#version 410 core

in vec4 lineColor;
in float across;
layout(location = 0) out vec4 hdrColor;

void main() {
    float edge = 1.0 - smoothstep(0.55, 1.0, abs(across));
    hdrColor = vec4(lineColor.rgb, lineColor.a * edge);
}
