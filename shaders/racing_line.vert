#version 410 core

layout(location = 0) in vec3 position;
layout(location = 1) in vec4 color;

uniform mat4 viewProjection;

out vec4 lineColor;
out float across;

void main() {
    gl_Position = viewProjection * vec4(position, 1.0);
    lineColor = color;
    across = (gl_VertexID % 2 == 0) ? -1.0 : 1.0;
}
