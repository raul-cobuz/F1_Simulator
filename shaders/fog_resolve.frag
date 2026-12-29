#version 410 core

in vec2 vTexCoord;
layout(location = 0) out vec4 fog;

uniform sampler2D depthTexture;
uniform sampler2DArray evenRows;
uniform sampler2DArray oddRows;
uniform ivec2 grid;
uniform vec2 invAtlasSize;
uniform int bandsPerRow;
uniform mat4 invViewProjection;
uniform vec4 projUnproject;
uniform vec2 depthParams;
uniform vec3 cameraPos;
uniform vec4 mirrorPlane;

vec4 endpoint(vec2 uv, int slice) {
    if (slice < 0) return vec4(0.0, 0.0, 0.0, 1.0);
    vec3 coord = vec3(uv, float((slice >> 4) * 8 + (slice & 7)));
    return (slice & 8) == 0 ? textureLod(evenRows, coord, 0.0)
                            : textureLod(oddRows, coord, 0.0);
}

vec4 prefix(vec2 uv, float distanceAlongRay, float invStepSize, int maxSlice) {
    float s = log2(1.0 + distanceAlongRay * 0.25) * invStepSize;
    int slice = min(maxSlice, int(s));
    float fraction = clamp(s - float(slice), 0.0, 1.0);
    vec4 a = endpoint(uv, slice - 1);
    vec4 b = endpoint(uv, slice);
    return mix(a, b, fraction);
}

void main() {
    float depth = texelFetch(depthTexture, ivec2(gl_FragCoord.xy), 0).r;
    float eyeSide = dot(mirrorPlane, vec4(cameraPos, 1.0));
    float end;
    float start = 0.0;
    if (eyeSide < 0.0) {
        vec4 world = invViewProjection * vec4(vTexCoord * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
        vec3 ray = world.xyz / world.w - cameraPos;
        end = length(ray);
        float slope = dot(mirrorPlane.xyz, ray / max(end, 0.001));
        if (slope <= 0.0) discard;
        start = -eyeSide / slope;
        if (start >= end) discard;
    } else {
        vec2 ndc = vTexCoord * 2.0 - 1.0;
        float linearZ = depthParams.x / (depth * 2.0 - 1.0 + depthParams.y);
        vec2 viewXY = ndc * projUnproject.xy + projUnproject.zw;
        end = linearZ * sqrt(dot(viewXY, viewXY) + 1.0);
    }

    // The mirror uses only the lower-left portion of the shared allocation.
    vec2 size = vec2(grid);
    vec2 uv = clamp(vTexCoord * size, vec2(0.5), size - 0.5) * invAtlasSize;
    float invStepSize = 8.0 / float(bandsPerRow);
    int maxSlice = 64 / bandsPerRow - 1;
    vec4 result = prefix(uv, end, invStepSize, maxSlice);
    if (start > 0.0) {
        // Remove the reflected eye-to-road segment already fogged by the main view.
        vec4 before = prefix(uv, start, invStepSize, maxSlice);
        result.rgb = max(result.rgb - before.rgb, vec3(0.0));
        result /= max(before.a, 1e-6);
    }
    vec3 scatter = result.rgb;
    float transmission = min(result.a, 1.0);

    // The blend stage adds scatter to the transmitted scene while preserving HDR alpha.
    fog = vec4(scatter, transmission);
}
