#version 410 core

in vec2 vTexCoord;
layout(location = 0) out vec4 fog;
layout(location = 1) out vec4 brightFog;

uniform sampler2D depthTexture;
uniform sampler2DArray evenRows;
uniform sampler2DArray oddRows;
uniform ivec2 grid;
uniform int bandsPerRow;
uniform mat4 invViewProjection;
uniform vec3 cameraPos;
uniform vec4 mirrorPlane;

vec4 endpoint(vec2 uv, int slice) {
    if (slice < 0) return vec4(0.0, 0.0, 0.0, 1.0);
    vec3 coord = vec3(uv, (slice / 16) * 8 + slice % 8);
    return (slice & 8) == 0 ? textureLod(evenRows, coord, 0.0)
                            : textureLod(oddRows, coord, 0.0);
}

vec4 prefix(vec2 uv, float distanceAlongRay) {
    float stepSize = float(bandsPerRow) / 8.0;
    int slice = min(64 / bandsPerRow - 1, int(log2(1.0 + distanceAlongRay * 0.25) / stepSize));
    float edge = 4.0 * exp2(float(slice) * stepSize);
    float fraction = clamp((distanceAlongRay + 4.0 - edge) / (edge * (exp2(stepSize) - 1.0)), 0.0, 1.0);
    vec4 a = endpoint(uv, slice - 1);
    vec4 b = endpoint(uv, slice);
    // Interpolate by absorbed light for thick slices. The thin limit is linear.
    if (b.a < 0.99 * a.a) {
        float through = b.a / a.a;
        fraction = (1.0 - pow(max(through, 1e-8), fraction)) / (1.0 - through);
    }
    return mix(a, b, fraction);
}

void main() {
    float depth = texelFetch(depthTexture, ivec2(gl_FragCoord.xy), 0).r;
    vec4 world = invViewProjection * vec4(vTexCoord * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec3 ray = world.xyz / world.w - cameraPos;
    float end = length(ray);
    float start = 0.0;
    float eyeSide = dot(mirrorPlane, vec4(cameraPos, 1.0));
    if (eyeSide < 0.0) {
        float slope = dot(mirrorPlane.xyz, ray / max(end, 0.001));
        if (slope <= 0.0) discard;
        start = -eyeSide / slope;
    }

    if (start >= end) discard;
    // The mirror uses only the lower-left portion of the shared allocation.
    vec2 size = vec2(grid);
    vec2 uv = clamp(vTexCoord * size, vec2(0.5), size - 0.5)
            / vec2(textureSize(evenRows, 0).xy);
    vec4 result = prefix(uv, end);
    if (start > 0.0) {
        // Remove the reflected eye-to-road segment already fogged by the main view.
        vec4 before = prefix(uv, start);
        result.rgb = max(result.rgb - before.rgb, vec3(0.0));
        result /= max(before.a, 1e-6);
    }
    vec3 scatter = result.rgb;
    float transmission = min(result.a, 1.0);

    // The blend stage adds scatter to the transmitted scene and attenuates bloom.
    fog = vec4(scatter, transmission);
    float luminance = dot(scatter, vec3(0.2126, 0.7152, 0.0722));
    brightFog = vec4(scatter * smoothstep(0.8, 1.6, luminance), transmission);
}
