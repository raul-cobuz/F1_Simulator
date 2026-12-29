#version 410 core

uniform mat4 viewProjection;
uniform vec3 boxMin;
uniform vec3 boxMax;

// A closed box in one triangle strip. The bits select x, y and z corners.
const int corners[14] = int[](0, 1, 2, 3, 7, 1, 5, 0, 4, 2, 6, 7, 4, 5);

void main() {
    int i = corners[gl_VertexID];
    vec3 side = vec3(i & 1, (i >> 1) & 1, (i >> 2) & 1);
    gl_Position = viewProjection * vec4(mix(boxMin, boxMax, side), 1.0);
    // Keep the entire proxy even when the road clips the reflected geometry.
    gl_ClipDistance[0] = 1.0;
}
