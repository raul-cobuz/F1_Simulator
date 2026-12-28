#version 410 core

layout(location = 0) in vec3 vPosition;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec2 vTexCoords;
layout(location = 3) in vec4 instanceRow0;
layout(location = 4) in vec4 instanceRow1;
layout(location = 5) in vec4 instanceRow2;
layout(location = 6) in vec4 instanceRow3;

uniform mat4 model;
uniform mat4 prevModel;
uniform mat4 view;
uniform vec4 reflectionPlane;
uniform mat4 projection;
uniform mat4 currUnjitteredVP;
uniform mat4 prevUnjitteredVP;
uniform mat3 normalMatrix;
uniform mat4 lightSpaceMatrix;
uniform bool useInstancing;

out vec3 fPosition;
out vec3 fNormal;
out vec2 fTexCoords;
out vec4 fFragPosLightSpace;
out vec4 fCurrClip;
out vec4 fPrevClip;

void main() {
    mat4 instanceMatrix = mat4(instanceRow0, instanceRow1, instanceRow2, instanceRow3);
    mat4 finalModel = useInstancing ? model * instanceMatrix : model;
    mat4 finalPrevModel = useInstancing ? prevModel * instanceMatrix : prevModel;
    vec4 worldPosition = finalModel * vec4(vPosition, 1.0);
    vec4 prevWorldPosition = finalPrevModel * vec4(vPosition, 1.0);
    gl_ClipDistance[0] = dot(reflectionPlane, worldPosition);
    fPosition = worldPosition.xyz;
    fNormal = useInstancing ? mat3(instanceMatrix) * vNormal : normalMatrix * vNormal;
    fTexCoords = vTexCoords;
    fFragPosLightSpace = lightSpaceMatrix * worldPosition;
    fCurrClip = currUnjitteredVP * worldPosition;
    fPrevClip = prevUnjitteredVP * prevWorldPosition;
    gl_Position = projection * view * worldPosition;
}