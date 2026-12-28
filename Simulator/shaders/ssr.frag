#version 410 core

in vec2 vTexCoord;
out vec4 fColor;

uniform sampler2D sceneTexture;
uniform sampler2D depthTexture;
uniform mat4 viewProjection;
uniform mat4 invViewProjection;
uniform mat4 view;
uniform vec3 cameraPos;
uniform vec3 skyColor;
uniform float wetness;

// shortcut: depth-derived normals + fixed step count; upgrade to a G-buffer normal and
// hierarchical (Hi-Z) tracing if reflections smear on thin geometry.
void main() {
    vec4 source = texture(sceneTexture, vTexCoord);
    vec3 scene = source.rgb;
    float ssrWeight = clamp(2.0 - source.a, 0.0, 1.0);
    if (ssrWeight <= 0.001 || wetness <= 0.001) { fColor = vec4(scene, 1.0); return; }

    float depth = texture(depthTexture, vTexCoord).r;
    if (depth >= 0.9999) { fColor = vec4(scene, 1.0); return; }

    vec4 worldH = invViewProjection * vec4(vTexCoord * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec3 world = worldH.xyz / worldH.w;
    vec3 V = normalize(world - cameraPos);

    vec3 N = normalize(cross(dFdx(world), dFdy(world)));
    if (dot(N, -V) < 0.0) N = -N;

    vec3 R = reflect(V, N);
    float ndv = clamp(dot(-V, N), 0.0, 1.0);
    float fresnel = 0.04 + 0.96 * pow(1.0 - ndv, 5.0);

    vec3 ray = world + N * 0.03;
    float stepLen = 0.4;
    vec3 hit = vec3(0.0);
    float hitMask = 0.0;
    for (int i = 0; i < 40; ++i) {
        ray += R * stepLen;
        vec4 clip = viewProjection * vec4(ray, 1.0);
        if (clip.w <= 0.0) break;
        vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
        if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) break;

        float sceneDepth = texture(depthTexture, uv).r;
        if (sceneDepth < 0.9999) {
            vec4 sw = invViewProjection * vec4(uv * 2.0 - 1.0, sceneDepth * 2.0 - 1.0, 1.0);
            float sceneZ = (view * vec4(sw.xyz / sw.w, 1.0)).z;
            float rayZ = (view * vec4(ray, 1.0)).z;
            float diff = sceneZ - rayZ;
            if (diff > -0.05 && diff < stepLen * 1.5 + 0.3) {
                vec2 edge = smoothstep(vec2(0.0), vec2(0.06), uv) * smoothstep(vec2(0.0), vec2(0.06), 1.0 - uv);
                hit = texture(sceneTexture, uv).rgb;
                hitMask = edge.x * edge.y;
                break;
            }
        }
        stepLen *= 1.15;
    }

    // Sky fallback: geometry traces miss open sky, so add the horizon colour at grazing angles.
    vec3 reflection = hit * hitMask + skyColor * (1.0 - hitMask) * 0.5;
    fColor = vec4(scene + reflection * fresnel * wetness * ssrWeight * 0.85, 1.0);
}
