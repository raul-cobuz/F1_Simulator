#version 410 core

uniform sampler2D image;
uniform ivec2 outputSize;
uniform float sharpness; // [0.0, 1.0]

in vec2 vTexCoord;
out vec4 fColor;

// Fast 5-tap cross AMD FidelityFX Contrast-Adaptive Sharpening (CAS) in perceptual LDR space.
// Reads compact 32-bit GL_RGB10_A2 texels (44% fewer fetches than 9-tap) with local bounds clamping.
void main() {
    ivec2 p = clamp(ivec2(gl_FragCoord.xy), ivec2(0), outputSize - 1);
    ivec2 hi = outputSize - 1;
    vec3 e = texelFetch(image, p, 0).rgb;
    vec3 b = texelFetch(image, clamp(p + ivec2( 0, -1), ivec2(0), hi), 0).rgb;
    vec3 d = texelFetch(image, clamp(p + ivec2(-1,  0), ivec2(0), hi), 0).rgb;
    vec3 f = texelFetch(image, clamp(p + ivec2( 1,  0), ivec2(0), hi), 0).rgb;
    vec3 h = texelFetch(image, clamp(p + ivec2( 0,  1), ivec2(0), hi), 0).rgb;

    vec3 mn = min(min(min(d, e), min(f, b)), h);
    vec3 mx = max(max(max(d, e), max(f, b)), h);

    vec3 amp = sqrt(clamp(min(mn, 2.0 - mx) / max(mx, vec3(1e-5)), vec3(0.0), vec3(1.0)));

    float s = clamp(sharpness, 0.0, 1.0);
    float peak = -1.0 / mix(8.0, 5.0, s);
    vec3 w = amp * peak;

    vec3 sharpened = (e + w * (b + d + f + h)) / (1.0 + 4.0 * w);
    sharpened = clamp(sharpened, mn, mx);

    vec3 result = mix(e, sharpened, smoothstep(0.0, 0.08, s));
    fColor = vec4(clamp(result, 0.0, 1.0), 1.0);
}
