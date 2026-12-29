#version 410 core

uniform ivec2 activeSize;

uniform sampler2D depthTexture;
uniform mat4 invProjection;
uniform float focalPixels;
out vec2 occlusionDepth;

vec3 positionAt(ivec2 pixel, ivec2 size) {
    vec2 uv = (vec2(pixel) + 0.5) / vec2(size);
    float depth = texelFetch(depthTexture, pixel, 0).r;
    vec4 p = invProjection * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    return p.xyz / p.w;
}

// Prefer the neighbour on the same surface at silhouettes.
vec3 axisDelta(ivec2 p, ivec2 axis, ivec2 size, vec3 center) {
    vec3 a = center - positionAt(max(p - axis, ivec2(0)), size);
    vec3 b = positionAt(min(p + axis, size - 1), size) - center;
    return abs(a.z) < abs(b.z) ? a : b;
}

void main() {
    ivec2 size = activeSize;
    ivec2 p = ivec2(gl_FragCoord.xy) * 2;
    vec3 center = positionAt(p, size);
    float depth = -center.z;
    occlusionDepth = vec2(0.0, depth);
    if (depth >= 80.0) return;

    vec3 dx = axisDelta(p, ivec2(1, 0), size, center);
    vec3 dy = axisDelta(p, ivec2(0, 1), size, center);
    vec3 n = cross(dx, dy);
    if (dot(n, n) < 1e-20) return;
    n = normalize(n);

    // Rotate a spiral per pixel, keeping the sampling radius in scene metres.
    const float radius = 0.85;
    float pixels = min(96.0, radius * focalPixels / depth);
    float angle = 6.2831853 * fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(0.06711, 0.00584))));
    vec2 direction = vec2(cos(angle), sin(angle));
    const mat2 rotation = mat2(-0.73737, 0.67549, -0.67549, -0.73737);
    const int count = 20;
    float sum = 0.0;
    for (int i = 0; i < count; ++i) {
        float t = (float(i) + 0.5) / float(count);
        ivec2 q = p + ivec2(round(direction * (1.0 + pixels * t * t)));
        direction = rotation * direction;
        if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, size))) continue;
        vec3 delta = positionAt(q, size) - center;
        float d2 = dot(delta, delta);
        float horizon = (dot(n, delta) - 0.006) * inversesqrt(max(d2, 1e-8));
        sum += max(horizon - 0.04, 0.0) * max(1.0 - d2 / (radius * radius), 0.0);
    }
    occlusionDepth.x = (3.5 / float(count)) * sum * (1.0 - smoothstep(45.0, 80.0, depth));
}
