#version 410 core

in float fLife;
in float fKind;

layout(location = 0) out vec4 fColor;
layout(location = 1) out vec4 fBrightColor;

void main() {
    vec2 offset = gl_PointCoord * 2.0 - 1.0;
    float radius = dot(offset, offset);
    if (radius > 1.0) discard;

    float soft = 1.0 - radius;
    float alpha = soft * soft * clamp(fLife, 0.0, 1.0);
    vec3 splashColor = vec3(0.60, 0.72, 0.92);
    vec3 sprayColor = vec3(0.42, 0.48, 0.58);
    vec3 color = fKind < 0.5 ? splashColor : sprayColor;

    fColor = vec4(color, alpha * (fKind < 0.5 ? 0.50 : 0.32));
    float reactive = clamp(alpha * (fKind < 0.5 ? 0.95 : 0.80), 0.0, 0.90);
    fBrightColor = vec4(color * alpha * 0.20, reactive);
}
