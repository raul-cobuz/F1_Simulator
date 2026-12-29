#version 410 core

#ifdef LOD_FADE
flat in float fLodFade;
#endif
in vec3 fPosition;
in vec3 fNormal;
in vec2 fTexCoords;
in vec4 fFragPosLightSpace;
in vec4 fCurrClip;
in vec4 fPrevClip;

layout(location = 0) out vec4 fColor;
layout(location = 1) out vec4 fBrightColor;
layout(location = 2) out vec2 fVelocity;
layout(location = 3) out vec3 fAmbient;

uniform vec3 viewPos;
uniform vec3 ambientColor;
uniform vec3 dirLightDirection;
uniform vec3 dirLightColor;

uniform samplerBuffer lightPositions;
uniform samplerBuffer lightColors;
uniform isamplerBuffer tileCounts;
uniform isamplerBuffer tileIndices;

uniform ivec2 tileGrid;
uniform vec2 tilePixelSize;
const int MAX_TILE_LIGHTS = 32; // keep in sync with main.cpp

uniform vec3 spotLightPos;
uniform vec3 spotLightDirection;
uniform vec3 spotLightColor;
uniform float spotInnerCos;
uniform float spotOuterCos;

uniform sampler2D reflectionTexture;
uniform mat4 reflectionVP;
uniform vec2 reflectionSize;
uniform vec4 reflectionPlane;
uniform float reflectionStrength;
uniform sampler2D diffuseTexture;
uniform sampler2D specularTexture;
uniform vec2 clearCoat; // strength and perceptual roughness
uniform sampler2D roughnessMap;
uniform int roughnessSurface; // -1 = matte, 0 = unmapped, 1 = asphalt, 2 = car body
uniform sampler2D detailNormalMap;
uniform vec3 normalDetail; // UV repeats (xy), slope strength (z)
uniform vec3 accentColor;
in vec3 wheelLocal;
flat in int instanceSlot;
uniform vec4 tyreWear;
uniform vec4 brakeHeat;
uniform sampler2D rubberMap;
uniform vec2 roadUVScale;
uniform float accentMix;
uniform vec3 emissiveColor;
uniform sampler2DShadow shadowMap;
uniform int contactCount;
uniform vec4 contactCentre[20];
uniform vec4 contactAxis[20];
uniform bool flatShading;

uniform vec3 fogColor;
uniform float wetness;
uniform float parallaxStrength;
uniform float objectAlpha;
uniform float textureMipBias = 0.0;
uniform float textureGradScale = 1.0;

// Schlick Fresnel for a dielectric varnish with index of refraction 1.5.
float coatFresnel(float cosine) {
    return 0.04 + 0.96 * pow(1.0 - clamp(cosine, 0.0, 1.0), 5.0);
}

vec3 directLight(vec3 N, vec3 V, vec3 L, vec3 lightColor, vec3 albedo,
                 vec3 specMask, float shininess, float coat) {
    float diffuse = max(dot(N, L), 0.0);
    vec3 halfVector = normalize(V + L);
    float specular = pow(max(dot(N, halfVector), 0.0), shininess) * mix(0.35, 0.95, wetness);
    vec3 base = albedo * diffuse + specMask * specular;
    float nv = dot(N, V);
    if (coat > 0.0 && diffuse > 0.0 && nv > 0.0) {
        // GGX distribution with height-correlated Smith visibility.
        float alpha = clearCoat.y * clearCoat.y;
        float a2 = alpha * alpha;
        float nh = clamp(dot(N, halfVector), 0.0, 1.0);
        float d = (a2 - 1.0) * nh * nh + 1.0;
        float distribution = a2 / (3.14159265 * d * d);
        float gv = diffuse * sqrt(nv * nv * (1.0 - a2) + a2);
        float gl = nv * sqrt(diffuse * diffuse * (1.0 - a2) + a2);
        float visibility = 0.5 / max(gv + gl, 1e-5);
        float reflected = coat * coatFresnel(dot(V, halfVector));
        base = base * (1.0 - reflected) + vec3(reflected * distribution * visibility * diffuse);
    }
    return base * lightColor;
}

