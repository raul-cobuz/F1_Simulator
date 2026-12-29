#version 410 core

uniform ivec2 activeSize;

// Half-resolution reflected light, with positive view depth for the resolve.
out vec4 trace;
uniform sampler2D sceneTexture;
uniform sampler2D depthTexture;
uniform mat4 projection;
uniform vec3 skyColor;

vec2 sampleUV(vec2 uv) {
    return clamp(uv * vec2(activeSize), vec2(0.5), vec2(activeSize) - 0.5)
           / vec2(textureSize(depthTexture, 0));
}

float viewDepth(float z) {
    return projection[3][2] / (2.0 * z - 1.0 + projection[2][2]);
}

// Use the neighbour on the same side of a silhouette. Clamp-to-edge sampling
// also handles the last, partial 2x2 block on odd-sized render targets.
vec3 tangentAt(vec2 uv, vec2 offset, vec2 slope, vec2 delta, float depth) {
    float a = viewDepth(textureLod(depthTexture, sampleUV(uv - offset), 0.0).r);
    float b = viewDepth(textureLod(depthTexture, sampleUV(uv + offset), 0.0).r);
    bool forward = abs(b - depth) <= abs(a - depth);
    float dz = forward ? b - depth : depth - a;
    return vec3(slope, -1.0) * dz + vec3(delta * (forward ? b : a), 0.0);
}

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy) * 2;
    float z = texelFetch(depthTexture, pixel, 0).r;
    float weight = clamp(2.0 - texelFetch(sceneTexture, pixel, 0).a, 0.0, 1.0);
    trace = vec4(0.0);
    if (z >= 0.9999 || weight < 0.01) return;

    vec2 texel = 1.0 / vec2(activeSize);
    vec2 uv = (vec2(pixel) + 0.5) * texel;
    vec2 focal = vec2(projection[0][0], projection[1][1]);
    vec2 slope = (uv * 2.0 - 1.0 + projection[2].xy) / focal;
    vec2 delta = 2.0 * texel / focal;
    float depth = viewDepth(z);
    vec3 dx = tangentAt(uv, vec2(texel.x, 0), slope, vec2(delta.x, 0), depth);
    vec3 dy = tangentAt(uv, vec2(0, texel.y), slope, vec2(0, delta.y), depth);
    vec3 N = normalize(cross(dx, dy));
    vec3 V = normalize(vec3(slope, -1.0));
    if (dot(N, V) > 0.0) N = -N;
    vec3 R = reflect(V, N);
    float fresnel = 0.04 + 0.96 * pow(clamp(1.0 + dot(V, N), 0.0, 1.0), 5.0);
    vec3 sky = skyColor * 0.5;
    trace = vec4(sky * fresnel, depth);
    if (weight * fresnel < 0.015) return;

    // In perspective projection clip.w is positive view depth. Advance the
    // projected ray directly to avoid two matrix transforms per step.
    vec3 origin = vec3(slope, -1.0) * depth + N * 0.03;
    vec3 ray = vec3(origin.xy * focal + projection[2].xy * origin.z, -origin.z);
    vec3 direction = vec3(R.xy * focal + projection[2].xy * R.z, -R.z);
    float stride = clamp(0.012 * depth, 0.35, 1.2);
    for (int i = 0; i < 24; ++i) {
        ray += direction * stride;
        if (ray.z <= 0.0 || any(greaterThanEqual(abs(ray.xy), vec2(ray.z)))) break;
        vec2 hitUV = 0.5 + 0.5 * ray.xy / ray.z;
        float hitZ = textureLod(depthTexture, sampleUV(hitUV), 0.0).r;
        float gap = viewDepth(hitZ) - ray.z;
        if (hitZ < 0.9999 && gap <= 0.05 && gap > -min(2.0, stride * 1.5 + 0.3)) {
            vec2 edge = smoothstep(vec2(0.0), vec2(0.06), min(hitUV, 1.0 - hitUV));
            vec3 hit = textureLod(sceneTexture, sampleUV(hitUV), 0.0).rgb;
            trace.rgb = mix(sky, hit, edge.x * edge.y) * fresnel;
            break;
        }
        // Grow across open space, taking shorter steps near an intersection.
        stride = min(stride * 1.22, clamp(gap * 0.5, 0.35, 12.0));
    }
}
