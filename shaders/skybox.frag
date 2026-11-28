#version 410 core

in vec3 vDirection;

layout(location = 0) out vec4 fColor;
layout(location = 1) out vec4 fBrightColor;

uniform samplerCube skybox;

void main() {
    fColor = texture(skybox, normalize(vDirection));
    fBrightColor = vec4(0.0);
}
