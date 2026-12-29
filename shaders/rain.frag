#version 410 core

layout(location = 0) out vec4 fColor;
layout(location = 1) out vec4 fBrightColor;

void main() {
    fColor = vec4(0.55, 0.66, 0.85, 0.45);
    // High reactivity suppresses temporal smearing of fast-falling rain streaks.
    fBrightColor = vec4(0.0, 0.0, 0.0, 0.85);
}
