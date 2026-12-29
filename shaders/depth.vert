#version 410 core

layout(location = 0) in vec3 vPosition;
layout(location = 3) in vec4 instanceRow0;
layout(location = 4) in vec4 instanceRow1;
layout(location = 5) in vec4 instanceRow2;
layout(location = 6) in vec4 instanceRow3;

uniform vec3 decodeOrigin;
uniform vec3 decodeExtent = vec3(1.0);
uniform mat4 model;
uniform mat4 lightSpaceMatrix;
uniform bool useInstancing;

void main() {
    vec4 localPosition = vec4(decodeOrigin + vPosition * decodeExtent, 1.0);
    mat4 instanceMatrix = mat4(instanceRow0, instanceRow1, instanceRow2, instanceRow3);
    mat4 finalModel = useInstancing ? model * instanceMatrix : model;
    gl_Position = lightSpaceMatrix * finalModel * localPosition;
}