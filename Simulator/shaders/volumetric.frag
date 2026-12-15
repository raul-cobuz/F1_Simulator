#version 410 core

in vec2 vTexCoord;
out vec4 fColor;

uniform sampler2D depthTexture;
uniform sampler2D shadowMap;
uniform mat4 invViewProjection;
uniform mat4 lightSpaceMatrix;
uniform vec3 cameraPos;
uniform vec3 lightColor;
uniform float density;

// shortcut: 12 shadow-map taps at half resolution, directional light only (floodlights cast
// no shadows). Upgrade to a jittered 3D light-volume raymarch if banding or point shafts matter.
void main() {
    float depth = texture(depthTexture, vTexCoord).r;
    if (depth >= 0.9999) { fColor = vec4(0.0, 0.0, 0.0, 1.0); return; }

    vec4 worldH = invViewProjection * vec4(vTexCoord * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec3 world = worldH.xyz / worldH.w;
    vec3 ray = world - cameraPos;
    float dist = length(ray);
    vec3 dir = ray / max(dist, 0.001);
    float stepLen = min(dist, 120.0) / 12.0;

    float lit = 0.0;
    for (int i = 1; i <= 12; ++i) {
        vec3 p = cameraPos + dir * (stepLen * float(i));
        vec4 lp = lightSpaceMatrix * vec4(p, 1.0);
        vec3 proj = lp.xyz / lp.w * 0.5 + 0.5;
        float vis = 1.0;
        if (proj.x > 0.0 && proj.x < 1.0 && proj.y > 0.0 && proj.y < 1.0 && proj.z < 1.0) {
            float closest = texture(shadowMap, proj.xy).r;
            vis = proj.z - 0.0015 > closest ? 0.0 : 1.0;
        }
        lit += vis;
    }
    lit /= 12.0;

    float fog = 1.0 - exp(-dist * density);
    fColor = vec4(lightColor * lit * fog, 1.0);
}
