#version 410 core

#ifdef LOD_FADE
flat in float fLodFade;
#endif

void main() {
#ifdef LOD_FADE
    if (fLodFade != 0.0) {
        float noise = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
        if ((noise < abs(fLodFade)) != (fLodFade > 0.0)) discard;
    }
#endif
}
