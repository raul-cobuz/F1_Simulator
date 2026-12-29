#version 410 core

layout(location = 0) in vec3 vPosition;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec2 vTexCoords;
layout(location = 3) in vec4 instanceRow0;
layout(location = 4) in vec4 instanceRow1;
layout(location = 5) in vec4 instanceRow2;
layout(location = 6) in vec4 instanceRow3;

uniform vec3 decodeOrigin;
uniform vec3 decodeExtent = vec3(1.0);
uniform mat4 model[4];
uniform mat4 prevModel[4];
uniform mat4 view;
uniform vec4 reflectionPlane;
uniform mat4 projection;
uniform mat4 currUnjitteredVP;
uniform mat4 prevUnjitteredVP;
uniform mat3 normalMatrix[4];
uniform mat4 lightSpaceMatrix;
uniform bool useInstancing;
#ifdef LOD_FADE
uniform float lodFade;
flat out float fLodFade;
#endif

out vec3 fPosition;
out vec3 fNormal;
out vec2 fTexCoords;
out vec4 fFragPosLightSpace;
out vec4 fCurrClip;
out vec4 fPrevClip;

invariant gl_Position;

out vec3 wheelLocal;
flat out int instanceSlot;

void main() {
    vec4 localPosition = vec4(decodeOrigin + vPosition * decodeExtent, 1.0);
    mat4 instanceMatrix = mat4(instanceRow0, instanceRow1, instanceRow2, instanceRow3);
#ifdef LOD_FADE
    fLodFade = useInstancing ? instanceMatrix[0][3] : lodFade;
    instanceMatrix[0][3] = 0.0;
#endif
    // Forest batches use the instance VBO. Small rigid groups use uniform arrays.
    int slot = useInstancing ? 0 : gl_InstanceID;
    wheelLocal = localPosition.xyz;
    instanceSlot = slot;
    mat4 finalModel = useInstancing ? model[0] * instanceMatrix : model[slot];
    mat4 finalPrevModel = useInstancing ? prevModel[0] * instanceMatrix : prevModel[slot];
    vec4 worldPosition = finalModel * localPosition;
    vec4 prevWorldPosition = finalPrevModel * localPosition;
    gl_ClipDistance[0] = dot(reflectionPlane, worldPosition);
    fPosition = worldPosition.xyz;
    fNormal = useInstancing ? mat3(instanceMatrix) * vNormal : normalMatrix[slot] * vNormal;
    fTexCoords = vTexCoords;
    fFragPosLightSpace = lightSpaceMatrix * worldPosition;
    fCurrClip = currUnjitteredVP * worldPosition;
    fPrevClip = prevUnjitteredVP * prevWorldPosition;
    gl_Position = projection * view * worldPosition;
}