float shadowFactor(vec3 N, vec3 L) {
    vec3 proj = fFragPosLightSpace.xyz / fFragPosLightSpace.w;
    proj = proj * 0.5 + 0.5;
    if (proj.z > 1.0) return 0.0;

    float bias = max(0.0015 * (1.0 - dot(N, L)), 0.0004);
    vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0));
    // Tent filter over bilinearly interpolated depth comparisons.
    float lit = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float weight = float((2 - abs(x)) * (2 - abs(y)));
            vec2 uv = proj.xy + vec2(x, y) * texel * 1.35;
            lit += weight * texture(shadowMap, vec3(uv, proj.z - bias));
        }
    }
    return 1.0 - lit / 16.0;
}

// Soft footprints in car space, limited to road surfaces near the floor.
float contactShadow() {
    float shadow = 0.0;
    for (int i = 0; i < contactCount; ++i) {
        vec3 delta = (fPosition - contactCentre[i].xyz) * contactCentre[i].w;
        if (dot(delta, delta) > 10.0) continue;
        vec3 axis = contactAxis[i].xyz;
        vec3 side = normalize(vec3(-axis.z, 0, axis.x));
        float height = abs(dot(delta, cross(side, axis)));
        vec2 p = abs(vec2(dot(delta, axis), dot(delta, side)));
        vec2 body = max(p - vec2(1.47, 0.35), vec2(0)) / vec2(1.1, 0.85);
        vec2 wheel = (p - vec2(1.5, 0.95)) / vec2(0.52, 0.34);
        float floorMask = 0.53 * (1.0 - smoothstep(0.0, 1.0, dot(body, body)));
        float footprint = 0.78 * (1.0 - smoothstep(0.0, 1.0, dot(wheel, wheel)));
        shadow = max(shadow, max(floorMask, footprint) * contactAxis[i].w * (1.0 - smoothstep(0.13, 0.55, height)));
    }
    return shadow;
}

