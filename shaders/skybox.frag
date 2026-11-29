#version 410 core

in vec3 vDirection;

layout(location = 0) out vec4 fColor;
layout(location = 1) out vec4 fBrightColor;

uniform vec3 sunDir;          // direction from the ground towards the sun
uniform vec3 moonDir;         // direction from the ground towards the moon
uniform vec3 horizonColor;    // matches the scene fog colour
uniform vec3 moonColor;
uniform float time;
uniform float cloudTime;
uniform float starRotation;
uniform float lightPollution;

float hash12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float hash13(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float noise2(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash12(i);
    float b = hash12(i + vec2(1.0, 0.0));
    float c = hash12(i + vec2(0.0, 1.0));
    float d = hash12(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float fbm(vec2 p) {
    float sum = 0.0;
    float amplitude = 0.5;
    for (int i = 0; i < 5; ++i) {
        sum += amplitude * noise2(p);
        p = p * 2.03 + vec2(17.1, 9.2);
        amplitude *= 0.5;
    }
    return sum;
}

vec3 rotateY(vec3 v, float angle) {
    float c = cos(angle);
    float s = sin(angle);
    return vec3(c * v.x + s * v.z, v.y, -s * v.x + c * v.z);
}

void main() {
    vec3 dir = normalize(vDirection);
    float above = clamp(dir.y, 0.0, 1.0);
    float sunElevation = sunDir.y;
    float day = smoothstep(-0.08, 0.22, sunElevation);
    float twilight = exp(-pow(sunElevation / 0.16, 2.0)) * (1.0 - day * 0.55);

    // Night sky: deep zenith fading into the fog colour at the horizon.
    vec3 nightZenith = vec3(0.0012, 0.0026, 0.0090);
    vec3 nightSky = mix(horizonColor, nightZenith, pow(above, 0.45));

    // Day sky: cheap single-scattering look (Rayleigh gradient + sun halo).
    vec3 dayZenith = vec3(0.055, 0.16, 0.42);
    vec3 dayHorizon = vec3(0.55, 0.70, 0.92);
    vec3 daySky = mix(dayHorizon, dayZenith, pow(above, 0.42));
    float sunAmount = max(dot(dir, sunDir), 0.0);
    daySky += vec3(1.0, 0.82, 0.55) * pow(sunAmount, 8.0) * 0.55;
    daySky += vec3(1.0, 0.95, 0.85) * pow(sunAmount, 900.0) * 6.0;

    vec3 color = mix(nightSky, daySky, day);

    // Warm twilight band hugging the horizon around the sun's azimuth.
    vec3 flatDir = normalize(vec3(dir.x, 0.0, dir.z) + vec3(1e-5));
    vec3 flatSun = normalize(vec3(sunDir.x, 0.0, sunDir.z) + vec3(1e-5));
    float facingSun = max(dot(flatDir, flatSun), 0.0) * 0.5 + 0.5;
    float horizonBand = pow(1.0 - above, 3.0);
    color += vec3(0.95, 0.38, 0.12) * twilight * horizonBand * facingSun * 0.85;

    // Sodium glow from the grandstand lighting around the circuit.
    float cityPattern = 0.55 + 0.45 * sin(atan(dir.z, dir.x) * 2.0 + 1.3) * sin(atan(dir.z, dir.x) * 5.0 - 0.7);
    color += vec3(0.10, 0.050, 0.016) * pow(1.0 - above, 10.0) * cityPattern * lightPollution * (1.0 - day);

    // Cloud layer: scrolling value-noise FBM projected on the dome.
    vec2 cloudUv = dir.xz / (dir.y + 0.28) * 0.55 + vec2(cloudTime, cloudTime * 0.35);
    float cloudNoise = fbm(cloudUv * 1.4);
    float clouds = smoothstep(0.50, 0.78, cloudNoise) * smoothstep(-0.02, 0.12, dir.y);
    vec3 cloudColor = mix(vec3(0.020, 0.026, 0.045), vec3(0.86, 0.89, 0.96), day);
    float moonHalo = pow(max(dot(dir, moonDir), 0.0), 24.0) * (1.0 - day);
    cloudColor += moonColor * moonHalo * 0.35;
    color = mix(color, cloudColor, clouds * 0.82);

    // Star field: hash-grid points rotated with sidereal time, fading in at night.
    vec3 starDir = rotateY(dir, starRotation);
    vec3 starPos = starDir * 170.0;
    vec3 cell = floor(starPos);
    vec3 cellOffset = fract(starPos) - 0.5;
    float starSeed = hash13(cell);
    float star = 0.0;
    if (starSeed > 0.975) {
        float distanceToStar = length(cellOffset);
        float twinkle = 0.75 + 0.25 * sin(time * 2.3 + starSeed * 91.0);
        star = smoothstep(0.16, 0.0, distanceToStar) * (0.45 + 0.55 * hash13(cell + 7.1)) * twinkle;
    }
    star *= (1.0 - day) * smoothstep(0.02, 0.20, dir.y) * (1.0 - clouds * 0.85);
    color += vec3(0.82, 0.88, 1.0) * star;

    // Milky-way style band.
    float band = exp(-pow(dot(starDir, normalize(vec3(0.35, 0.82, 0.45))) / 0.22, 2.0));
    color += vec3(0.035, 0.040, 0.060) * band * (1.0 - day) * smoothstep(0.0, 0.25, dir.y) * (1.0 - clouds);

    // Moon disc and glow.
    float moonDot = max(dot(dir, moonDir), 0.0);
    float moonDisc = smoothstep(0.99955, 0.99985, moonDot);
    float moonGlow = pow(moonDot, 1200.0) * 0.9 + pow(moonDot, 40.0) * 0.06;
    vec3 moonLight = moonColor * moonGlow * (1.0 - day * 0.9) * (1.0 - clouds * 0.8);
    color += moonLight;
    color = mix(color, vec3(1.02, 1.05, 1.12), moonDisc * (1.0 - day) * (1.0 - clouds * 0.9));

    fColor = vec4(color, 1.0);
    fBrightColor = vec4(moonLight * 2.5 + vec3(moonDisc) * (1.0 - day) + vec3(0.5) * star, 1.0);
}
