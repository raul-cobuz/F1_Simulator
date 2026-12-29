#version 410 core

layout(location = 0) in vec3 vPosition;
layout(location = 1) in float vSize;
layout(location = 2) in float vLife;
layout(location = 3) in float vKind;

uniform mat4 viewProjection;
uniform float renderScale = 1.0;

out float fLife;
out float fKind;

void main() {
    gl_Position = viewProjection * vec4(vPosition, 1.0);
    gl_PointSize = renderScale * clamp(vSize * 320.0 / max(gl_Position.w, 0.5), 1.0, 28.0);
    fLife = vLife;
    fKind = vKind;
}
