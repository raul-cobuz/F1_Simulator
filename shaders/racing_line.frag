#version 410 core

in vec4 lineColor;
in float across;
layout(location = 0) out vec4 hdrColor;
layout(location = 1) out vec4 brightReactive;

void main() {
    float edge = 1.0 - smoothstep(0.55, 1.0, abs(across));
    float a = lineColor.a * edge;
    hdrColor = vec4(lineColor.rgb, a);
    brightReactive = vec4(0.0, 0.0, 0.0, clamp(a * 0.85, 0.0, 0.75));
}
