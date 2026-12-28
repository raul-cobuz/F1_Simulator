#version 410 core

in vec2 vTexCoord;
layout(location = 0) out vec4 fog;
layout(location = 1) out vec4 brightFog;

uniform sampler2D depthTexture;
uniform sampler2D volume;
uniform ivec2 grid;
uniform mat4 invViewProjection;
uniform vec3 cameraPos;
uniform vec4 mirrorPlane;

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

    // Bilinear sampling within each atlas tile, never across adjacent depth slices.
    vec2 size = vec2(grid);
    vec2 cell = clamp(vTexCoord * size, vec2(0.5), size - 0.5);
    vec2 texel = 1.0 / vec2(textureSize(volume, 0));
    float transmission = 1.0;
    vec3 scatter = vec3(0.0);
    float nearEdge = 0.0;
    for (int i = 0; i < 64; ++i) {
        if (nearEdge >= end || transmission < 0.002) break;
        float farEdge = 4.0 * (exp2(float(i + 1) / 8.0) - 1.0);
        float segment = min(end, farEdge) - max(start, nearEdge);
        nearEdge = farEdge;
        if (segment <= 0.0) continue;
        vec2 tile = vec2(i % 8, i / 8);
        vec4 medium = textureLod(volume, (tile * size + cell) * texel, 0.0);
        // Beer-Lambert attenuation, integrating a constant source in this cell.
        float through = exp(-medium.a * segment);
        scatter += transmission * (1.0 - through) * medium.rgb;
        transmission *= through;
    }

    // The blend stage adds scatter to the transmitted scene and attenuates bloom.
    fog = vec4(scatter, transmission);
    float luminance = dot(scatter, vec3(0.2126, 0.7152, 0.0722));
    brightFog = vec4(scatter * smoothstep(0.8, 1.6, luminance), transmission);
}