void main() {
    vec3 N = normalize(fNormal);
    vec3 V = normalize(viewPos - fPosition);

    if (flatShading) {
        vec3 faceNormal = cross(dFdx(fPosition), dFdy(fPosition));
        float faceLength = length(faceNormal);
        if (faceLength > 1e-8) {
            faceNormal /= faceLength;
            N = dot(faceNormal, V) < 0.0 ? -faceNormal : faceNormal;
        }
    }

    vec3 geometricNormal = N;
    vec2 texCoords = fTexCoords;
    if (parallaxStrength > 0.0001 || normalDetail.z > 0.0) {
        vec3 dp1 = dFdx(fPosition);
        vec3 dp2 = dFdy(fPosition);
        vec2 duv1 = dFdx(fTexCoords);
        vec2 duv2 = dFdy(fTexCoords);
        float det = duv1.x * duv2.y - duv1.y * duv2.x;
        vec3 tangent = (dp1 * duv2.y - dp2 * duv1.y) * sign(det);
        tangent -= N * dot(N, tangent);
        vec3 bitangent = -dp1 * duv2.x + dp2 * duv1.x;
        // Preserve mirrored UVs and skip collapsed faces on box-projected meshes.
        float handedness = sign(dot(cross(N, tangent), bitangent) * sign(det));
        if (handedness != 0.0 && dot(tangent, tangent) > 1e-14) {
            vec3 T = normalize(tangent);
            vec3 B = cross(N, T) * handedness;
            if (parallaxStrength > 0.0001) {
                float height = textureGrad(specularTexture, fTexCoords, duv1 * textureGradScale, duv2 * textureGradScale).r;
                texCoords -= vec2(dot(V,T), dot(V,B)) / max(dot(V,N), 0.3) * height * parallaxStrength;
            }
            if (normalDetail.z > 0.0) {
                vec2 scale = normalDetail.xy;
                vec2 slope = textureGrad(detailNormalMap, texCoords * scale, duv1 * scale * textureGradScale, duv2 * scale * textureGradScale).rg;
                N = normalize(mat3(T, B, N) * vec3(slope * normalDetail.z, 1.0));
            }
        }
    }

    vec3 albedo = texture(diffuseTexture, texCoords, textureMipBias).rgb;
    albedo *= mix(1.0, 0.82, wetness);
    if (roadUVScale.x > 0.0 && fTexCoords.y >= 0.0 && fTexCoords.y <= 1.0) {
        // Monaco's track mesh reverses U within each two-metre quad.
        float u = fTexCoords.x;
        if (roadUVScale.y > 0.0) u += (1.0 - 2.0 * fract(3.0 * u)) / 3.0;
        float deposit = textureLod(rubberMap, vec2(fTexCoords.y, u * roadUVScale.x), 0.0).r;
        albedo *= 1.0 - 0.42 * deposit * (1.0 - 0.65 * wetness);
    }
    float luma = dot(albedo, vec3(0.299, 0.587, 0.114));
    if (accentMix >= 0.0) {
        albedo = mix(albedo, accentColor * (0.35 + 0.65 * luma), accentMix);
    } else {
        float stripeMask = smoothstep(0.45, 0.70, luma);
        albedo = mix(albedo, accentColor * (0.35 + 0.65 * luma), stripeMask * clamp(-accentMix, 0.0, 1.0));
    }
    vec3 specMask = texture(specularTexture, texCoords, textureMipBias).rgb;
    if (accentMix < -0.9) {
        float worn = smoothstep(0.06, 0.95, tyreWear[instanceSlot]) * smoothstep(0.295, 0.35, length(wheelLocal.xy));
        float scratches = 0.5 + 0.5 * sin(wheelLocal.z * 280.0 + 2.0 * sin(wheelLocal.x * 17.0));
        worn *= 1.0 - smoothstep(7.0, 24.0, distance(viewPos, fPosition));
        albedo *= 1.0 + worn * (0.25 + 0.55 * scratches);
        specMask *= 1.0 - 0.5 * worn;
    }
    float shininess = mix(80.0, 220.0, wetness);
    if (roughnessSurface > 0) {
        vec2 maps = texture(roughnessMap, texCoords, textureMipBias).rg;
        float roughness = roughnessSurface == 1 ? maps.r : maps.g;
        // A water film smooths the surface while retaining some variation.
        roughness = mix(roughness, 0.12, 0.8 * wetness);
        // Fit the highlight width and peak to the existing Blinn-Phong lighting.
        shininess = exp2(9.0 - 6.0 * roughness);
        specMask *= mix(1.25, 0.18, roughness);
    }
    fAmbient = ambientColor * albedo;
    // Car atlas: carbon below the paint bands, visor and LEDs above them.
    float coat = (fTexCoords.y >= 0.22 && fTexCoords.y < 0.78) ? clearCoat.x : 0.0;
    vec3 color = fAmbient;
    if (coat > 0.0 && dot(N, V) > 0.0) {
        // Approximate the reflected sky and ground with the scene lighting.
        float sky = smoothstep(-0.15, 0.15, reflect(-V, N).y);
        vec3 environment = mix(0.18 * ambientColor, fogColor + 0.5 * ambientColor, sky);
        float reflected = coat * mix(coatFresnel(dot(N, V)), 0.04, clearCoat.y);
        fAmbient *= 1.0 - reflected;
        color = fAmbient + environment * reflected;
    }

    vec3 dirToLight = normalize(-dirLightDirection);
    color += (1.0 - shadowFactor(geometricNormal, dirToLight)) * directLight(N, V, dirToLight, dirLightColor, albedo, specMask, shininess, coat);

    ivec2 tile = clamp(ivec2(gl_FragCoord.xy / tilePixelSize), ivec2(0), tileGrid - 1);
    int tileIndex = tile.y * tileGrid.x + tile.x;
    int lightsInTile = min(texelFetch(tileCounts, tileIndex).r, MAX_TILE_LIGHTS);
    for (int i = 0; i < lightsInTile; ++i) {
        int li = texelFetch(tileIndices, tileIndex * MAX_TILE_LIGHTS + i).r;
        vec4 positionRadius = texelFetch(lightPositions, li);
        vec3 toLight = positionRadius.xyz - fPosition;
        float distance = length(toLight);
        if (distance > positionRadius.w) continue;
        vec3 L = toLight / max(distance, 0.001);
        float attenuation = 1.0 / (1.0 + 0.02 * distance + 0.0016 * distance * distance);
        vec4 colorIntensity = texelFetch(lightColors, li);
        color += directLight(N, V, L, colorIntensity.rgb * colorIntensity.w * attenuation, albedo, specMask, shininess, coat);
    }

    vec3 toSpotLight = spotLightPos - fPosition;
    float spotDistance = length(toSpotLight);
    vec3 Lspot = toSpotLight / max(spotDistance, 0.001);
    float theta = dot(normalize(fPosition - spotLightPos), spotLightDirection);
    float spotMask = clamp((theta - spotOuterCos) / (spotInnerCos - spotOuterCos), 0.0, 1.0);
    spotMask = spotMask * spotMask * (3.0 - 2.0 * spotMask);
    float spotAttenuation = 1.0 / (1.0 + 0.02 * spotDistance + 0.002 * spotDistance * spotDistance);
    color += directLight(N, V, Lspot, spotLightColor * spotMask * spotAttenuation, albedo, specMask, shininess, coat);

    if (fTexCoords.x > 0.88 && fTexCoords.y > 0.88) {
        color += emissiveColor;
    }

    if (accentMix < -0.9) {
        float r = length(wheelLocal.xy);
        float disc = smoothstep(0.08, 0.105, r) * (1.0 - smoothstep(0.18, 0.205, r));
        float heat = smoothstep(0.32, 1.0, brakeHeat[instanceSlot]);
        color += disc * heat * vec3(5.5, 0.95 * heat, 0.035);
    }

    if (roadUVScale.x > 0.0) {
        float visibility = 1.0 - contactShadow() * (1.0 - 0.3 * wetness);
        color *= visibility;
        fAmbient *= visibility;
    }

    float planarCoverage = 0.0;
    if (reflectionStrength > 0.0) {
        vec4 clip = reflectionVP * vec4(fPosition, 1.0);
        vec2 uv = clip.xy / max(clip.w, 0.001) * 0.5 + 0.5;
        // On slopes, hand off to SSR as the asphalt leaves the mirror plane.
        float error = abs(dot(reflectionPlane, vec4(fPosition, 1.0)));
        vec2 edge = min(uv, 1.0 - uv);
        planarCoverage = (1.0 - smoothstep(0.035, 0.30, error))
                       * smoothstep(0.0, 0.018, min(edge.x, edge.y)) * step(0.001, clip.w);
        vec2 ripple = (N - geometricNormal).xz * mix(0.018, 0.006, wetness);
        vec2 pos = clamp((uv + ripple) * reflectionSize, vec2(0.5), reflectionSize - 0.5);
        vec3 reflected = texture(reflectionTexture, pos / vec2(textureSize(reflectionTexture, 0))).rgb;
        float grazing = 1.0 - clamp(dot(V, reflectionPlane.xyz), 0.0, 1.0);
        float fresnel = 0.065 + 0.935 * pow(grazing, 5.0);
        float weight = reflectionStrength * wetness * planarCoverage * fresnel;
        color = mix(color, reflected, weight);
        fAmbient *= 1.0 - weight;
    }

    if (objectAlpha < 0.99) {
        float rim = pow(1.0 - max(dot(N, V), 0.0), 2.4);
        color = mix(color, vec3(0.45, 0.80, 1.0), 0.22) + vec3(0.35, 0.75, 1.0) * rim * 0.75;
    }

#ifdef LOD_FADE
    // Stable screen-space noise splits coverage between the old and new LODs.
    // Test after derivative-dependent texture lookups to keep mip selection valid.
    if (fLodFade != 0.0) {
        float noise = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
        if ((noise < abs(fLodFade)) != (fLodFade > 0.0)) discard;
    }
#endif

    // Keep translucent alpha intact. Opaque alpha encodes the remaining SSR budget.
    float alpha = objectAlpha;
    if (wetness >= 0.02 && objectAlpha >= 0.99) {
        float specular = max(specMask.r, max(specMask.g, specMask.b));
        float reflectivity = roughnessSurface < 0 ? 0.0 : smoothstep(0.005, 0.10, max(specular, coat));
        alpha = 2.0 - reflectivity * (1.0 - planarCoverage);
    }
    fColor = vec4(color, alpha);
    float brightness = dot(color, vec3(0.2126, 0.7152, 0.0722));
    // Alpha channel of hdrBrightTex carries the TAAU reactive/transparency mask.
    float reactive = objectAlpha < 0.99 ? clamp(objectAlpha * 2.5, 0.0, 0.85) : 0.0;
    fBrightColor = vec4(color * smoothstep(0.8, 1.6, brightness) * objectAlpha, reactive);
    if (fCurrClip.w > 1e-5 && fPrevClip.w > 1e-5) {
        vec2 currUV = (fCurrClip.xy / fCurrClip.w) * 0.5 + 0.5;
        vec2 prevUV = (fPrevClip.xy / fPrevClip.w) * 0.5 + 0.5;
        fVelocity = currUV - prevUV;
    } else {
        fVelocity = vec2(0.0);
    }
}
