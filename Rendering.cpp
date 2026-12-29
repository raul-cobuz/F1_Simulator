#include "Graphics.hpp"
#include "Performance.hpp"
#include "Game.hpp"
#include "LevelOfDetail.hpp"
#include <glm/gtc/noise.hpp>

namespace {
SessionPhase scenePhase() { return Replay::active() ? Replay::scene().phase : phase; }
float sceneRain() { return Replay::active() ? Replay::scene().rain : weather.rain; }
float sceneWetness() { return Replay::active() ? Replay::scene().wetness : trackWetness; }
float sceneSkyHour() { return Replay::active() ? Replay::scene().skyHour : skyTime; }
bool showSafetyCar() {
    return Replay::active() ? Replay::scene().safetyCarVisible
                            : phase == SessionPhase::Racing &&
                              (control.flag == ControlFlag::SafetyCar || control.flag == ControlFlag::Returning);
}
glm::mat4 sceneSafetyCarPose() {
    return Replay::active() ? Replay::scene().safetyCar : safetyCarPose();
}
}

namespace {
// Asphalt UVs advance by one repeat per six metres. One map row spans
// the track, so live deposits only need small contiguous row uploads.
constexpr int roadSamples = 4096, lateralSamples = 128;
using RubberRow = std::array<GLubyte, lateralSamples>;
std::array<RubberRow, roadSamples> rubber{};
GLuint rubberMap = 0;
bool resetRubber = true;
std::array<std::array<float, 4>, CAR_COUNT> sparkCarry{};
std::mt19937 sparkRandom{527u};
struct Contact { float distance, lane; bool valid; };
std::array<std::array<Contact, 4>, CAR_COUNT> lastContact{};

bool monacoRoad() { return circuitCatalog()[selectedCircuit].directory == "models/circuits/monaco"; }

float pavedWidth() {
    // Monaco's paved shoulders extend beyond the legal track limits.
    return monacoRoad() ? 12.6f : 2.f * trackHalfWidth;
}

void updateRubber() {
    if (lapLength <= 0.f) return;
    glActiveTexture(GL_TEXTURE14);
    if (!rubberMap) glGenTextures(1, &rubberMap);
    glBindTexture(GL_TEXTURE_2D, rubberMap);
    const float width = pavedWidth();
    if (resetRubber) {
        for (int i = 0; i < roadSamples; ++i) {
            const float d = (i + .5f) * lapLength / roadSamples;
            const float bend = pathCurvature(d - 12.f, 24.f);
            const float approach = std::abs(pathCurvature(d + 25.f, 45.f));
            const float strength = .12f + .46f * glm::smoothstep(.002f, .022f, std::abs(bend))
                                        + .36f * glm::smoothstep(.005f, .025f, approach);
            const float line = -1.65f * std::tanh(85.f * bend);
            for (int j = 0; j < lateralSamples; ++j) {
                const float x = ((j + .5f) / lateralSamples - .5f) * width - line;
                const float groove = std::abs(std::abs(x) - .95f);
                const float deposit = .36f * std::exp(-.35f*x*x) + .64f * std::exp(-4.f*groove*groove);
                rubber[i][j] = GLubyte(185.f * strength * deposit);
            }
        }
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, lateralSamples, roadSamples, 0, GL_RED, GL_UNSIGNED_BYTE, rubber.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        lastContact = {};
        resetRubber = false;
    }
    glActiveTexture(GL_TEXTURE0);
    if (!carsMoving || Replay::active()) {
        lastContact = {};
        return;
    }
    std::array<bool, roadSamples> dirty{};
    int first = roadSamples, last = -1;
    for (int c = 0; c < CAR_COUNT; ++c) {
        const auto& car = cars[c];
        const float intensity = std::max(glm::smoothstep(.52f, .98f, car.brakeTelemetry),
                                         glm::smoothstep(.35f, .95f, car.audioSlip)) * (1.f - sceneWetness());
        if (car.retired || std::abs(car.speed) < 4.f || intensity < .01f ||
            (scenePhase() == SessionPhase::Qualifying && c != selectedDriver)) {
            lastContact[c] = {};
            continue;
        }
        const float hint = float(car.timing.splineT) * lapLength;
        for (int w = 0; w < 4; ++w) {
            Contact& old = lastContact[c][w];
            if (car.tires[w].contact != TrackSurface::Asphalt) { old.valid = false; continue; }
            const glm::vec3 hub(car.wheelTransforms[w][3]);
            float d = nearestSplineDistanceNear(hub, hint);
            glm::vec3 t;
            const glm::vec3 centre = samplePath(d, t);
            const float lane = glm::dot(hub - centre, glm::normalize(glm::vec3(-t.z,0,t.x)));
            const float travel = std::remainder(d - old.distance, lapLength);
            if (std::abs(lane) >= width * .5f) { old.valid = false; continue; }
            if (old.valid && std::abs(travel) < 12.f && std::abs(lane - old.lane) < 2.f) {
                const int start = int(std::floor(old.distance * roadSamples / lapLength));
                const int end = int(std::floor((old.distance + travel) * roadSamples / lapLength));
                for (int step = 1; step <= std::abs(end-start); ++step) {
                    const int row = (start + (end > start ? step : -step) + roadSamples) % roadSamples;
                    const float x = glm::mix(old.lane, lane, float(step)/std::abs(end-start));
                    const int mid = int((.5f + x/width) * lateralSamples);
                    for (int j = std::max(0,mid-2); j <= std::min(lateralSamples-1,mid+2); ++j) {
                        const float dx = ((j+.5f)/lateralSamples-.5f)*width-x;
                        const float ink = (1.f-glm::smoothstep(.08f,.21f,std::abs(dx))) * intensity;
                        auto& value = rubber[row][j];
                        value = GLubyte(value + (245.f - value) * .32f * ink);
                    }
                    dirty[row] = true;
                    first = std::min(first, row);
                    last = std::max(last, row);
                }
            }
            old = {d, lane, true};
        }
    }
    if (last < first) return;
    glActiveTexture(GL_TEXTURE14);
    for (int i = first; i <= last;) {
        if (!dirty[i]) { ++i; continue; }
        const int start = i;
        while (i <= last && dirty[i]) ++i;
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, start, lateralSamples, i - start,
                        GL_RED, GL_UNSIGNED_BYTE, rubber[start].data());
    }
    glActiveTexture(GL_TEXTURE0);
}
}

void resetTrackEffects() {
    resetRubber = true;
    sparkCarry = {};
    sparkRandom.seed(527u);
    for (auto& p : rainParticles) p.life = 0.f;
}

void initTrackLights() {
    trackLights.clear();
    if (lapLength <= 0.0f) return;
    for (int i = 0; i < TRACK_LIGHT_COUNT; ++i) {
        float d = lapLength * ((float)i + 0.5f) / TRACK_LIGHT_COUNT;
        glm::vec3 tangent;
        glm::vec3 p = samplePath(d, tangent);
        glm::vec3 side = glm::normalize(glm::cross(tangent, glm::vec3(0.0f, 1.0f, 0.0f)));
        if (i % 2 == 1) side = -side;
        PointLight light;
        light.position = p + side * 8.0f + glm::vec3(0.0f, 3.0f, 0.0f);
        light.color = glm::vec3(1.0f, 0.72f, 0.42f) * 0.45f;
        light.radius = 16.0f;
        trackLights.push_back(light);
    }
}

namespace {
struct LightingBuffer {
    GLuint buffer = 0;
    GLuint texture = 0;
    GLenum format;
    const char* uniform;
    GLsizeiptr capacity;
};
constexpr int lightCapacity = MAX_POINT_LIGHTS + TRACK_LIGHT_COUNT + TEAM_COUNT + 1;
constexpr int firstLightTextureUnit = 9; // Scene materials use 0–7 and the shadow map uses 8.
constexpr int reflectionUnit = 13; // Forward+ buffers occupy 9 through 12.
// The count buffer also stores one light mask per tile and fog depth band.
constexpr int tileCount = LIGHT_TILE_X * LIGHT_TILE_Y;
constexpr int fogBands = 8;
static_assert(MAX_TILE_LIGHTS <= 32);
std::array<LightingBuffer, 4> lightBuffers{{
    {0, 0, GL_RGBA32F, "lightPositions", lightCapacity * sizeof(glm::vec4)},
    {0, 0, GL_RGBA32F, "lightColors", lightCapacity * sizeof(glm::vec4)},
    {0, 0, GL_R32I, "tileCounts", tileCount * (1 + fogBands) * sizeof(int)},
    {0, 0, GL_R32I, "tileIndices", LIGHT_TILE_X * LIGHT_TILE_Y * MAX_TILE_LIGHTS * sizeof(int)}
}};

// Only transitioning geometry needs discard. Keep early depth rejection
// available to ordinary opaque draws, including the entire reflection pass.
gps::Shader fadeShader;
gps::Shader zPrepassShader, zPrepassFadeShader;
struct ZPrepassUniforms {
    gps::Shader* shader = nullptr;
    GLint modelLoc = -1;
    GLint viewLoc = -1;
    GLint projectionLoc = -1;
    GLint reflectionPlaneLoc = -1;
    GLint useInstancingLoc = -1;
    GLint lodFadeLoc = -1;

    void init(gps::Shader& program) {
        shader = &program;
        program.useShaderProgram();
        modelLoc = program.getUniformLocation("model");
        viewLoc = program.getUniformLocation("view");
        projectionLoc = program.getUniformLocation("projection");
        reflectionPlaneLoc = program.getUniformLocation("reflectionPlane");
        useInstancingLoc = program.getUniformLocation("useInstancing");
        lodFadeLoc = program.getUniformLocation("lodFade");
        glUniform1i(useInstancingLoc, 0);
    }
};
ZPrepassUniforms zRegular, zFading;
struct SceneUniforms {
    gps::Shader* shader = nullptr;
    GLint lodFadeLoc = -1;
    GLint reflectionStrengthLoc = -1;
    GLint roughnessSurfaceLoc = -1;
    GLint clearCoatLoc = -1;
    GLint normalDetailLoc = -1;
    GLint modelLoc = -1;
    GLint prevModelLoc = -1;
    GLint viewLoc = -1;
    GLint projectionLoc = -1;
    GLint currUnjitteredVPLoc = -1;
    GLint prevUnjitteredVPLoc = -1;
    GLint normalMatrixLoc = -1;
    GLint viewPosLoc = -1;
    GLint flatShadingLoc = -1;
    GLint accentColorLoc = -1;
    GLint accentMixLoc = -1;
    GLint emissiveColorLoc = -1;
    GLint lightSpaceMatrixLoc = -1;
    GLint fogColorLoc = -1;
    GLint wetnessLoc = -1;
    GLint objectAlphaLoc = -1;
    GLint sceneUseInstancingLoc = -1;
    GLint parallaxStrengthLoc = -1;
    GLint textureMipBiasLoc = -1;
    GLint textureGradScaleLoc = -1;
    GLint sceneTileGridLoc = -1;
    GLint sceneTilePixelSizeLoc = -1;

    void init(gps::Shader& program) {
        shader = &program;
        program.useShaderProgram();
        lodFadeLoc = program.getUniformLocation("lodFade");
        reflectionStrengthLoc = program.getUniformLocation("reflectionStrength");
        roughnessSurfaceLoc = program.getUniformLocation("roughnessSurface");
        clearCoatLoc = program.getUniformLocation("clearCoat");
        normalDetailLoc = program.getUniformLocation("normalDetail");
        modelLoc = program.getUniformLocation("model");
        prevModelLoc = program.getUniformLocation("prevModel");
        viewLoc = program.getUniformLocation("view");
        projectionLoc = program.getUniformLocation("projection");
        currUnjitteredVPLoc = program.getUniformLocation("currUnjitteredVP");
        prevUnjitteredVPLoc = program.getUniformLocation("prevUnjitteredVP");
        normalMatrixLoc = program.getUniformLocation("normalMatrix");
        viewPosLoc = program.getUniformLocation("viewPos");
        flatShadingLoc = program.getUniformLocation("flatShading");
        accentColorLoc = program.getUniformLocation("accentColor");
        accentMixLoc = program.getUniformLocation("accentMix");
        emissiveColorLoc = program.getUniformLocation("emissiveColor");
        lightSpaceMatrixLoc = program.getUniformLocation("lightSpaceMatrix");
        fogColorLoc = program.getUniformLocation("fogColor");
        wetnessLoc = program.getUniformLocation("wetness");
        objectAlphaLoc = program.getUniformLocation("objectAlpha");
        sceneUseInstancingLoc = program.getUniformLocation("useInstancing");
        parallaxStrengthLoc = program.getUniformLocation("parallaxStrength");
        textureMipBiasLoc = program.getUniformLocation("textureMipBias");
        textureGradScaleLoc = program.getUniformLocation("textureGradScale");
        sceneTileGridLoc = program.getUniformLocation("tileGrid");
        sceneTilePixelSizeLoc = program.getUniformLocation("tilePixelSize");
        glUniform1i(program.diffuseTextureLoc, 0);
        glUniform1i(program.specularTextureLoc, 1);
        glUniform1i(program.getUniformLocation("reflectionTexture"), reflectionUnit);
        glUniform1i(program.getUniformLocation("roughnessMap"), 4);
        glUniform1i(program.getUniformLocation("rubberMap"), 14);
        glUniform1i(program.getUniformLocation("detailNormalMap"), 5);
        glUniform1i(program.getUniformLocation("shadowMap"), 8);
        for (size_t i = 0; i < lightBuffers.size(); ++i)
            glUniform1i(program.getUniformLocation(lightBuffers[i].uniform), firstLightTextureUnit + i);
        glUniform1f(objectAlphaLoc, 1.f);
    }
};
SceneUniforms regular, fading;



void initRoughnessMap() {
    // Pack the two linear maps together. R tiles along the track, G follows
    // the car livery atlas (carbon below v=0.22, painted panels above).
    constexpr int size = 256;
    std::vector<GLubyte> pixels(size * size * 2);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            glm::vec2 uv = (glm::vec2(x, y) + 0.5f) / float(size);
            float patches = glm::perlin(uv * 6.f, glm::vec2(6.f));
            float grain = glm::perlin(uv * 96.f, glm::vec2(96.f));
            float asphalt = 0.72f + 0.32f * patches + 0.18f * grain;
            float body = uv.y < 0.22f ? 0.55f + 0.12f * grain : 0.24f + 0.06f * patches + 0.04f * grain;
            int index = 2 * (y * size + x);
            pixels[index] = GLubyte(255.f * std::clamp(asphalt, 0.35f, 0.95f));
            pixels[index + 1] = GLubyte(255.f * std::clamp(body, 0.15f, 0.75f));
        }
    }
    glGenTextures(1, &roughnessMap);
    glBindTexture(GL_TEXTURE_2D, roughnessMap);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, size, size, 0, GL_RG, GL_UNSIGNED_BYTE, pixels.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glGenerateMipmap(GL_TEXTURE_2D);
    Graphics::applyAnisotropy(roughnessMap);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void initDetailNormalMap() {
    // Wrapped height differences give a seamless tile. Store signed slopes
    // so mip filtering naturally flattens distant detail.
    constexpr int size = 128;
    std::mt19937 rng(173);
    std::vector<float> heights(size * size);
    for (float& h : heights) h = float(rng()) / float(rng.max());
    auto height = [&](int x, int y) {
        return heights[((y + size) % size) * size + (x + size) % size];
    };
    std::vector<float> slopes;
    slopes.reserve(2 * size * size);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            slopes.push_back(height(x - 1, y) - height(x + 1, y));
            slopes.push_back(height(x, y - 1) - height(x, y + 1));
        }
    }
    glGenTextures(1, &detailNormalMap);
    glBindTexture(GL_TEXTURE_2D, detailNormalMap);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG16F, size, size, 0, GL_RG, GL_FLOAT, slopes.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glGenerateMipmap(GL_TEXTURE_2D);
    Graphics::applyAnisotropy(detailNormalMap);
    glBindTexture(GL_TEXTURE_2D, 0);
}

using PineBatches = std::array<std::vector<glm::mat4>, 3>;
PineBatches visiblePines, fadingPines;
std::vector<gps::DetailTransition> pineLevels, crowdLevels;
std::array<gps::DetailTransition, CAR_COUNT> carLevels{};

gps::Model3D& wheelModel(int level, int wheel) {
    if (level == 2) return lowWheel->model;
    if (level == 1) return mediumWheel->model;
    return carWheels[wheel]->model;
}

gps::Model3D& crowdModel(int level) {
    return level ? reducedCrowd->model : crowdAsset->model;
}

// Decide once per frame so shadows and reflections match the camera silhouettes.
void updateDetailLevels(const glm::mat4& projectionMatrix, float dt) {
    static int lastCircuit = -1;
    static glm::vec3 previousEye{};
    static bool wasEnabled = false;
    const glm::vec3 eye = myCamera.getPosition();
    const bool snap = !lodEnabled || !smoothLod || !wasEnabled || taaFirstFrame ||
                      lastCircuit != selectedCircuit || glm::distance(previousEye, eye) > 25.f ||
                      polygonMode != GL_FILL;
    wasEnabled = lodEnabled;
    previousEye = eye;
    lastCircuit = selectedCircuit;
    const float focal = 0.5f * Graphics::height * projectionMatrix[1][1];
    auto distanceSquared = [&](glm::vec3 point) {
        const glm::vec3 delta = point - eye;
        return glm::dot(delta, delta);
    };
    auto select = [&](gps::DetailTransition& level, const glm::vec3& point,
                      float diameter, float full, float medium) {
        const int next = lodEnabled ? gps::detailLevel(distanceSquared(point), diameter, focal,
                                                       full, medium, level.target) : 0;
        level.update(next, dt, snap);
    };
    for (int c = 0; c < CAR_COUNT; ++c)
        select(carLevels[c], glm::vec3(Replay::sceneCars()[c].renderPose[3]), .72f, 14.f, 5.f);
    if (circuitCatalog()[selectedCircuit].pineForest) {
        for (size_t i = 0; i < pineInstances.size(); ++i) {
            glm::vec3 center(pineInstances[i][3]);
            center.y += 5.f;
            select(pineLevels[i], center, 3.1f, 22.f, 9.f);
        }
    }
    // A stand spans up to 155 m. Use its closest point to protect the near end.
    crowdLevels.resize(1 + cornerCrowds.size());
    const auto& bounds = crowdAsset->model.localBounds();
    for (size_t i = 0; i < crowdLevels.size(); ++i) {
        const glm::mat4& pose = i ? cornerCrowds[i-1] : crowdAsset->transform;
        const glm::vec3 localEye(glm::inverse(pose) * glm::vec4(eye, 1));
        const glm::vec3 nearest(pose * glm::vec4(glm::clamp(localEye, bounds.low, bounds.high), 1));
        const float height = 1.55f * glm::length(glm::vec3(pose[1]));
        select(crowdLevels[i], nearest, height, 13.f, 0.f);
    }
}
}

void initLighting() {
    initTrackLights();
    for (size_t i = 0; i < lightBuffers.size(); ++i) {
        auto& light = lightBuffers[i];
        glGenBuffers(1, &light.buffer);
        glBindBuffer(GL_TEXTURE_BUFFER, light.buffer);
        glBufferData(GL_TEXTURE_BUFFER, light.capacity, nullptr, GL_DYNAMIC_DRAW);
        glGenTextures(1, &light.texture);
        const int unit = firstLightTextureUnit + static_cast<int>(i);
        glActiveTexture(GL_TEXTURE0 + unit);
        glBindTexture(GL_TEXTURE_BUFFER, light.texture);
        glTexBuffer(GL_TEXTURE_BUFFER, light.format, light.buffer);
    }
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
    glActiveTexture(GL_TEXTURE0);
}

void updateLighting(const glm::mat4& viewMatrix) {
    lightPosRadius.clear();
    lightColorIntensity.clear();

    glm::vec3 floodColor = floodlightsEnabled ? glm::vec3(1.0f, 0.82f, 0.58f) * 1.35f : glm::vec3(0.0f);
    for (int i = 0; i < MAX_POINT_LIGHTS; ++i) {
        lightPosRadius.emplace_back(coords.lightHeads[i], 90.0f);
        lightColorIntensity.emplace_back(floodColor, 1.0f);
    }
    if (trackLightsEnabled) {
        for (const PointLight& light : trackLights) {
            lightPosRadius.emplace_back(light.position, light.radius);
            lightColorIntensity.emplace_back(light.color, 1.0f);
        }
    }
    for (int i = 0; i < TEAM_COUNT; ++i) {
        lightPosRadius.emplace_back(pitStations[i] + glm::vec3(0,3.9f,0), 16.f);
        lightColorIntensity.emplace_back(currentPitSignalColor(i)*0.42f, 1.f);
    }
    const int lights = Replay::active() ? Replay::scene().startLights : litStartLights;
    if (scenePhase() == SessionPhase::Grid && lights > 0) {
        float strength = 0.6f + 0.55f * lights;
        lightPosRadius.emplace_back(glm::vec3(0.0f, 7.6f, 40.0f), 60.0f);
        lightColorIntensity.emplace_back(glm::vec3(2.8f, 0.14f, 0.08f) * strength, 1.0f);
    }

    std::fill(tileCounts.begin(), tileCounts.end(), 0);

    const bool litFog = fogEnabled && fogDensity > 0 && lightShaftsEnabled && lightShaftStrength > 0;
    std::array<GLuint, tileCount * fogBands> masks{};
    const float tileW = (float)Graphics::width / LIGHT_TILE_X;
    const float tileH = (float)Graphics::height / LIGHT_TILE_Y;
    for (int li = 0; li < (int)lightPosRadius.size(); ++li) {
        glm::vec3 viewPos = glm::vec3(viewMatrix * glm::vec4(glm::vec3(lightPosRadius[li]), 1.0f));
        float depth = -viewPos.z;
        float radius = lightPosRadius[li].w;
        if (depth + radius < 0.1f) continue;

        int x0 = 0, x1 = LIGHT_TILE_X - 1, y0 = 0, y1 = LIGHT_TILE_Y - 1;
        if (depth - radius > 0.1f) {
            glm::vec4 clip = renderProjection * glm::vec4(viewPos, 1.0f);
            glm::vec2 ndc = glm::vec2(clip) / clip.w;
            glm::vec2 px = (ndc * 0.5f + 0.5f) * glm::vec2((float)Graphics::width, (float)Graphics::height);
            float rpx = radius * renderProjection[1][1] / depth * (Graphics::height * 0.5f);
            x0 = std::max(0, (int)std::floor((px.x - rpx) / tileW));
            x1 = std::min(LIGHT_TILE_X - 1, (int)std::floor((px.x + rpx) / tileW));
            y0 = std::max(0, (int)std::floor((px.y - rpx) / tileH));
            y1 = std::min(LIGHT_TILE_Y - 1, (int)std::floor((px.y + rpx) / tileH));
            if (x0 > x1 || y0 > y1) continue;
        }
        // A light sphere can only reach radial distances [d-r, d+r].
        // Band b covers the eight main-view slices from 4*(2^b-1) to 4*(2^(b+1)-1).
        int first = 0, last = 0;
        if (litFog && glm::vec3(lightColorIntensity[li]) != glm::vec3(0.f)) {
            const float distance = glm::length(viewPos);
            auto edge = [](int b) { return 4.f * ((1 << b) - 1); };
            while (first < fogBands && edge(first + 1) < distance - radius) ++first;
            last = first;
            while (last < fogBands && edge(last) <= distance + radius) ++last;
        }
        for (int ty = y0; ty <= y1; ++ty) {
            for (int tx = x0; tx <= x1; ++tx) {
                int t = ty * LIGHT_TILE_X + tx;
                if (tileCounts[t] < MAX_TILE_LIGHTS) {
                    const int slot = tileCounts[t]++;
                    tileIndices[t * MAX_TILE_LIGHTS + slot] = li;
                    for (int band = first; band < last; ++band)
                        masks[band * tileCount + t] |= 1u << slot;
                }
            }
        }
    }

    auto upload = [](const LightingBuffer& buffer, const auto& data) {
        glBindBuffer(GL_TEXTURE_BUFFER, buffer.buffer);
        glBufferSubData(GL_TEXTURE_BUFFER, 0, data.size() * sizeof(data.front()), data.data());
    };
    upload(lightBuffers[0], lightPosRadius);
    upload(lightBuffers[1], lightColorIntensity);
    upload(lightBuffers[2], tileCounts);
    if (litFog)
        glBufferSubData(GL_TEXTURE_BUFFER, tileCount * sizeof(int), sizeof(masks), masks.data());
    upload(lightBuffers[3], tileIndices);
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
}

void initPineCulling() {
    pineLevels.resize(pineInstances.size());
    for (auto& tree : pineTrees) tree->model.SetupInstances({});
}

static void cullPines(const glm::mat4& vp, bool shadows) {
    visiblePineCount = 0;
    pineLodCounts.fill(0);
    if (!circuitCatalog()[selectedCircuit].pineForest) return;

    const gps::Frustum frustum(vp * pineTrees[0]->transform);
    for (auto& batch : fadingPines) batch.clear();
    for (auto& batch : visiblePines) batch.clear();
    for (size_t i = 0; i < pineInstances.size(); ++i) {
        const auto& transform = pineInstances[i];
        const glm::vec3 base(transform[3]);
        const gps::Bounds box{base + glm::vec3(-1.55f, 0.f, -1.55f),
                              base + glm::vec3( 1.55f, 9.6f, 1.55f)};
        if (frustumCullingEnabled && !frustum.intersects(box)) continue;
        const auto& lod = pineLevels[i];
        ++visiblePineCount;
        ++pineLodCounts[lod.dominant()];
        if (!shadows && lod.fading()) {
            // Pine transforms are affine. Carry the signed dither threshold in
            // the unused bottom row and restore it in the scene vertex shader.
            fadingPines[lod.from].push_back(transform);
            fadingPines[lod.from].back()[0][3] = -lod.targetMask();
            fadingPines[lod.target].push_back(transform);
            fadingPines[lod.target].back()[0][3] = lod.targetMask();
        } else {
            visiblePines[lod.dominant()].push_back(transform);
        }
    }
}

static void drawPines(const gps::Shader& shader, const PineBatches& batches, bool upload = true) {
    for (size_t level = 0; level < batches.size(); ++level) {
        const auto& batch = batches[level];
        if (batch.empty()) continue;
        auto& model = pineTrees[level]->model;
        if (upload) {
            glBindBuffer(GL_ARRAY_BUFFER, model.GetInstanceBuffer());
            glBufferData(GL_ARRAY_BUFFER, batch.size() * sizeof(glm::mat4), batch.data(), GL_STREAM_DRAW);
        }
        model.DrawInstanced(shader, static_cast<GLsizei>(batch.size()));
    }
    if (upload) glBindBuffer(GL_ARRAY_BUFFER, 0);
}

glm::vec3 currentLightDirection() {
    return dayFactor > 0.05f ? glm::normalize(-sunDirection) : moonDirection;
}

glm::vec3 currentFogColor() {
    return glm::mix(fogColor, glm::vec3(0.42f, 0.52f, 0.68f), dayFactor * 0.75f);
}

void updateSky(float dt) {
    if (skyAnimated && !Replay::active()) {
        skyTime = std::fmod(skyTime + dt * skyTimeScale, 24.0f);
        if (skyTime < 0.0f) skyTime += 24.0f;
    }
    cloudTime += dt * 0.01f;

    const float twoPi = 2.0f * 3.14159265f;
    float angle = (sceneSkyHour() - 6.0f) / 24.0f * twoPi;
    float elevation = std::sin(angle);
    float horizontal = std::cos(angle);
    float azimuth = angle + 0.6f;
    sunDirection = glm::normalize(glm::vec3(std::cos(azimuth) * horizontal, elevation,
                                            std::sin(azimuth) * horizontal));
    moonDirToSky = glm::normalize(-sunDirection + glm::vec3(-0.16f, 0.0f, -0.30f));
    moonDirection = -moonDirToSky;
    dayFactor = glm::smoothstep(-0.08f, 0.22f, sunDirection.y);
}

void updateLightSpaceMatrix() {
    const auto eye = myCamera.getPosition();
    const glm::vec3 circuitMin(eye.x-200, 0, eye.z-200);
    const glm::vec3 circuitMax(eye.x+200, 50, eye.z+200);
    const glm::vec3 center = (circuitMin + circuitMax) * 0.5f;
    glm::vec3 lightDirection = currentLightDirection();
    glm::vec3 up = std::abs(glm::dot(lightDirection, glm::vec3(0.0f, 1.0f, 0.0f))) > 0.98f
        ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
    glm::mat4 lightView = glm::lookAt(center - lightDirection * 300.0f, center, up);

    glm::vec3 lightMin(std::numeric_limits<float>::max());
    glm::vec3 lightMax(-std::numeric_limits<float>::max());
    for (int i = 0; i < 8; ++i) {
        glm::vec3 corner((i & 1) ? circuitMax.x : circuitMin.x,
                         (i & 2) ? circuitMax.y : circuitMin.y,
                         (i & 4) ? circuitMax.z : circuitMin.z);
        glm::vec3 lightCorner = glm::vec3(lightView * glm::vec4(corner, 1.0f));
        lightMin = glm::min(lightMin, lightCorner);
        lightMax = glm::max(lightMax, lightCorner);
    }

    lightSpaceMatrix = glm::ortho(lightMin.x - 2.0f, lightMax.x + 2.0f,
                                  lightMin.y - 2.0f, lightMax.y + 2.0f,
                                  -lightMax.z - 2.0f, -lightMin.z + 2.0f) * lightView;
}

bool checkFramebufferComplete(const char* label) {
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status == GL_FRAMEBUFFER_COMPLETE) return true;

    const char* reason = "UNKNOWN";
    switch (status) {
        case GL_FRAMEBUFFER_UNDEFINED:                     reason = "GL_FRAMEBUFFER_UNDEFINED"; break;
        case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT:         reason = "GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT"; break;
        case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT: reason = "GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT"; break;
        case GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER:        reason = "GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER"; break;
        case GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER:        reason = "GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER"; break;
        case GL_FRAMEBUFFER_UNSUPPORTED:                   reason = "GL_FRAMEBUFFER_UNSUPPORTED"; break;
        case GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE:        reason = "GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE"; break;
        case GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS:      reason = "GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS"; break;
    }
    std::cerr << "Framebuffer [" << label << "] incomplete: " << reason
              << " (0x" << std::hex << status << std::dec << ")" << std::endl;
    return false;
}

static int allocatedShadowSize = 0;
static int allocatedQuality = -1;

static GLuint shadowComparison = 0;

void initShadowResources() {
    if (!shadowFBO) glGenFramebuffers(1, &shadowFBO);
    if (!shadowMap) glGenTextures(1, &shadowMap);
    allocatedShadowSize = Graphics::preset().shadowSize;

    glBindTexture(GL_TEXTURE_2D, shadowMap);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, allocatedShadowSize, allocatedShadowSize, 0,
                 GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const float borderColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);
    // Keep raw depth reads available to the volumetric lighting pass.
    if (!shadowComparison) {
        glGenSamplers(1, &shadowComparison);
        glSamplerParameteri(shadowComparison, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glSamplerParameteri(shadowComparison, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glSamplerParameteri(shadowComparison, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glSamplerParameteri(shadowComparison, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glSamplerParameteri(shadowComparison, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glSamplerParameteri(shadowComparison, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        glSamplerParameterfv(shadowComparison, GL_TEXTURE_BORDER_COLOR, borderColor);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowMap, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    checkFramebufferComplete("shadowFBO");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    updateLightSpaceMatrix();

    depthShader.useShaderProgram();
    depthLightSpaceLoc = glGetUniformLocation(depthShader.shaderProgram, "lightSpaceMatrix");
    depthModelLoc = glGetUniformLocation(depthShader.shaderProgram, "model");
    depthUseInstancingLoc = glGetUniformLocation(depthShader.shaderProgram, "useInstancing");
    glUniform1i(depthUseInstancingLoc, 0);
}

void initRain() {
    glm::vec3 cam = myCamera.getPosition();
    rainDrops.resize(RAIN_COUNT);
    rainSpeeds.resize(RAIN_COUNT);
    rainVertices.resize(RAIN_COUNT * 6);

    for (int i = 0; i < RAIN_COUNT; ++i) {
        rainDrops[i] = glm::vec3(cam.x + (random01(rng) * 2.0f - 1.0f) * 55.0f,
                                 5.0f + random01(rng) * 55.0f,
                                 cam.z + (random01(rng) * 2.0f - 1.0f) * 55.0f);
        rainSpeeds[i] = 45.0f + random01(rng) * 20.0f;
    }

    glGenVertexArrays(1, &rainVAO);
    glGenBuffers(1, &rainVBO);
    glBindVertexArray(rainVAO);
    glBindBuffer(GL_ARRAY_BUFFER, rainVBO);
    glBufferData(GL_ARRAY_BUFFER, rainVertices.size() * sizeof(float), nullptr, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glBindVertexArray(0);

    rainParticles.assign(MAX_RAIN_PARTICLES, RainParticle{});
    glGenVertexArrays(1, &rainParticleVAO);
    glGenBuffers(1, &rainParticleVBO);
    glBindVertexArray(rainParticleVAO);
    glBindBuffer(GL_ARRAY_BUFFER, rainParticleVBO);
    glBufferData(GL_ARRAY_BUFFER, MAX_RAIN_PARTICLES * 6 * sizeof(float), nullptr, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(4 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void*)(5 * sizeof(float)));
    glBindVertexArray(0);
}

void spawnRainParticle(const glm::vec3& position, const glm::vec3& velocity, float life, float size, float kind) {
    if (rainParticles.empty()) return;
    RainParticle& particle = rainParticles[rainParticleCursor];
    rainParticleCursor = (rainParticleCursor + 1) % (int)rainParticles.size();
    particle.position = position;
    particle.velocity = velocity;
    particle.life = life;
    particle.maxLife = life;
    particle.size = size;
    particle.kind = kind;
}

static void emitKerbSparks(float dt) {
    if ((!carsMoving && !Replay::active()) || sceneWetness() >= .85f) {
        sparkCarry = {};
        return;
    }
    std::uniform_real_distribution<float> random(0.f, 1.f);
    for (int c = 0; c < CAR_COUNT; ++c) {
        const auto& car = Replay::sceneCars()[c];
        if (car.retired || car.speed < 24.f || (scenePhase() == SessionPhase::Qualifying && c != selectedDriver)) {
            sparkCarry[c] = {};
            continue;
        }
        for (int w = 0; w < 4; ++w) {
            float& carry = sparkCarry[c][w];
            if (car.tires[w].contact != TrackSurface::Kerb) { carry = 0.f; continue; }
            carry += std::min(dt, .05f) * (car.speed - 20.f) * 1.65f * (1.f - sceneWetness());
            const glm::vec3 hub(car.wheelTransforms[w][3]);
            const glm::vec3 up(car.renderPose[1]), forward(car.renderPose[0]), side(car.renderPose[2]);
            const glm::vec3 origin = hub - up * (WHEEL_RADIUS * car.scale - .07f) - forward * .22f;
            while (carry >= 1.f) {
                carry -= 1.f;
                const auto velocity = forward * (car.speed * (.12f + .3f * random(sparkRandom)))
                                    + side * (6.f * random(sparkRandom) - 3.f) + up * (1.f + 2.8f * random(sparkRandom));
                spawnRainParticle(origin, velocity, .13f + .20f * random(sparkRandom), .095f, 2.f);
            }
        }
    }
}

void updateRainParticles(float dt) {
    for (RainParticle& particle : rainParticles) {
        if (particle.life <= 0.0f) continue;
        particle.life -= dt;
        if (particle.life <= 0.0f) continue;
        particle.velocity.y -= 9.81f * dt;
        particle.velocity *= std::exp(-1.2f * dt);
        particle.position += particle.velocity * dt;
        if (particle.kind < 1.5f && particle.position.y < 0.02f) {
            particle.position.y = 0.02f;
            particle.velocity.y = std::abs(particle.velocity.y) * 0.15f;
            particle.velocity.x *= 0.7f;
            particle.velocity.z *= 0.7f;
        }
    }

    emitKerbSparks(dt);
    if (sceneWetness() < 0.02f || (!carsMoving && !Replay::active())) {
        sprayAccumulator.fill(0.0f);
        return;
    }

    for (int c = 0; c < CAR_COUNT; ++c) {
        const CarState& state = Replay::sceneCars()[c];
        float speed = std::abs(state.speed);
        if (speed < 8.3f) {
            sprayAccumulator[c] = 0.0f;
            continue;
        }
        sprayAccumulator[c] += dt * (speed - 8.0f) * 1.5f * sceneWetness() * (Graphics::preset().rainPercent / 100.f);
        int guard = 0;
        while (sprayAccumulator[c] >= 1.0f && guard++ < 8) {
            sprayAccumulator[c] -= 1.0f;
            int wheel = random01(rng) < 0.5f ? 2 : 3;
            glm::vec3 wheelPosition(state.wheelTransforms[wheel][3]);
            glm::vec3 forwardVec = glm::normalize(glm::vec3(state.renderPose[0][0], 0.0f, state.renderPose[0][2]));
            glm::vec3 rightVec = glm::normalize(glm::vec3(state.renderPose[2][0], 0.0f, state.renderPose[2][2]));
            float side = (wheel == 2) ? -1.0f : 1.0f;
            glm::vec3 velocity = -forwardVec * (2.0f + speed * 0.12f)
                               + rightVec * side * (0.5f + random01(rng) * 1.6f)
                               + glm::vec3(0.0f, 1.4f + random01(rng) * 1.6f, 0.0f);
            spawnRainParticle(wheelPosition + glm::vec3(0.0f, 0.15f, 0.0f) + rightVec * (side * 0.18f),
                              velocity, 0.45f + random01(rng) * 0.35f,
                              0.35f + random01(rng) * 0.4f, 1.0f);
        }
    }
}

void initSkybox() {
    const float vertices[] = {
        -1, -1, -1,  1, -1, -1,  1,  1, -1,  1,  1, -1, -1,  1, -1, -1, -1, -1,
        -1, -1,  1,  1, -1,  1,  1,  1,  1,  1,  1,  1, -1,  1,  1, -1, -1,  1,
        -1,  1,  1,  1,  1,  1,  1,  1, -1,  1,  1, -1, -1,  1, -1, -1,  1,  1,
        -1, -1, -1,  1, -1, -1,  1, -1,  1,  1, -1,  1, -1, -1,  1, -1, -1, -1,
        -1, -1, -1, -1,  1, -1, -1,  1,  1, -1,  1,  1, -1, -1,  1, -1, -1, -1,
         1, -1, -1,  1,  1, -1,  1,  1,  1,  1,  1,  1,  1, -1,  1,  1, -1, -1
    };

    glGenVertexArrays(1, &skyboxVAO);
    glGenBuffers(1, &skyboxVBO);
    glBindVertexArray(skyboxVAO);
    glBindBuffer(GL_ARRAY_BUFFER, skyboxVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
    glBindVertexArray(0);

    skyboxShader.useShaderProgram();
    skyboxProjectionLoc = glGetUniformLocation(skyboxShader.shaderProgram, "projection");
    skyboxViewLoc = glGetUniformLocation(skyboxShader.shaderProgram, "view");
    skySunDirLoc = glGetUniformLocation(skyboxShader.shaderProgram, "sunDir");
    skyMoonDirLoc = glGetUniformLocation(skyboxShader.shaderProgram, "moonDir");
    skyHorizonLoc = glGetUniformLocation(skyboxShader.shaderProgram, "horizonColor");
    skyMoonColorLoc = glGetUniformLocation(skyboxShader.shaderProgram, "moonColor");
    skyTimeLoc = glGetUniformLocation(skyboxShader.shaderProgram, "time");
    skyCloudTimeLoc = glGetUniformLocation(skyboxShader.shaderProgram, "cloudTime");
    skyStarRotationLoc = glGetUniformLocation(skyboxShader.shaderProgram, "starRotation");
    skyPollutionLoc = glGetUniformLocation(skyboxShader.shaderProgram, "lightPollution");
}

void drawFullscreenQuad() {
    glBindVertexArray(quadVAO);
    Performance::draw();
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
}

namespace {
gps::Shader ssaoShader, aoResolveShader, fogResolveShader;
gps::Shader lumaShader, exposureAdaptShader;
gps::Shader occlusionShader;
using QuerySet = std::array<GLuint, CAR_COUNT + TEAM_COUNT>;
QuerySet occlusionQueries[2]{}; // main and planar views
GLuint occlusionVAO = 0;
GLuint fogRows[2] = {}, fogRowFBO[4] = {};
int fogAtlasWidth = 1, fogAtlasHeight = 1;
GLuint fogResolveFBO = 0, fogNoise = 0;
GLuint reflectionFBO = 0, reflectionTex = 0, reflectionDepth = 0;
GLuint ambientTex = 0, aoFBO = 0, aoTex = 0, aoResolveFBO = 0;
constexpr GLenum opaqueTargets[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1,
                                    GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3};

void applyAmbientOcclusion() {
    glDisable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, aoFBO);
    glViewport(0, 0, (Graphics::width + 1) / 2, (Graphics::height + 1) / 2);
    ssaoShader.useShaderProgram();
    glUniform2i(ssaoShader.getUniformLocation("activeSize"), Graphics::width, Graphics::height);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
    glUniform1i(ssaoShader.getUniformLocation("depthTexture"), 0);
    glUniformMatrix4fv(ssaoShader.getUniformLocation("invProjection"), 1, GL_FALSE,
                       glm::value_ptr(glm::inverse(renderProjection)));
    glUniform1f(ssaoShader.getUniformLocation("focalPixels"), 0.5f * Graphics::height * renderProjection[1][1]);
    drawFullscreenQuad();

    // Only the HDR color is attached here, so depth and ambient are safe to sample.
    glBindFramebuffer(GL_FRAMEBUFFER, aoResolveFBO);
    glViewport(0, 0, Graphics::width, Graphics::height);
    aoResolveShader.useShaderProgram();
    glUniform2i(aoResolveShader.getUniformLocation("activeSize"), Graphics::width, Graphics::height);
    glUniform1i(aoResolveShader.getUniformLocation("depthTexture"), 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, aoTex);
    glUniform1i(aoResolveShader.getUniformLocation("aoTexture"), 1);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, ambientTex);
    glUniform1i(aoResolveShader.getUniformLocation("ambientTexture"), 2);
    glUniform1f(aoResolveShader.getUniformLocation("strength"), ssaoStrength);
    glUniform2f(aoResolveShader.getUniformLocation("depthParams"), renderProjection[3][2], renderProjection[2][2]);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
    glBlendFunc(GL_ONE, GL_ONE);
    drawFullscreenQuad();
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_FRAMEBUFFER, hdrFBO);
    glEnable(GL_DEPTH_TEST);
}
}

// Dynamic scaling uses the lower-left rectangle of fixed-capacity targets.
// Track history separately since its active rectangle can be a different size.
static int allocatedWidth = 0, allocatedHeight = 0;
static int allocatedNativeWidth = 0, allocatedNativeHeight = 0;
static glm::ivec2 historySize(1);
static GLuint taaDepthTex[2] = {0, 0};
static GLuint taauPrepFBO = 0;
static GLuint taauPrepBoxMinTex = 0, taauPrepBoxMaxTex = 0;
static GLuint postLdrFBO = 0, postLdrTex = 0;
static GLuint lumaFBO = 0, lumaTex = 0;
static GLuint exposureFBO[2] = {0, 0}, exposureTex[2] = {0, 0};
static int exposureWrite = 0;
static bool exposureReset = true;
static float currentFrameDt = 1.0f / 60.0f;
static glm::vec2 currentJitterPixels(0.0f);
static glm::mat4 currentBaseProjection(1.0f);
static glm::mat4 currentUnjitteredVP(1.0f);
static int capacityScale() {
    return Graphics::scaling.automatic ? Graphics::scaling.maximum : Graphics::scale;
}

void destroyPostProcessFBOs() {
    if (reflectionFBO) { glDeleteFramebuffers(1, &reflectionFBO); reflectionFBO = 0; }
    if (reflectionTex) { glDeleteTextures(1, &reflectionTex); reflectionTex = 0; }
    glDeleteFramebuffers(4, fogRowFBO);
    glDeleteTextures(2, fogRows);
    for (auto& fbo : fogRowFBO) fbo = 0;
    for (auto& tex : fogRows) tex = 0;
    if (fogResolveFBO) { glDeleteFramebuffers(1, &fogResolveFBO); fogResolveFBO = 0; }
    if (fogNoise) { glDeleteTextures(1, &fogNoise); fogNoise = 0; }
    if (reflectionDepth) { glDeleteTextures(1, &reflectionDepth); reflectionDepth = 0; }
    if (ambientTex) { glDeleteTextures(1, &ambientTex); ambientTex = 0; }
    if (aoFBO) { glDeleteFramebuffers(1, &aoFBO); aoFBO = 0; }
    if (aoTex) { glDeleteTextures(1, &aoTex); aoTex = 0; }
    if (aoResolveFBO) { glDeleteFramebuffers(1, &aoResolveFBO); aoResolveFBO = 0; }
    if (hdrFBO) { glDeleteFramebuffers(1, &hdrFBO); hdrFBO = 0; }
    if (hdrColorTex) { glDeleteTextures(1, &hdrColorTex); hdrColorTex = 0; }
    if (hdrBrightTex) { glDeleteTextures(1, &hdrBrightTex); hdrBrightTex = 0; }
    if (hdrVelocityTex) { glDeleteTextures(1, &hdrVelocityTex); hdrVelocityTex = 0; }
    if (hdrDepthTex) { glDeleteTextures(1, &hdrDepthTex); hdrDepthTex = 0; }
    if (ssrFBO) { glDeleteFramebuffers(1, &ssrFBO); ssrFBO = 0; }
    if (ssrTex) { glDeleteTextures(1, &ssrTex); ssrTex = 0; }
    for (int i = 0; i < 2; ++i) {
        if (taaFBO[i]) { glDeleteFramebuffers(1, &taaFBO[i]); taaFBO[i] = 0; }
        if (taaTex[i]) { glDeleteTextures(1, &taaTex[i]); taaTex[i] = 0; }
        if (taaDepthTex[i]) { glDeleteTextures(1, &taaDepthTex[i]); taaDepthTex[i] = 0; }
        if (blurFBO[i]) { glDeleteFramebuffers(1, &blurFBO[i]); blurFBO[i] = 0; }
        if (blurTex[i]) { glDeleteTextures(1, &blurTex[i]); blurTex[i] = 0; }
    }
    if (taauPrepFBO) { glDeleteFramebuffers(1, &taauPrepFBO); taauPrepFBO = 0; }
    if (taauPrepBoxMinTex) { glDeleteTextures(1, &taauPrepBoxMinTex); taauPrepBoxMinTex = 0; }
    if (taauPrepBoxMaxTex) { glDeleteTextures(1, &taauPrepBoxMaxTex); taauPrepBoxMaxTex = 0; }
    if (postLdrFBO) { glDeleteFramebuffers(1, &postLdrFBO); postLdrFBO = 0; }
    if (postLdrTex) { glDeleteTextures(1, &postLdrTex); postLdrTex = 0; }
    if (lumaFBO) { glDeleteFramebuffers(1, &lumaFBO); lumaFBO = 0; }
    if (lumaTex) { glDeleteTextures(1, &lumaTex); lumaTex = 0; }
    for (int i = 0; i < 2; ++i) {
        if (exposureFBO[i]) { glDeleteFramebuffers(1, &exposureFBO[i]); exposureFBO[i] = 0; }
        if (exposureTex[i]) { glDeleteTextures(1, &exposureTex[i]); exposureTex[i] = 0; }
    }
}

// shortcut: HDR targets are single-sample (no MSAA); TAA hides most edge aliasing.
void createPostProcessFBOs(int nativeWidth, int nativeHeight) {
    Graphics::resetTiming();
    allocatedNativeWidth = nativeWidth;
    allocatedNativeHeight = nativeHeight;
    const int width = allocatedWidth = Graphics::scaled(nativeWidth, capacityScale());
    const int height = allocatedHeight = Graphics::scaled(nativeHeight, capacityScale());
    allocatedQuality = Graphics::quality;
    Graphics::width = Graphics::scaled(nativeWidth, Graphics::scale);
    Graphics::height = Graphics::scaled(nativeHeight, Graphics::scale);
    destroyPostProcessFBOs();

    auto makeColorTarget = [](GLuint& fbo, GLuint& tex, int w, int h, const char* label, GLint format = GL_RGBA16F) {
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        checkFramebufferComplete(label);
    };

    glGenFramebuffers(1, &hdrFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, hdrFBO);

    glGenTextures(1, &hdrColorTex);
    glBindTexture(GL_TEXTURE_2D, hdrColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hdrColorTex, 0);

    glGenTextures(1, &hdrBrightTex);
    glBindTexture(GL_TEXTURE_2D, hdrBrightTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, hdrBrightTex, 0);

    glGenTextures(1, &hdrVelocityTex);
    glBindTexture(GL_TEXTURE_2D, hdrVelocityTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG16F, width, height, 0, GL_RG, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_2D, hdrVelocityTex, 0);

    glGenTextures(1, &hdrDepthTex);
    glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, hdrDepthTex, 0);

    glGenTextures(1, &ambientTex);
    glBindTexture(GL_TEXTURE_2D, ambientTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R11F_G11F_B10F, width, height, 0, GL_RGB, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT3, GL_TEXTURE_2D, ambientTex, 0);
    glDrawBuffers(4, opaqueTargets);
    checkFramebufferComplete("hdrFBO");

    makeColorTarget(aoFBO, aoTex, (width + 1) / 2, (height + 1) / 2, "aoFBO", GL_RG16F);
    glGenFramebuffers(1, &aoResolveFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, aoResolveFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hdrColorTex, 0);
    checkFramebufferComplete("aoResolveFBO");

    const int rw = Graphics::reflection(width), rh = Graphics::reflection(height);
    makeColorTarget(reflectionFBO, reflectionTex, rw, rh, "reflectionFBO");
    glGenTextures(1, &reflectionDepth);
    glBindTexture(GL_TEXTURE_2D, reflectionDepth);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, rw, rh, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, reflectionDepth, 0);
    checkFramebufferComplete("reflectionFBO with depth");

    makeColorTarget(ssrFBO, ssrTex, width, height, "ssrFBO");
    // Allocate temporal history at native output resolution so Temporal Upscaling
    // accumulates at full display detail and survives DRS scale changes without resizing.
    // Legacy TAA reuses the lower-left activeSize sub-rectangle of the same textures.
    for (int i = 0; i < 2; ++i) {
        makeColorTarget(taaFBO[i], taaTex[i], nativeWidth, nativeHeight, i == 0 ? "taaFBO[0]" : "taaFBO[1]");
        glGenTextures(1, &taaDepthTex[i]);
        glBindTexture(GL_TEXTURE_2D, taaDepthTex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, nativeWidth, nativeHeight, 0, GL_RED, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, taaDepthTex[i], 0);
        glDrawBuffers(2, opaqueTargets);
        checkFramebufferComplete(i == 0 ? "taaFBO[0] depth" : "taaFBO[1] depth");
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        const float farDepth[4] = {2000.0f, 0.0f, 0.0f, 0.0f};
        glClearBufferfv(GL_COLOR, 1, farDepth);
    }
    makeColorTarget(postLdrFBO, postLdrTex, nativeWidth, nativeHeight, "postLdrFBO", GL_RGB10_A2);

    // 64x64 log2-luminance downsample target with mipmaps + 1x1 eye-adaptation ping-pong FBOs.
    glGenFramebuffers(1, &lumaFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, lumaFBO);
    glGenTextures(1, &lumaTex);
    glBindTexture(GL_TEXTURE_2D, lumaTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG16F, 64, 64, 0, GL_RG, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_2D);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, lumaTex, 0);
    checkFramebufferComplete("lumaFBO");

    for (int i = 0; i < 2; ++i) {
        glGenFramebuffers(1, &exposureFBO[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, exposureFBO[i]);
        glGenTextures(1, &exposureTex[i]);
        glBindTexture(GL_TEXTURE_2D, exposureTex[i]);
        const float initialExp = 1.0f;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, 1, 1, 0, GL_RED, GL_FLOAT, &initialExp);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, exposureTex[i], 0);
        checkFramebufferComplete(i == 0 ? "exposureFBO[0]" : "exposureFBO[1]");
    }
    exposureWrite = 0;
    exposureReset = true;

    // Compact 2x GL_RGBA8 (8 bytes/pixel) render-resolution TAAU pre-pass FBO.
    glGenFramebuffers(1, &taauPrepFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, taauPrepFBO);
    auto makePrepAttachment = [&](GLuint& tex, GLenum attachment) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, GL_TEXTURE_2D, tex, 0);
    };
    makePrepAttachment(taauPrepBoxMinTex, GL_COLOR_ATTACHMENT0);
    makePrepAttachment(taauPrepBoxMaxTex, GL_COLOR_ATTACHMENT1);
    glDrawBuffers(2, opaqueTargets);
    checkFramebufferComplete("taauPrepFBO");
    // 32 logarithmic distance slices in four rows of eight layers, cell size depends on the preset.
    const int volWidth = Graphics::fogGrid(width);
    const int volHeight = Graphics::fogGrid(height);
    fogAtlasWidth = volWidth;
    fogAtlasHeight = volHeight;
    // GL 4.1 supports eight draw buffers. Alternate atlas rows between two
    // 16-layer arrays so each pass can read its predecessor without framebuffer feedback.
    glGenTextures(2, fogRows);
    for (GLuint tex : fogRows) {
        glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA16F, volWidth, volHeight, 16,
                     0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    glGenFramebuffers(4, fogRowFBO);
    for (int row = 0; row < 4; ++row) {
        glBindFramebuffer(GL_FRAMEBUFFER, fogRowFBO[row]);
        GLenum targets[8];
        for (int i = 0; i < 8; ++i) {
            targets[i] = GL_COLOR_ATTACHMENT0 + i;
            glFramebufferTextureLayer(GL_FRAMEBUFFER, targets[i], fogRows[row % 2],
                                      0, (row / 2) * 8 + i);
        }
        glDrawBuffers(8, targets);
        checkFramebufferComplete("integrated fog");
    }
    glGenFramebuffers(1, &fogResolveFBO);

    std::mt19937 randomFog(37);
    std::vector<GLubyte> noise(32 * 32 * 32);
    for (auto& sample : noise) sample = static_cast<GLubyte>(randomFog());
    glGenTextures(1, &fogNoise);
    glBindTexture(GL_TEXTURE_3D, fogNoise);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_R8, 32, 32, 32, 0, GL_RED, GL_UNSIGNED_BYTE, noise.data());
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_3D, 0);

    for (int i = 0; i < 2; ++i) {
        makeColorTarget(blurFBO[i], blurTex[i], (width + 1) / 2, (height + 1) / 2, i == 0 ? "blurFBO[0]" : "blurFBO[1]");
    }

    historySize = {Graphics::width, Graphics::height};
    taaWrite = 0;
    taaRead = 0;
    taaFirstFrame = true;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void initPostProcessQuad() {
    const float vertices[] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f, 1.0f
    };
    glGenVertexArrays(1, &quadVAO);
    glGenBuffers(1, &quadVBO);
    glBindVertexArray(quadVAO);
    glBindBuffer(GL_ARRAY_BUFFER, quadVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glBindVertexArray(0);
}

static void setLightUniforms(const gps::Shader& shader) {
    glUniform1f(shader.getUniformLocation("spotInnerCos"), std::cos(glm::radians(16.0f)));
    glUniform1f(shader.getUniformLocation("spotOuterCos"), std::cos(glm::radians(28.0f)));
    glm::vec3 lightDirection = currentLightDirection();
    glm::vec3 nightColor = moonColor;
    glm::vec3 dayColor = glm::vec3(1.0f, 0.94f, 0.82f) * 2.2f;
    glm::vec3 dirColor = glm::mix(nightColor, dayColor, dayFactor);
    if (!moonEnabled) dirColor = glm::vec3(0.0f);
    glUniform3fv(shader.getUniformLocation("dirLightDirection"), 1, glm::value_ptr(lightDirection));
    glUniform3fv(shader.getUniformLocation("dirLightColor"), 1, glm::value_ptr(dirColor));
    glm::vec3 ambient = glm::mix(glm::vec3(0.05f, 0.06f, 0.09f), glm::vec3(0.24f, 0.27f, 0.33f), dayFactor);
    glUniform3fv(shader.getUniformLocation("ambientColor"), 1, glm::value_ptr(ambient));

    const CarState& focus = Replay::sceneCars()[Replay::active() ? Replay::driver() : focusedCar];
    glm::vec3 forward = glm::normalize(glm::vec3(focus.renderPose[0][0], 0.0f, focus.renderPose[0][2]));
    glm::vec3 carPosition(focus.renderPose[3]);
    glm::vec3 spotPosition = carPosition + forward * (3.2f * focus.scale) + glm::vec3(0.0f, 0.8f * focus.scale, 0.0f);
    glm::vec3 spotColor = spotlightsEnabled ? glm::vec3(1.9f, 1.7f, 1.4f) : glm::vec3(0.0f);

    glUniform3fv(shader.getUniformLocation("spotLightPos"), 1, glm::value_ptr(spotPosition));
    glUniform3fv(shader.getUniformLocation("spotLightDirection"), 1, glm::value_ptr(forward));
    glUniform3fv(shader.getUniformLocation("spotLightColor"), 1, glm::value_ptr(spotColor));
}

// Light and integrate low-resolution rays, then resolve at each pixel's depth.
// A reflected ray starts at the asphalt: the main view covers the camera-to-road leg.
static void renderFog(const glm::mat4& invVP, const glm::vec3& eye, GLuint color,
                      const glm::vec4& mirrorPlane = glm::vec4(0.f)) {
    if (!fogEnabled || fogDensity <= 0.f) return;
    const bool mirror = color == reflectionTex;
    const int width = mirror ? Graphics::reflection(Graphics::width) : Graphics::width;
    const int height = mirror ? Graphics::reflection(Graphics::height) : Graphics::height;
    const int gridX = Graphics::fogGrid(width, mirror), gridY = Graphics::fogGrid(height, mirror);
    // Each row spans two bands (4 rows = 32 logarithmic slices to 1020 m).
    const int bandsPerRow = 2;
    glDisable(GL_DEPTH_TEST);
    glViewport(0, 0, gridX, gridY);
    auto& shader = volumetricShader;
    shader.useShaderProgram();
    setLightUniforms(shader);
    glUniform2i(shader.getUniformLocation("grid"), gridX, gridY);
    glUniformMatrix4fv(shader.getUniformLocation("invViewProjection"), 1, GL_FALSE, glm::value_ptr(invVP));
    glUniformMatrix4fv(shader.getUniformLocation("lightSpaceMatrix"), 1, GL_FALSE, glm::value_ptr(lightSpaceMatrix));
    glUniform3fv(shader.getUniformLocation("cameraPos"), 1, glm::value_ptr(eye));
    glUniform3fv(shader.getUniformLocation("fogColor"), 1, glm::value_ptr(currentFogColor()));
    glUniform1f(shader.getUniformLocation("density"), fogDensity * (1.f + 0.85f * sceneRain()));
    glUniform1f(shader.getUniformLocation("heightFalloff"), fogFalloff);
    glUniform1f(shader.getUniformLocation("variation"), fogVariation);
    glUniform1f(shader.getUniformLocation("drift"), cloudTime);
    glUniform1f(shader.getUniformLocation("shaftStrength"), lightShaftsEnabled ? lightShaftStrength : 0.f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, shadowMap);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_3D, fogNoise);
    glActiveTexture(GL_TEXTURE2);
    glUniform1i(shader.getUniformLocation("bandsPerRow"), bandsPerRow);
    const GLint rowLoc = shader.getUniformLocation("row");
    for (int row = 0; row < fogBands / bandsPerRow; ++row) {
        glBindFramebuffer(GL_FRAMEBUFFER, fogRowFBO[row]);
        glBindTexture(GL_TEXTURE_2D_ARRAY, fogRows[1 - row % 2]);
        glUniform1i(rowLoc, row);
        drawFullscreenQuad();
    }

    // Keep depth detached while sampling it. Preserve HDR alpha (planar coverage).
    glBindFramebuffer(GL_FRAMEBUFFER, fogResolveFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, 0, 0);
    glDrawBuffers(1, opaqueTargets);
    glViewport(0, 0, width, height);
    auto& resolve = fogResolveShader;
    resolve.useShaderProgram();
    glUniform2i(resolve.getUniformLocation("grid"), gridX, gridY);
    glUniform2f(resolve.getUniformLocation("invAtlasSize"),
                1.0f / float(std::max(fogAtlasWidth, 1)), 1.0f / float(std::max(fogAtlasHeight, 1)));
    glUniform1i(resolve.getUniformLocation("bandsPerRow"), bandsPerRow);
    glUniformMatrix4fv(resolve.getUniformLocation("invViewProjection"), 1, GL_FALSE, glm::value_ptr(invVP));
    glUniform4f(resolve.getUniformLocation("projUnproject"),
                1.0f / renderProjection[0][0], 1.0f / renderProjection[1][1],
                renderProjection[2][0] / renderProjection[0][0], renderProjection[2][1] / renderProjection[1][1]);
    glUniform2f(resolve.getUniformLocation("depthParams"),
                renderProjection[3][2], renderProjection[2][2]);
    glUniform3fv(resolve.getUniformLocation("cameraPos"), 1, glm::value_ptr(eye));
    glUniform4fv(resolve.getUniformLocation("mirrorPlane"), 1, glm::value_ptr(mirrorPlane));
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D_ARRAY, fogRows[0]);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D_ARRAY, fogRows[1]);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, mirror ? reflectionDepth : hdrDepthTex);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_ONE, GL_SRC_ALPHA, GL_ZERO, GL_ONE);
    drawFullscreenQuad();
    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (mirror) glEnable(GL_DEPTH_TEST);
}

void postProcess() {
    const bool resetMeter = exposureReset || taaFirstFrame;
    glDisable(GL_DEPTH_TEST);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glm::mat4 currentVP = renderProjection * view;
    glm::mat4 invVP = glm::inverse(currentVP);

    GLuint sceneTex = hdrColorTex;

    // Screen-space reflections on the wet surface.
    const float wetness = sceneWetness();
    if (ssrEnabled && wetness >= 0.02f) {
        Performance::pass(Performance::SSR);
        // Bloom overwrites this half-size RGBA16F target later in the frame.
        glBindFramebuffer(GL_FRAMEBUFFER, blurFBO[0]);
        glViewport(0, 0, (Graphics::width + 1) / 2, (Graphics::height + 1) / 2);
        ssrShader.useShaderProgram();
        glUniform2i(ssrShader.getUniformLocation("activeSize"), Graphics::width, Graphics::height);
        glUniformMatrix4fv(ssrShader.getUniformLocation("projection"), 1, GL_FALSE, glm::value_ptr(renderProjection));
        glUniform3fv(ssrShader.getUniformLocation("skyColor"), 1, glm::value_ptr(currentFogColor()));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneTex);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
        drawFullscreenQuad();

        glBindFramebuffer(GL_FRAMEBUFFER, ssrFBO);
        glViewport(0, 0, Graphics::width, Graphics::height);
        ssrResolveShader.useShaderProgram();
        glUniform2i(ssrResolveShader.getUniformLocation("activeSize"), Graphics::width, Graphics::height);
        glUniform2f(ssrResolveShader.getUniformLocation("depthParams"), renderProjection[3][2], renderProjection[2][2]);
        glUniform1f(ssrResolveShader.getUniformLocation("wetness"), wetness);
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, blurTex[0]);
        drawFullscreenQuad();
        glActiveTexture(GL_TEXTURE0);
        sceneTex = ssrTex;
    }

    if (fogEnabled && fogDensity > 0.f) Performance::pass(Performance::Fog);
    renderFog(invVP, myCamera.getPosition(), sceneTex);

    // Temporal upscaling (native resolution) or legacy TAA fallback (render resolution).
    static bool taaHistoryValid = false;
    static Graphics::Upscaler lastUpscaler = Graphics::Upscaler::Temporal;
    if (Graphics::upscaler != lastUpscaler) {
        taaHistoryValid = false;
        lastUpscaler = Graphics::upscaler;
    }
    glm::ivec2 sceneSize(Graphics::width, Graphics::height);
    if (taaEnabled) {
        Performance::pass(Performance::TAA);
        int write = taaWrite;
        glBindFramebuffer(GL_FRAMEBUFFER, taaFBO[write]);
        if (Graphics::upscaler == Graphics::Upscaler::Temporal) {
            // Use the compact 2x GL_RGBA8 render-resolution pre-pass when upscaling <=82%
            // (saves ~0.24-0.48 ms at 60-75% scale). Above 82%, single-pass avoids extra MRT traffic.
            const bool usePrep = Graphics::width * 100 <= fbWidth * 82;
            if (usePrep) {
                glBindFramebuffer(GL_FRAMEBUFFER, taauPrepFBO);
                glDrawBuffers(2, opaqueTargets);
                glViewport(0, 0, Graphics::width, Graphics::height);
                taauPrepShader.useShaderProgram();
                glUniform2i(taauPrepShader.getUniformLocation("activeSize"), Graphics::width, Graphics::height);
                glUniform2i(taauPrepShader.getUniformLocation("outputSize"), fbWidth, fbHeight);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, sceneTex);
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
                glActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_2D, hdrVelocityTex);
                glActiveTexture(GL_TEXTURE3);
                glBindTexture(GL_TEXTURE_2D, hdrBrightTex);
                drawFullscreenQuad();
            }

            glBindFramebuffer(GL_FRAMEBUFFER, taaFBO[write]);
            glDrawBuffers(2, opaqueTargets);
            glViewport(0, 0, fbWidth, fbHeight);
            gps::Shader& activeTaau = usePrep ? taauShader : taauDirectShader;
            activeTaau.useShaderProgram();
            glUniform2i(activeTaau.getUniformLocation("activeSize"), Graphics::width, Graphics::height);
            glUniform2i(activeTaau.getUniformLocation("outputSize"), fbWidth, fbHeight);
            glUniform2fv(activeTaau.getUniformLocation("jitterOffset"), 1, glm::value_ptr(currentJitterPixels));
            glUniform1f(activeTaau.getUniformLocation("historyValid"), (!taaFirstFrame && taaHistoryValid) ? 1.0f : 0.0f);
            const bool resized = taaHistoryValid && historySize != glm::ivec2(Graphics::width, Graphics::height);
            glUniform1f(activeTaau.getUniformLocation("scaleChanged"), resized ? 1.0f : 0.0f);
            glUniform2f(activeTaau.getUniformLocation("depthParams"),
                        currentBaseProjection[3][2], currentBaseProjection[2][2]);
            glUniformMatrix4fv(activeTaau.getUniformLocation("invUnjitteredVP"), 1, GL_FALSE,
                               glm::value_ptr(glm::inverse(currentUnjitteredVP)));
            glUniformMatrix4fv(activeTaau.getUniformLocation("prevUnjitteredVP"), 1, GL_FALSE,
                               glm::value_ptr(prevUnjitteredVP));
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, sceneTex);
            if (usePrep) {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, taauPrepBoxMinTex);
                glActiveTexture(GL_TEXTURE2);
                glBindTexture(GL_TEXTURE_2D, taauPrepBoxMaxTex);
            } else {
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, hdrBrightTex);
            }
            glActiveTexture(GL_TEXTURE3);
            glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
            glActiveTexture(GL_TEXTURE4);
            glBindTexture(GL_TEXTURE_2D, hdrVelocityTex);
            glActiveTexture(GL_TEXTURE5);
            glBindTexture(GL_TEXTURE_2D, taaTex[1 - write]);
            glActiveTexture(GL_TEXTURE6);
            glBindTexture(GL_TEXTURE_2D, taaDepthTex[1 - write]);
            drawFullscreenQuad();
            sceneSize = {fbWidth, fbHeight};
        } else {
            glDrawBuffer(GL_COLOR_ATTACHMENT0);
            glViewport(0, 0, Graphics::width, Graphics::height);
            taaShader.useShaderProgram();
            glUniform2i(taaShader.getUniformLocation("activeSize"), Graphics::width, Graphics::height);
            glUniformMatrix4fv(taaInvViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(invVP));
            glUniformMatrix4fv(taaPrevViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(prevViewProjection));
            glUniform2i(taaShader.getUniformLocation("historySize"), historySize.x, historySize.y);
            const bool resized = historySize != glm::ivec2(Graphics::width, Graphics::height);
            const float historyWeight = resized ? 0.75f : 0.9f;
            glUniform1f(taaBlendLoc, (!taaFirstFrame && taaHistoryValid) ? historyWeight : 0.0f);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, sceneTex);
            glUniform1i(taaCurrentLoc, 0);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, taaTex[1 - write]);
            glUniform1i(taaHistoryLoc, 1);
            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
            glUniform1i(taaDepthLoc, 2);
            glActiveTexture(GL_TEXTURE3);
            glBindTexture(GL_TEXTURE_2D, hdrVelocityTex);
            glUniform1i(taaVelocityLoc, 3);
            drawFullscreenQuad();
        }
        taaRead = write;
        taaWrite = 1 - write;
        sceneTex = taaTex[taaRead];
        taaHistoryValid = true;
    } else {
        taaHistoryValid = false;
    }
    historySize = {Graphics::width, Graphics::height};
    taaFirstFrame = false;

    // Bloom.
    GLuint bloomSrc = hdrBrightTex;
    if (bloomEnabled && bloomStrength > 0.0f) {
        Performance::pass(Performance::Bloom);
        glViewport(0, 0, (Graphics::width + 1) / 2, (Graphics::height + 1) / 2);
        blurShader.useShaderProgram();
        glUniform2i(blurShader.getUniformLocation("activeSize"), Graphics::width, Graphics::height);
        glActiveTexture(GL_TEXTURE0);
        glUniform1i(blurImageLoc, 0);
        for (int axis = 0; axis < 2; ++axis) {
            glBindFramebuffer(GL_FRAMEBUFFER, blurFBO[axis]);
            glUniform1i(blurHorizontalLoc, axis == 0);
            glBindTexture(GL_TEXTURE_2D, bloomSrc);
            drawFullscreenQuad();
            bloomSrc = blurTex[axis];
        }
    }

    Performance::pass(Performance::Composite);
    // GPU eye adaptation: 64x64 log2-luminance mipmap pyramid -> 1x1 smooth exposure target.
    GLuint adaptedExposureTex = exposureTex[1 - exposureWrite];
    if (autoExposureEnabled) {
        glBindFramebuffer(GL_FRAMEBUFFER, lumaFBO);
        glViewport(0, 0, 64, 64);
        lumaShader.useShaderProgram();
        glUniform2i(lumaShader.getUniformLocation("sceneSize"), sceneSize.x, sceneSize.y);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneTex);
        drawFullscreenQuad();

        glBindTexture(GL_TEXTURE_2D, lumaTex);
        glGenerateMipmap(GL_TEXTURE_2D);

        int expWrite = exposureWrite;
        glBindFramebuffer(GL_FRAMEBUFFER, exposureFBO[expWrite]);
        glViewport(0, 0, 1, 1);
        exposureAdaptShader.useShaderProgram();
        glUniform1f(exposureAdaptShader.getUniformLocation("dt"), currentFrameDt);
        glUniform1f(exposureAdaptShader.getUniformLocation("reset"), resetMeter ? 1.0f : 0.0f);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, lumaTex);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, exposureTex[1 - expWrite]);
        drawFullscreenQuad();

        adaptedExposureTex = exposureTex[expWrite];
        exposureWrite = 1 - expWrite;
        exposureReset = false;
    } else {
        exposureReset = true;
    }

    // Composite: adaptive 1/3/5/8-tap motion blur, bloom and ACES tone mapping.
    // Route through compact 32-bit GL_RGB10_A2 postLdrFBO only when CAS sharpening is enabled.
    const bool useCas = Graphics::sharpening > 0.001f;
    glBindFramebuffer(GL_FRAMEBUFFER, useCas ? postLdrFBO : 0);
    glViewport(0, 0, fbWidth, fbHeight);
    glDisable(GL_FRAMEBUFFER_SRGB);

    postShader.useShaderProgram();
    glUniform2i(postShader.getUniformLocation("activeSize"), Graphics::width, Graphics::height);
    glUniform2i(postShader.getUniformLocation("sceneSize"), sceneSize.x, sceneSize.y);
    glUniform2i(postShader.getUniformLocation("outputSize"), fbWidth, fbHeight);
    glUniform1f(postExposureLoc, exposure);
    glUniform1f(postShader.getUniformLocation("autoExposure"), autoExposureEnabled ? 1.0f : 0.0f);
    glUniform1f(postBloomStrengthLoc, bloomEnabled ? bloomStrength : 0.0f);
    glUniform1f(postMotionBlurLoc, motionBlurStrength);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneTex);
    glUniform1i(postSceneLoc, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, bloomSrc);
    glUniform1i(postBloomLoc, 1);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, hdrVelocityTex);
    glUniform1i(postVelocityLoc, 4);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D, adaptedExposureTex);
    drawFullscreenQuad();

    if (useCas) {
        Performance::pass(Performance::CAS);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, fbWidth, fbHeight);
        casShader.useShaderProgram();
        glUniform2i(casShader.getUniformLocation("outputSize"), fbWidth, fbHeight);
        glUniform1f(casShader.getUniformLocation("sharpness"), Graphics::sharpening);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, postLdrTex);
        drawFullscreenQuad();
    }

    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_FRAMEBUFFER_SRGB);
    glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
    glm::vec3 clearColor = currentFogColor();
    glClearColor(clearColor.r, clearColor.g, clearColor.b, 1.0f);
}

void renderSkybox(const glm::mat4& cameraView) {
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    skyboxShader.useShaderProgram();
    glm::mat4 skyboxView = glm::mat4(glm::mat3(cameraView));
    glUniformMatrix4fv(skyboxProjectionLoc, 1, GL_FALSE, glm::value_ptr(renderProjection));
    glUniformMatrix4fv(skyboxViewLoc, 1, GL_FALSE, glm::value_ptr(skyboxView));
    glUniform3fv(skySunDirLoc, 1, glm::value_ptr(sunDirection));
    glUniform3fv(skyMoonDirLoc, 1, glm::value_ptr(moonDirToSky));
    glm::vec3 horizon = currentFogColor();
    glUniform3fv(skyHorizonLoc, 1, glm::value_ptr(horizon));
    glUniform3fv(skyMoonColorLoc, 1, glm::value_ptr(moonColor));
    glUniform1f(skyTimeLoc, Performance::animationTime());
    glUniform1f(skyCloudTimeLoc, cloudTime);
    glUniform1f(skyStarRotationLoc, sceneSkyHour() / 24.0f * 6.2831853f);
    glUniform1f(skyPollutionLoc, 1.0f);

    glBindVertexArray(skyboxVAO);
    Performance::draw();
    glDrawArrays(GL_TRIANGLES, 0, 36);
    glBindVertexArray(0);

    glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
}

void updateRain(float dt) {
    glm::vec3 cam = myCamera.getPosition();
    float time = Performance::animationTime();
    glm::vec3 wind(std::sin(time * 0.7f) * 4.0f, 0.0f, std::cos(time * 0.5f) * 2.5f);

    const GLsizeiptr bufferBytes = (GLsizeiptr)(rainVertices.size() * sizeof(float));
    glBindBuffer(GL_ARRAY_BUFFER, rainVBO);
    // Orphan previous buffer storage and map directly to avoid an extra CPU copy
    glBufferData(GL_ARRAY_BUFFER, bufferBytes, nullptr, GL_STREAM_DRAW);
    float* dst = (float*)glMapBufferRange(GL_ARRAY_BUFFER, 0, bufferBytes,
                                          GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    float* out = dst ? dst : rainVertices.data();

    for (int i = 0; i < RAIN_COUNT * Graphics::preset().rainPercent / 100; ++i) {
        glm::vec3& drop = rainDrops[i];
        drop.y -= rainSpeeds[i] * dt;
        drop.x += wind.x * dt * 0.5f;
        drop.z += wind.z * dt * 0.5f;
        bool outOfRange = std::abs(drop.x - cam.x) > 55.0f || std::abs(drop.z - cam.z) > 55.0f;
        if (drop.y <= 0.0f) {
            float dx = drop.x - cam.x;
            float dz = drop.z - cam.z;
            if (dx * dx + dz * dz < 30.0f * 30.0f && random01(rng) < 0.18f * sceneRain()) {
                spawnRainParticle(glm::vec3(drop.x, 0.03f, drop.z),
                                  glm::vec3((random01(rng) - 0.5f) * 1.2f,
                                            0.6f + random01(rng) * 1.0f,
                                            (random01(rng) - 0.5f) * 1.2f),
                                  0.16f + random01(rng) * 0.12f,
                                  0.10f + random01(rng) * 0.14f, 0.0f);
            }
        }
        if (drop.y <= 0.0f || outOfRange) {
            drop = glm::vec3(cam.x + (random01(rng) * 2.0f - 1.0f) * 55.0f,
                             20.0f + random01(rng) * 45.0f,
                             cam.z + (random01(rng) * 2.0f - 1.0f) * 55.0f);
        }

        float* v = &out[i * 6];
        v[0] = drop.x;        v[1] = drop.y;        v[2] = drop.z;
        v[3] = drop.x - 0.3f + wind.x * 0.2f;
        v[4] = drop.y - 2.4f;
        v[5] = drop.z - 0.1f + wind.z * 0.2f;
    }

    if (dst) {
        glUnmapBuffer(GL_ARRAY_BUFFER);
    } else {
        glBufferSubData(GL_ARRAY_BUFFER, 0, bufferBytes, rainVertices.data());
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void initOpenGLState() {
    glClearColor(fogColor.r, fogColor.g, fogColor.b, 1.0f);
    glViewport(0, 0, myWindow.getWindowDimensions().width, myWindow.getWindowDimensions().height);
    glEnable(GL_FRAMEBUFFER_SRGB);
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glEnable(GL_MULTISAMPLE);
}

void destroyOcclusionResources() {
    glDeleteSamplers(1, &shadowComparison);
    shadowComparison = 0;
    glDeleteTextures(1, &rubberMap);
    rubberMap = 0;
    resetRubber = true;
    for (auto& queries : occlusionQueries) {
        glDeleteQueries(queries.size(), queries.data());
        queries.fill(0);
    }
    glDeleteVertexArrays(1, &occlusionVAO);
    occlusionVAO = 0;
    if (fadeShader.shaderProgram) { glDeleteProgram(fadeShader.shaderProgram); fadeShader.shaderProgram = 0; }
    if (zPrepassShader.shaderProgram) { glDeleteProgram(zPrepassShader.shaderProgram); zPrepassShader.shaderProgram = 0; }
    if (zPrepassFadeShader.shaderProgram) { glDeleteProgram(zPrepassFadeShader.shaderProgram); zPrepassFadeShader.shaderProgram = 0; }
    if (occlusionShader.shaderProgram) glDeleteProgram(occlusionShader.shaderProgram);
    occlusionShader.shaderProgram = 0;
}

void initShaders() {
    occlusionShader.loadShader("shaders/occlusion.vert", "shaders/depth.frag");
    glGenVertexArrays(1, &occlusionVAO);
    for (auto& queries : occlusionQueries) glGenQueries(queries.size(), queries.data());
    sceneShader.loadShader("shaders/scene.vert", "shaders/scene.frag");
    fadeShader.loadShader("shaders/scene.vert", "shaders/scene.frag", "#define LOD_FADE");
    zPrepassShader.loadShader("shaders/zprepass.vert", "shaders/zprepass.frag");
    zPrepassFadeShader.loadShader("shaders/zprepass.vert", "shaders/zprepass.frag", "#define LOD_FADE");
    depthShader.loadShader("shaders/depth.vert", "shaders/depth.frag");
    rainShader.loadShader("shaders/rain.vert", "shaders/rain.frag");
    rainParticleShader.loadShader("shaders/particles.vert", "shaders/particles.frag");
    skyboxShader.loadShader("shaders/skybox.vert", "shaders/skybox.frag");
    blurShader.loadShader("shaders/blur.vert", "shaders/blur.frag");
    ssaoShader.loadShader("shaders/postprocess.vert", "shaders/ssao.frag");
    aoResolveShader.loadShader("shaders/postprocess.vert", "shaders/ssao_resolve.frag");
    ssrResolveShader.loadShader("shaders/postprocess.vert", "shaders/ssr_resolve.frag");
    ssrShader.loadShader("shaders/postprocess.vert", "shaders/ssr.frag");
    taaShader.loadShader("shaders/postprocess.vert", "shaders/taa.frag");
    taauPrepShader.loadShader("shaders/postprocess.vert", "shaders/taau_prep.frag");
    taauShader.loadShader("shaders/postprocess.vert", "shaders/taau.frag");
    taauDirectShader.loadShader("shaders/postprocess.vert", "shaders/taau.frag", "#define TAAU_DIRECT");
    casShader.loadShader("shaders/postprocess.vert", "shaders/cas.frag");
    lumaShader.loadShader("shaders/postprocess.vert", "shaders/luma_downsample.frag");
    exposureAdaptShader.loadShader("shaders/postprocess.vert", "shaders/exposure_adapt.frag");
    fogResolveShader.loadShader("shaders/postprocess.vert", "shaders/fog_resolve.frag");
    volumetricShader.loadShader("shaders/postprocess.vert", "shaders/volumetric.frag");
    postShader.loadShader("shaders/postprocess.vert", "shaders/postprocess.frag");
    racingLineShader.loadShader("shaders/racing_line.vert", "shaders/racing_line.frag");
}

void initUniforms() {
    initRoughnessMap();
    initDetailNormalMap();
    regular.init(sceneShader);
    fading.init(fadeShader);
    zRegular.init(zPrepassShader);
    zFading.init(zPrepassFadeShader);

    rainShader.useShaderProgram();
    rainViewProjectionLoc = glGetUniformLocation(rainShader.shaderProgram, "viewProjection");

    rainParticleShader.useShaderProgram();
    rainParticleViewProjectionLoc = glGetUniformLocation(rainParticleShader.shaderProgram, "viewProjection");

    blurShader.useShaderProgram();
    blurImageLoc = glGetUniformLocation(blurShader.shaderProgram, "image");
    blurHorizontalLoc = glGetUniformLocation(blurShader.shaderProgram, "horizontal");

    for (auto* shader : {&ssrShader, &ssrResolveShader}) {
        shader->useShaderProgram();
        glUniform1i(shader->getUniformLocation("sceneTexture"), 0);
        glUniform1i(shader->getUniformLocation("depthTexture"), 1);
    }
    ssrResolveShader.useShaderProgram();
    glUniform1i(ssrResolveShader.getUniformLocation("traceTexture"), 2);

    taaShader.useShaderProgram();
    taaCurrentLoc = glGetUniformLocation(taaShader.shaderProgram, "currentTexture");
    taaHistoryLoc = glGetUniformLocation(taaShader.shaderProgram, "historyTexture");
    taaDepthLoc = glGetUniformLocation(taaShader.shaderProgram, "depthTexture");
    taaVelocityLoc = glGetUniformLocation(taaShader.shaderProgram, "velocityTexture");
    taaInvViewProjectionLoc = glGetUniformLocation(taaShader.shaderProgram, "invViewProjection");
    taaPrevViewProjectionLoc = glGetUniformLocation(taaShader.shaderProgram, "prevViewProjection");
    taaBlendLoc = glGetUniformLocation(taaShader.shaderProgram, "blend");

    taauPrepShader.useShaderProgram();
    glUniform1i(taauPrepShader.getUniformLocation("currentTexture"), 0);
    glUniform1i(taauPrepShader.getUniformLocation("depthTexture"), 1);
    glUniform1i(taauPrepShader.getUniformLocation("velocityTexture"), 2);
    glUniform1i(taauPrepShader.getUniformLocation("reactiveTexture"), 3);

    for (auto* shader : {&taauShader, &taauDirectShader}) {
        shader->useShaderProgram();
        glUniform1i(shader->getUniformLocation("currentTexture"), 0);
        glUniform1i(shader->getUniformLocation("depthTexture"), 3);
        glUniform1i(shader->getUniformLocation("velocityTexture"), 4);
        glUniform1i(shader->getUniformLocation("historyTexture"), 5);
        glUniform1i(shader->getUniformLocation("prevDepthTexture"), 6);
    }
    taauShader.useShaderProgram();
    glUniform1i(taauShader.getUniformLocation("prepBoxMinTexture"), 1);
    glUniform1i(taauShader.getUniformLocation("prepBoxMaxTexture"), 2);
    taauDirectShader.useShaderProgram();
    glUniform1i(taauDirectShader.getUniformLocation("reactiveTexture"), 1);

    casShader.useShaderProgram();
    glUniform1i(casShader.getUniformLocation("image"), 0);

    lumaShader.useShaderProgram();
    glUniform1i(lumaShader.getUniformLocation("sceneTexture"), 0);

    exposureAdaptShader.useShaderProgram();
    glUniform1i(exposureAdaptShader.getUniformLocation("lumaTexture"), 0);
    glUniform1i(exposureAdaptShader.getUniformLocation("prevExposureTexture"), 1);

    volumetricShader.useShaderProgram();
    glUniform1i(volumetricShader.getUniformLocation("shadowMap"), 0);
    glUniform1i(volumetricShader.getUniformLocation("noiseVolume"), 1);
    glUniform2i(volumetricShader.getUniformLocation("tileGrid"), LIGHT_TILE_X, LIGHT_TILE_Y);
    glUniform1i(volumetricShader.getUniformLocation("maxTileLights"), MAX_TILE_LIGHTS);
    for (size_t i = 0; i < lightBuffers.size(); ++i)
        glUniform1i(volumetricShader.getUniformLocation(lightBuffers[i].uniform), firstLightTextureUnit + int(i));
    glUniform1i(volumetricShader.getUniformLocation("previous"), 2);
    fogResolveShader.useShaderProgram();
    glUniform1i(fogResolveShader.getUniformLocation("depthTexture"), 0);
    glUniform1i(fogResolveShader.getUniformLocation("evenRows"), 1);
    glUniform1i(fogResolveShader.getUniformLocation("oddRows"), 2);

    postShader.useShaderProgram();
    postSceneLoc = glGetUniformLocation(postShader.shaderProgram, "sceneTexture");
    postBloomLoc = glGetUniformLocation(postShader.shaderProgram, "bloomTexture");
    postExposureLoc = glGetUniformLocation(postShader.shaderProgram, "exposure");
    postBloomStrengthLoc = glGetUniformLocation(postShader.shaderProgram, "bloomStrength");
    postDepthLoc = glGetUniformLocation(postShader.shaderProgram, "depthTexture");
    postVelocityLoc = glGetUniformLocation(postShader.shaderProgram, "velocityTexture");
    postInvViewProjectionLoc = glGetUniformLocation(postShader.shaderProgram, "invViewProjection");
    postPrevViewProjectionLoc = glGetUniformLocation(postShader.shaderProgram, "prevViewProjection");
    postMotionBlurLoc = glGetUniformLocation(postShader.shaderProgram, "motionBlur");
    glUniform1i(postSceneLoc, 0);
    glUniform1i(postBloomLoc, 1);
    glUniform1i(postDepthLoc, 3);
    glUniform1i(postVelocityLoc, 4);
    glUniform1i(postShader.getUniformLocation("exposureTexture"), 5);

    updateProjection(myWindow.getWindowDimensions().width, myWindow.getWindowDimensions().height);
}

namespace {
using RigidGroup = std::array<glm::mat4, 4>;
// Compact visible instances together with their previous poses. Each group
// stays inside its car or team occlusion query and shares a single material.
struct VisibleGroup {
    RigidGroup pose, previous;
    std::array<int,4> source{};
    int count = 0;
    VisibleGroup(const gps::Model3D& model, const glm::mat4& vp, const RigidGroup& transforms,
                 const RigidGroup* history, gps::CullingStats& stats) {
        const unsigned triangles = model.triangles();
        stats.totalTriangles += transforms.size() * triangles;
        for (size_t i = 0; i < transforms.size(); ++i) {
            if (frustumCullingEnabled && !gps::Frustum(vp * transforms[i]).intersects(model.localBounds())) continue;
            source[count] = int(i);
            pose[count] = transforms[i];
            previous[count] = history ? (*history)[i] : transforms[i];
            ++count;
        }
        stats.submittedTriangles += count * triangles;
        stats.models += count;
    }
};
}

void renderShadowPass() {
    glViewport(0, 0, allocatedShadowSize, allocatedShadowSize);
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFBO);
    glClear(GL_DEPTH_BUFFER_BIT);

    depthShader.useShaderProgram();
    glUniformMatrix4fv(depthLightSpaceLoc, 1, GL_FALSE, glm::value_ptr(lightSpaceMatrix));

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 4.0f);
    glCullFace(GL_FRONT);
    gps::CullingStats shadowStats;
    auto drawDepth = [&shadowStats](gps::Model3D& model, const glm::mat4& transform) {
        glUniformMatrix4fv(depthModelLoc, 1, GL_FALSE, glm::value_ptr(transform));
        const gps::Frustum frustum(lightSpaceMatrix * transform);
        model.Draw(depthShader, frustumCullingEnabled ? &frustum : nullptr, shadowStats);
    };
    auto drawDepthGroup = [&](gps::Model3D& model, const RigidGroup& transforms) {
        VisibleGroup group(model, lightSpaceMatrix, transforms, nullptr, shadowStats);
        if (!group.count) return;
        glUniformMatrix4fv(depthModelLoc, group.count, GL_FALSE, glm::value_ptr(group.pose[0]));
        model.DrawInstanced(depthShader, group.count);
    };
    for (const auto& asset : sceneAssets) {
        drawDepth(asset->model, asset->transform);
    }
    if (showSafetyCar()) drawDepth(paceCarAsset->model,sceneSafetyCarPose());
    for (int i = 0; i < TEAM_COUNT; ++i) {
        glm::mat4 box = glm::translate(glm::mat4(1), glm::vec3(pitStations[i].x,0,0));
        std::array<glm::mat4,4> crew;
        computePitMechanicTransforms(i,crew);
        drawDepth(pitBoxAsset->model, box);
        drawDepthGroup(pitMechanicAsset->model, crew);
    }
    if (circuitCatalog()[selectedCircuit].pineForest && pineTrees[0] && !pineInstances.empty()) {
        glUniformMatrix4fv(depthModelLoc, 1, GL_FALSE, glm::value_ptr(pineTrees[0]->transform));
        glUniform1i(depthUseInstancingLoc, 1);
        cullPines(lightSpaceMatrix, true);
        drawPines(depthShader, visiblePines);
        glUniform1i(depthUseInstancingLoc, 0);
    }
    for (int c = 0; c < CAR_COUNT; ++c) {
        if (Replay::sceneCars()[c].retired) continue;
        if (scenePhase() == SessionPhase::Qualifying && c != selectedDriver) continue;
        const CarState& state = Replay::sceneCars()[c];
        int liv = std::clamp(state.liveryIndex, 0, (int)carBodies.size() - 1);
        if (carBodies[liv]) drawDepth(carLevels[c].dominant() == 2 ? reducedBody->model : carBodies[liv]->model, state.bodyTransform);
        if (state.frontWingDamage < 1.f && carFrontWings[liv]) drawDepth(carFrontWings[liv]->model, state.bodyTransform);
        if (carHelmets[liv]) drawDepth(carHelmets[liv]->model, state.bodyTransform);
        if (carDrsFlaps[liv]) drawDepth(carDrsFlaps[liv]->model, state.drsTransform);
        const int level = carLevels[c].dominant();
        if (level) drawDepthGroup(wheelModel(level, 0), state.wheelTransforms);
        else for (int i = 0; i < 4; ++i) drawDepth(wheelModel(0, i), state.wheelTransforms[i]);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glCullFace(GL_BACK);

    // Double-sided objects (billboards, trees, crowd) - render without culling
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 4.0f);
    if (crowdAsset && circuitCatalog()[selectedCircuit].localScenery.empty()) drawDepth(crowdModel(crowdLevels[0].dominant()), crowdAsset->transform);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);

    glPolygonMode(GL_FRONT_AND_BACK, polygonMode);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, Graphics::width, Graphics::height);
}

void renderRain() {
    rainShader.useShaderProgram();
    glm::mat4 viewProjection = renderProjection * view;
    glUniformMatrix4fv(rainViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(viewProjection));

    glBindVertexArray(rainVAO);
    glEnable(GL_BLEND);
    glBlendFunci(0, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBlendFunci(1, GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
    Performance::draw();
    glDrawArrays(GL_LINES, 0, 2 * static_cast<int>(RAIN_COUNT * Graphics::preset().rainPercent / 100 * sceneRain()));
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
}

void renderRainParticles() {
    static std::vector<float> data;
    data.clear();
    data.reserve(MAX_RAIN_PARTICLES * 6);

    for (const RainParticle& particle : rainParticles) {
        if (particle.life <= 0.0f) continue;
        float lifeRatio = glm::clamp(particle.life / std::max(particle.maxLife, 0.001f), 0.0f, 1.0f);
        data.push_back(particle.position.x);
        data.push_back(particle.position.y);
        data.push_back(particle.position.z);
        data.push_back(particle.size);
        data.push_back(lifeRatio);
        data.push_back(particle.kind);
    }

    if (data.empty()) return;
    int count = (int)(data.size() / 6);

    rainParticleShader.useShaderProgram();
    glm::mat4 viewProjection = renderProjection * view;
    glUniform1f(rainParticleShader.getUniformLocation("renderScale"), Graphics::scale / 100.f);
    glUniformMatrix4fv(rainParticleViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(viewProjection));

    glBindVertexArray(rainParticleVAO);
    glBindBuffer(GL_ARRAY_BUFFER, rainParticleVBO);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(data.size() * sizeof(float)), data.data(), GL_STREAM_DRAW);

    glEnable(GL_PROGRAM_POINT_SIZE);
    glEnable(GL_BLEND);
    glBlendFunci(0, GL_SRC_ALPHA, GL_ONE);
    glBlendFuncSeparatei(1, GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
    Performance::draw();
    glDrawArrays(GL_POINTS, 0, count);
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glDisable(GL_PROGRAM_POINT_SIZE);
    glBindVertexArray(0);
}

RacingLineMesh buildRacingLine(const CarState& car, float wetness) {
    constexpr float spacing = 2.5f;
    constexpr float startAhead = 4.0f;
    float start = static_cast<float>(car.timing.splineT * lapLength) + startAhead;
    float grip = tireGrip(car, wetness);
    float speed = groundSpeed(car);
    float maxSpeed = DRIVE_MAX_SPEED * std::sqrt(grip);
    if (car.rules.drsActive) maxSpeed /= std::sqrt(DRS_DRAG_FACTOR);
    float brake = DRIVE_BRAKE * grip * 0.83f;
    std::array<float, RACING_LINE_POINTS> curvature, speedLimit;

    for (int i = 0; i < RACING_LINE_POINTS; ++i) {
        float distance = start + i * spacing;
        curvature[i] = pathCurvature(distance - 4.5f, 9.0f);
        float cornerSpeed = std::sqrt(DRIVE_LATERAL_LIMIT * grip / std::max(0.0001f, std::abs(curvature[i])));
        speedLimit[i] = std::min(maxSpeed, cornerSpeed);
    }

    // Work back from each corner so its braking zone begins on the preceding straight.
    for (int i = RACING_LINE_POINTS - 2; i >= 0; --i) {
        float next = speedLimit[i + 1];
        speedLimit[i] = std::min(speedLimit[i], std::sqrt(next * next + 2.0f * brake * spacing));
    }

    RacingLineMesh mesh;
    const glm::vec3 green(0.06f, 0.89f, 0.29f), yellow(0.99f, 0.72f, 0.06f), red(1.0f, 0.11f, 0.06f);
    for (int i = 0; i < RACING_LINE_POINTS; ++i) {
        glm::vec3 tangent;
        glm::vec3 position = lanePoint(start + i * spacing, -1.65f * std::tanh(85.0f * curvature[i]), &tangent);
        position.y += 0.043f;
        glm::vec3 halfWidth = 0.30f * glm::vec3(-tangent.z, 0.0f, tangent.x);
        float ratio = speed / std::max(1.0f, speedLimit[i]);
        glm::vec3 color = glm::mix(green, yellow, glm::smoothstep(0.78f, 0.96f, ratio));
        color = glm::mix(color, red, glm::smoothstep(0.99f, 1.13f, ratio));
        float fade = 1.0f - glm::smoothstep(38.0f, static_cast<float>(RACING_LINE_POINTS - 1), static_cast<float>(i));
        glm::vec4 tint(color, 0.58f * fade);
        mesh[2 * i] = {position - halfWidth, tint};
        mesh[2 * i + 1] = {position + halfWidth, tint};
    }
    return mesh;
}

void initRacingLine() {
    racingLineViewProjectionLoc = glGetUniformLocation(racingLineShader.shaderProgram, "viewProjection");
    glGenVertexArrays(1, &racingLineVAO);
    glGenBuffers(1, &racingLineVBO);
    glBindVertexArray(racingLineVAO);
    glBindBuffer(GL_ARRAY_BUFFER, racingLineVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(RacingLineMesh), nullptr, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(RacingLineVertex),
                          reinterpret_cast<const void*>(offsetof(RacingLineVertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(RacingLineVertex),
                          reinterpret_cast<const void*>(offsetof(RacingLineVertex, color)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void renderRacingLine() {
    if (Replay::active() || !driveMode || !showRacingLine || lapLength <= 0.0f || isPitting(cars[focusedCar])) return;

    RacingLineMesh mesh = buildRacingLine(cars[focusedCar], sceneWetness());
    racingLineShader.useShaderProgram();
    glm::mat4 viewProjection = renderProjection * view;
    glUniformMatrix4fv(racingLineViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(viewProjection));
    glBindVertexArray(racingLineVAO);
    glBindBuffer(GL_ARRAY_BUFFER, racingLineVBO);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(mesh), mesh.data());

    // Blend over road color while accumulating TAAU reactivity into hdrBrightTex.a without altering bloom RGB.
    const GLenum drawBuffers[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, drawBuffers);
    glEnable(GL_BLEND);
    glBlendFunci(0, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBlendFunci(1, GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.0f, -1.0f);
    Performance::draw();
    glDrawArrays(GL_TRIANGLE_STRIP, 0, static_cast<GLsizei>(mesh.size()));
    glDisable(GL_POLYGON_OFFSET_FILL);
    glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

namespace {
glm::vec4 roadPlane(const glm::vec3& eye) {
    // The flat circuit meshes sit 2 cm above the ground. On elevated roads,
    // project world up onto the plane perpendicular to the local path tangent.
    if (!hasElevation) return glm::vec4(0.f, 1.f, 0.f, -0.02f);
    glm::vec3 tangent;
    glm::vec3 point = samplePath(nearestSplineDistance(eye), tangent);
    glm::vec3 normal = glm::normalize(glm::vec3(0, 1, 0) - tangent * tangent.y);
    return glm::vec4(normal, -glm::dot(normal, point));
}

gps::Bounds carBounds(const CarState& car) {
    const int liv = std::clamp(car.liveryIndex, 0, int(carBodies.size()) - 1);
    gps::Bounds bounds;
    for (const auto* part : {carBodies[liv].get(), carFrontWings[liv].get(), carHelmets[liv].get()})
        if (part) bounds.include(part->model.localBounds(), car.bodyTransform);
    if (carDrsFlaps[liv]) bounds.include(carDrsFlaps[liv]->model.localBounds(), car.drsTransform);
    for (int i = 0; i < 4; ++i)
        bounds.include(carWheels[i]->model.localBounds(), car.wheelTransforms[i]);
    return bounds;
}

bool opaqueCar(int c) {
    return !Replay::sceneCars()[c].retired &&
           (scenePhase() != SessionPhase::Qualifying || c == selectedDriver);
}

using PitCrew = std::array<glm::mat4, 4>;

// Test all candidates against the current view's opaque scenery before consuming
// any results. Only draw commands are conditional, so motion history stays current.
QuerySet testOcclusion(const glm::mat4& vp, bool mirrored,
                       const std::array<PitCrew, TEAM_COUNT>& crews, gps::CullingStats& stats) {
    QuerySet active{};
    if (!occlusionCullingEnabled || polygonMode != GL_FILL) return active;

    const gps::Frustum frustum(vp);
    const auto& nearPlane = frustum.planes[4];
    // Nearby cars and crews are usually visible. Avoid large proxy draws and
    // never test a box clipped by the near plane (e.g. the cockpit).
    const float minimumDistance = 60.f * glm::length(glm::vec3(nearPlane));
    auto test = [&](int slot, gps::Bounds box) {
        if (glm::any(glm::greaterThan(box.low, box.high))) return;
        box.low -= glm::vec3(0.05f);
        box.high += glm::vec3(0.05f);
        if (!frustum.intersects(box)) return;
        const glm::vec3 nearest = glm::mix(box.low, box.high,
            glm::lessThan(glm::vec3(nearPlane), glm::vec3(0)));
        if (glm::dot(nearPlane, glm::vec4(nearest, 1.f)) <= minimumDistance) return;

        if (!stats.occlusionTests) {
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            glDepthMask(GL_FALSE);
            glDisable(GL_CULL_FACE);
            glDepthFunc(GL_LEQUAL);
            occlusionShader.useShaderProgram();
            glUniformMatrix4fv(occlusionShader.getUniformLocation("viewProjection"), 1, GL_FALSE, glm::value_ptr(vp));
            glBindVertexArray(occlusionVAO);
        }
        ++stats.occlusionTests;
        active[slot] = occlusionQueries[mirrored][slot];
        glUniform3fv(occlusionShader.getUniformLocation("boxMin"), 1, glm::value_ptr(box.low));
        glUniform3fv(occlusionShader.getUniformLocation("boxMax"), 1, glm::value_ptr(box.high));
        glBeginQuery(GL_ANY_SAMPLES_PASSED, active[slot]);
        Performance::draw();
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 14);
        glEndQuery(GL_ANY_SAMPLES_PASSED);
    };
    for (int i = 0; i < TEAM_COUNT; ++i) {
        gps::Bounds bounds;
        for (const auto& pose : crews[i])
            bounds.include(pitMechanicAsset->model.localBounds(), pose);
        test(CAR_COUNT + i, bounds);
    }
    for (int c = 0; c < CAR_COUNT; ++c)
        if (opaqueCar(c)) test(c, carBounds(Replay::sceneCars()[c]));

    if (stats.occlusionTests) {
        glBindVertexArray(0);
        glDepthFunc(GL_LESS);
        glEnable(GL_CULL_FACE);
        glDepthMask(GL_TRUE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        sceneShader.useShaderProgram();
    }
    return active;
}

// The mirror shares the opaque geometry, but only the main view advances motion history.
void renderWorld(const glm::mat4& cameraView, const glm::vec3& eye, const glm::mat4& currUnjitteredVP,
                 bool mirrored, float reflectionStrength, const glm::vec4& clipPlane = glm::vec4(0.f)) {
    static std::array<glm::mat4, CAR_COUNT> prevCarBody{}, prevCarDrs{};
    static std::array<std::array<glm::mat4, 4>, CAR_COUNT> prevCarWheels{};
    static std::array<bool, CAR_COUNT> prevCarValid{};
    static glm::mat4 prevSafetyCar(1.0f);
    static bool prevSafetyCarValid = false;
    static std::array<std::array<glm::mat4, 4>, TEAM_COUNT> prevPitCrew{};
    static bool prevPitCrewValid = false;
    static glm::mat4 prevCrowdTransform(1.0f);
    static bool prevCrowdValid = false;

    if (!mirrored && taaFirstFrame) {
        prevUnjitteredVP = currUnjitteredVP;
        prevCarValid.fill(false);
        prevSafetyCarValid = false;
        prevPitCrewValid = false;
        prevCrowdValid = false;
    }

    const glm::mat4 viewProjection = renderProjection * cameraView;
    gps::CullingStats stats;
    // Omit the forest from wet asphalt reflections, including its instance upload.
    if (!mirrored) cullPines(viewProjection, false);
    updateLighting(cameraView);

    const int width = mirrored ? Graphics::reflection(Graphics::width) : Graphics::width;
    const int height = mirrored ? Graphics::reflection(Graphics::height) : Graphics::height;
    glBindFramebuffer(GL_FRAMEBUFFER, mirrored ? reflectionFBO : hdrFBO);
    const bool useAO = ssaoEnabled && ssaoStrength > 0.f && polygonMode == GL_FILL;
    if (mirrored) glDrawBuffer(GL_COLOR_ATTACHMENT0);
    else glDrawBuffers(useAO ? 4 : 3, opaqueTargets);
    glViewport(0, 0, width, height);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const float zero4[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    if (!mirrored) {
        glClearBufferfv(GL_COLOR, 1, zero4); // Clear bloom RGB and TAAU reactive mask (.a).
        glClearBufferfv(GL_COLOR, 2, zero4);
    }

    std::array<PitCrew, TEAM_COUNT> crews;
    for (int i = 0; i < TEAM_COUNT; ++i) computePitMechanicTransforms(i, crews[i]);

    const bool hasCrowd = crowdAsset && circuitCatalog()[selectedCircuit].localScenery.empty();
    const float timeNow = Performance::animationTime();
    glm::mat4 crowdTransform(1.0f);
    if (hasCrowd) {
        float sway = 0.015f * sinf(timeNow * 2.3f) + 0.008f * sinf(timeNow * 3.7f);
        float twist = 0.003f * sinf(timeNow * 1.9f) + 0.002f * cosf(timeNow * 2.8f);
        crowdTransform = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, sway, 0.0f))
                       * glm::rotate(glm::mat4(1.0f), twist, glm::vec3(0.0f, 1.0f, 0.0f));
    }
    const bool hasFadingPines = !mirrored && visiblePineCount > 0 &&
        std::any_of(fadingPines.begin(), fadingPines.end(), [](const auto& b) { return !b.empty(); });

    // Run Z-prepass on the main view only (planar reflections are half-res and vertex-bound).
    // Pre-populate depth with foreground cars, pit structures, track and buildings while skipping
    // flat background ground, distant pine instances, and high-vertex spectator crowds.
    const bool useZPrepass = !mirrored && zPrepassEnabled && polygonMode == GL_FILL;
    QuerySet queries{};

    if (useZPrepass) {
        gps::CullingStats zStats;
        glDrawBuffer(GL_NONE);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);

        ZPrepassUniforms* zu = &zRegular;
        bool zFadeReady = false;
        auto bindZView = [&]() {
            zu->shader->useShaderProgram();
            glUniformMatrix4fv(zu->projectionLoc, 1, GL_FALSE, glm::value_ptr(renderProjection));
            glUniformMatrix4fv(zu->viewLoc, 1, GL_FALSE, glm::value_ptr(cameraView));
            glUniform4fv(zu->reflectionPlaneLoc, 1, glm::value_ptr(clipPlane));
            glUniform1i(zu->useInstancingLoc, 0);
        };
        bindZView();
        auto beginZFade = [&]() {
            zu = &zFading;
            if (!zFadeReady) {
                bindZView();
                zFadeReady = true;
            } else {
                zPrepassFadeShader.useShaderProgram();
            }
        };
        auto endZFade = [&]() {
            zu = &zRegular;
            zPrepassShader.useShaderProgram();
        };
        auto drawZ = [&](gps::Model3D& model, const glm::mat4& transform) {
            glUniformMatrix4fv(zu->modelLoc, 1, GL_FALSE, glm::value_ptr(transform));
            const gps::Frustum frustum(viewProjection * transform);
            model.Draw(*zu->shader, frustumCullingEnabled ? &frustum : nullptr, zStats);
        };
        auto drawZGroup = [&](gps::Model3D& model, const RigidGroup& poses) {
            VisibleGroup group(model, viewProjection, poses, nullptr, zStats);
            if (!group.count) return;
            glUniformMatrix4fv(zu->modelLoc, group.count, GL_FALSE, glm::value_ptr(group.pose[0]));
            model.DrawInstanced(*zu->shader, group.count);
        };
        auto drawZDetail = [&](const gps::DetailTransition& lod, auto draw) {
            if (!lod.fading()) {
                draw(lod.dominant());
                return;
            }
            beginZFade();
            glUniform1f(zu->lodFadeLoc, -lod.targetMask());
            draw(lod.from);
            glUniform1f(zu->lodFadeLoc, lod.targetMask());
            draw(lod.target);
            endZFade();
        };

        // Stage A: Track, buildings, barriers and pit boxes populate depth as primary occluders.
        for (const auto& asset : sceneAssets) {
            if (asset->name == "ground") continue;
            drawZ(asset->model, asset->transform);
        }
        for (int i = 0; i < TEAM_COUNT; ++i) {
            glm::mat4 box = glm::translate(glm::mat4(1), glm::vec3(pitStations[i].x, 0, 0));
            drawZ(pitBoxAsset->model, box);
        }

        // Issue occlusion queries early against Stage A depth so results are ready before shading.
        queries = testOcclusion(viewProjection, false, crews, stats);
        if (stats.occlusionTests) {
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            zRegular.shader->useShaderProgram();
        }

        // Stage B: Foreground cars and pit mechanics write depth to reject road/building overdraw.
        if (showSafetyCar()) drawZ(paceCarAsset->model, sceneSafetyCarPose());
        for (int i = 0; i < TEAM_COUNT; ++i) {
            const GLuint query = queries[CAR_COUNT + i];
            if (query) glBeginConditionalRender(query, GL_QUERY_NO_WAIT);
            drawZGroup(pitMechanicAsset->model, crews[i]);
            if (query) glEndConditionalRender();
        }
        for (int c = 0; c < CAR_COUNT; ++c) {
            if (!opaqueCar(c)) continue;
            if (queries[c]) glBeginConditionalRender(queries[c], GL_QUERY_NO_WAIT);
            const CarState& state = Replay::sceneCars()[c];
            int liv = std::clamp(state.liveryIndex, 0, (int)carBodies.size() - 1);
            if (carBodies[liv]) {
                auto& body = carBodies[liv]->model;
                auto drawBody = [&](int level) {
                    drawZ(level == 2 ? reducedBody->model : body, state.bodyTransform);
                };
                if (carLevels[c].from == 2 || carLevels[c].target == 2) drawZDetail(carLevels[c], drawBody);
                else drawBody(0);
            }
            if (state.frontWingDamage < 1.f && carFrontWings[liv])
                drawZ(carFrontWings[liv]->model, state.bodyTransform);
            if (carHelmets[liv] && (Replay::active() || c != focusedCar || followView != FollowView::Cockpit))
                drawZ(carHelmets[liv]->model, state.bodyTransform);
            if (carDrsFlaps[liv])
                drawZ(carDrsFlaps[liv]->model, state.drsTransform);
            drawZDetail(carLevels[c], [&](int level) {
                if (level) {
                    drawZGroup(wheelModel(level, 0), state.wheelTransforms);
                    return;
                }
                for (int i = 0; i < 4; ++i)
                    drawZ(wheelModel(level, i), state.wheelTransforms[i]);
            });
            if (queries[c]) glEndConditionalRender();
        }

        // Shade with GL_LEQUAL + depth writes enabled so pre-passed surfaces reject occluded
        // fragments via Early-Z while un-prepassed background meshes (pines, crowd, ground)
        // still test against and populate final scene depth.
        glDrawBuffers(useAO ? 4 : 3, opaqueTargets);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LEQUAL);
    }

    SceneUniforms* u = &regular;
    bool fadeReady = false;
    float alpha = 1.f;
    auto bindView = [&]() {
        u->shader->useShaderProgram();
        glUniformMatrix4fv(u->projectionLoc, 1, GL_FALSE, glm::value_ptr(renderProjection));
        glUniformMatrix4fv(u->viewLoc, 1, GL_FALSE, glm::value_ptr(cameraView));
        glUniformMatrix4fv(u->currUnjitteredVPLoc, 1, GL_FALSE, glm::value_ptr(currUnjitteredVP));
        glUniformMatrix4fv(u->prevUnjitteredVPLoc, 1, GL_FALSE, glm::value_ptr(prevUnjitteredVP));
        glUniform3fv(u->viewPosLoc, 1, glm::value_ptr(eye));
        glUniform1i(u->flatShadingLoc, flatShading ? 1 : 0);
        glUniformMatrix4fv(u->lightSpaceMatrixLoc, 1, GL_FALSE, glm::value_ptr(lightSpaceMatrix));
        glm::vec3 sceneFog = currentFogColor();
        glUniform3fv(u->fogColorLoc, 1, glm::value_ptr(sceneFog));
        glUniform1f(u->wetnessLoc, sceneWetness());
        glUniform2i(u->sceneTileGridLoc, LIGHT_TILE_X, LIGHT_TILE_Y);
        glUniform2f(u->sceneTilePixelSizeLoc, (float)width / LIGHT_TILE_X, (float)height / LIGHT_TILE_Y);
        const float mipBias = (!mirrored && taaEnabled) ? Graphics::textureMipBias(Graphics::width, fbWidth) : 0.0f;
        glUniform1f(u->textureMipBiasLoc, mipBias);
        glUniform1f(u->textureGradScaleLoc, std::exp2(mipBias));
        setLightUniforms(*u->shader);
    };
    bindView();
    if (!mirrored) {
        // Only the regular program draws asphalt. Pack visible nearby cars.
        static_assert(CAR_COUNT <= 20, "Match contact array size in scene.frag");
        std::array<glm::vec4, CAR_COUNT> centres, axes;
        int n = 0;
        for (int c = 0; c < CAR_COUNT; ++c) {
            if (!opaqueCar(c)) continue;
            const auto& car = Replay::sceneCars()[c];
            const glm::vec3 centre(car.renderPose[3]);
            float distance = glm::length(centre - eye);
            if (distance >= 85.f || car.scale <= 0.f) continue;
            centres[n] = glm::vec4(centre, 1.f / car.scale);
            axes[n++] = glm::vec4(glm::vec3(car.renderPose[0]), 1.f - glm::smoothstep(50.f, 85.f, distance));
        }
        glUniform1i(u->shader->getUniformLocation("contactCount"), n);
        if (n) {
            glUniform4fv(u->shader->getUniformLocation("contactCentre[0]"), n, glm::value_ptr(centres[0]));
            glUniform4fv(u->shader->getUniformLocation("contactAxis[0]"), n, glm::value_ptr(axes[0]));
        }
    }
    auto beginFade = [&]() {
        u = &fading;
        if (!fadeReady) {
            bindView();
            fadeReady = true;
        } else {
            fadeShader.useShaderProgram();
        }
        glUniform1f(u->objectAlphaLoc, alpha);
    };
    auto endFade = [&]() {
        u = &regular;
        sceneShader.useShaderProgram();
    };

    glActiveTexture(GL_TEXTURE0 + reflectionUnit);
    glBindTexture(GL_TEXTURE_2D, reflectionStrength > 0.f ? reflectionTex : 0);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, roughnessMap);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D, detailNormalMap);
    glActiveTexture(GL_TEXTURE8);
    glBindSampler(8, shadowComparison);
    glBindTexture(GL_TEXTURE_2D, shadowMap);
    glActiveTexture(GL_TEXTURE0);

    gps::Mesh::resetMaterialBindings();
    SceneUniforms* lastProgram = nullptr;
    Surface lastSurface = Surface::Plain;
    float lastParallax = 0;
    auto drawLit = [&](gps::Model3D& model, const glm::mat4& transform, const glm::vec3& accent, float accentMix, float parallax,
                      const glm::vec3& emissive = glm::vec3(0.0f), const glm::mat4* prevTransform = nullptr,
                      Surface surface = Surface::Plain, const gps::Model3D* material = nullptr,
                      const VisibleGroup* group = nullptr, bool cachedCull = false) {
        const int count = group ? group->count : 1;
        const glm::mat4* poses = group ? group->pose.data() : &transform;
        const glm::mat4* previous = group ? group->previous.data() : (prevTransform ? prevTransform : poses);
        std::array<glm::mat3, 4> normals;
        for (int i = 0; i < count; ++i)
            normals[i] = glm::transpose(glm::inverse(glm::mat3(poses[i])));
        glUniformMatrix4fv(u->modelLoc, count, GL_FALSE, glm::value_ptr(poses[0]));
        glUniformMatrix4fv(u->prevModelLoc, count, GL_FALSE, glm::value_ptr(previous[0]));
        glUniformMatrix3fv(u->normalMatrixLoc, count, GL_FALSE, glm::value_ptr(normals[0]));
        glUniform3fv(u->accentColorLoc, 1, glm::value_ptr(accent));
        glUniform1f(u->accentMixLoc, accentMix);
        glUniform3fv(u->emissiveColorLoc, 1, glm::value_ptr(emissive));
        if (lastProgram != u || surface != lastSurface || parallax != lastParallax) {
            lastProgram = u;
            lastSurface = surface;
            lastParallax = parallax;
            glUniform1f(u->parallaxStrengthLoc, parallaxEnabled ? parallax : 0.0f);
            const bool road = surface == Surface::Asphalt && lapLength > 0;
            const bool monaco = road && monacoRoad();
            glUniform2f(u->shader->getUniformLocation("roadUVScale"),
                        road ? (monaco ? 6.f / 3340.f : 6.f / lapLength) : 0.f, monaco ? 1.f : 0.f);
            glUniform1f(u->reflectionStrengthLoc, surface == Surface::Asphalt ? reflectionStrength : 0.f);
            glUniform1i(u->roughnessSurfaceLoc, surface == Surface::Matte || roughnessMappingEnabled
                        ? static_cast<int>(surface) : 0);
            glUniform2f(u->clearCoatLoc, clearCoatEnabled && surface == Surface::Paint ? clearCoatStrength : 0.f,
                        clearCoatRoughness);
            // UV repeats and slope strength for each material.
            if (normalMappingEnabled && surface == Surface::Asphalt)
                glUniform3f(u->normalDetailLoc, 3.0f, 7.0f, 0.38f);
            else if (normalMappingEnabled && surface == Surface::Paint)
                glUniform3f(u->normalDetailLoc, 1.0f, 1.0f, 0.075f);
            else
                glUniform3f(u->normalDetailLoc, 0, 0, 0);
        }
        if (group) {
            model.DrawInstanced(*u->shader, count);
            return;
        }
        const unsigned before = stats.submittedTriangles;
        if (cachedCull) {
            model.DrawCached(*u->shader, stats, material);
        } else {
            const gps::Frustum frustum(viewProjection * transform);
            model.Draw(*u->shader, frustumCullingEnabled ? &frustum : nullptr, stats, material);
        }
        if (stats.submittedTriangles != before) ++stats.models;
    };
    auto wheelVisuals = [&](const CarState& car, int wheel, const VisibleGroup* group) {
        glm::vec4 wear(0.f), heat(0.f);
        for (int j = 0; j < (group ? group->count : 1); ++j) {
            const int w = group ? group->source[j] : wheel;
            wear[j] = car.tires[w].wear;
            heat[j] = car.brakeHeat[w];
        }
        glUniform4fv(u->shader->getUniformLocation("brakeHeat"), 1, glm::value_ptr(heat));
        glUniform4fv(u->shader->getUniformLocation("tyreWear"), 1, glm::value_ptr(wear));
    };
    auto drawGroup = [&](gps::Model3D& model, const RigidGroup& poses, const RigidGroup* history,
                        const glm::vec3& color, float mix, const CarState* wheels = nullptr) {
        VisibleGroup group(model, viewProjection, poses, history, stats);
        if (wheels && group.count) wheelVisuals(*wheels, 0, &group);
        if (group.count)
            drawLit(model, group.pose[0], color, mix, 0, glm::vec3(0), nullptr, Surface::Plain, nullptr, &group);
    };
    SceneAsset* deferredGround = nullptr;
    for (const auto& asset : sceneAssets) {
        if (mirrored && asset->surface == Surface::Asphalt) continue;
        if (useZPrepass && asset->name == "ground") {
            deferredGround = asset.get();
            continue;
        }
        drawLit(asset->model, asset->transform, glm::vec3(1), 0, asset->relief ? 0.03f : 0.f,
                asset->name == "tunnel_lights" ? glm::vec3(3.f, 2.45f, 1.65f) : glm::vec3(0), nullptr,
                asset->surface, nullptr, nullptr, useZPrepass);
    }
    if (!useZPrepass) queries = testOcclusion(viewProjection, mirrored, crews, stats);
    if (showSafetyCar()) {
        const double clock = Replay::active() ? Replay::scene().raceClock : raceTime;
        float beacon = std::fmod(clock, .48) < .24 ? 4.f : .2f;
        glm::mat4 scPose = sceneSafetyCarPose();
        drawLit(paceCarAsset->model, scPose, glm::vec3(.72f), .2f, 0, glm::vec3(beacon, .4f*beacon, .01f),
                prevSafetyCarValid ? &prevSafetyCar : &scPose, Surface::Paint);
        if (!mirrored) {
            prevSafetyCar = scPose;
            prevSafetyCarValid = true;
        }
    } else if (!mirrored) {
        prevSafetyCarValid = false;
    }
    for (int i = 0; i < TEAM_COUNT; ++i) {
        glm::mat4 box = glm::translate(glm::mat4(1), glm::vec3(pitStations[i].x,0,0));
        const auto& crew = crews[i];
        drawLit(pitBoxAsset->model, box, TEAMS[i].crewColor, .35f, 0, currentPitSignalColor(i));
        const GLuint query = queries[CAR_COUNT + i];
        if (query) glBeginConditionalRender(query, GL_QUERY_NO_WAIT);
        drawGroup(pitMechanicAsset->model, crew, prevPitCrewValid ? &prevPitCrew[i] : nullptr,
                  TEAMS[i].crewColor, .65f);
        if (!mirrored) prevPitCrew[i] = crew;
        if (query) glEndConditionalRender();
    }
    if (!mirrored) prevPitCrewValid = true;
    if (!mirrored && visiblePineCount > 0) {
        lastProgram = nullptr;
        auto drawBatch = [&](const PineBatches& batches, bool upload) {
            glUniform1f(u->parallaxStrengthLoc, 0.f);
            glm::mat3 normalMatrix = glm::mat3(glm::transpose(glm::inverse(pineTrees[0]->transform)));
            glUniformMatrix4fv(u->modelLoc, 1, GL_FALSE, glm::value_ptr(pineTrees[0]->transform));
            glUniformMatrix4fv(u->prevModelLoc, 1, GL_FALSE, glm::value_ptr(pineTrees[0]->transform));
            glUniformMatrix3fv(u->normalMatrixLoc, 1, GL_FALSE, glm::value_ptr(normalMatrix));
            glUniform3fv(u->accentColorLoc, 1, glm::value_ptr(glm::vec3(1.0f)));
            glUniform1f(u->accentMixLoc, 0.0f);
            glUniform3fv(u->emissiveColorLoc, 1, glm::value_ptr(glm::vec3(0.0f)));
            glUniform1i(u->sceneUseInstancingLoc, 1);
            glUniform3f(u->normalDetailLoc, 0, 0, 0);
            glUniform1i(u->roughnessSurfaceLoc, static_cast<int>(Surface::Matte));
            glUniform1f(u->reflectionStrengthLoc, 0.f);
            glUniform2f(u->shader->getUniformLocation("roadUVScale"), 0.f, 0.f);
            glUniform2f(u->clearCoatLoc, 0.f, 0.f);
            drawPines(*u->shader, batches, upload);
            glUniform1i(u->sceneUseInstancingLoc, 0);
        };
        drawBatch(visiblePines, true);
        if (hasFadingPines) {
            beginFade();
            drawBatch(fadingPines, true);
            endFade();
        }
    }

    // Complementary masks retain opaque depth and velocity writes. Secondary
    // passes need only the dominant mesh. Shared parts are drawn just once.
    auto drawDetail = [&](const gps::DetailTransition& lod, auto draw) {
        if (mirrored || !lod.fading()) {
            draw(lod.dominant());
            return;
        }
        beginFade();
        glUniform1f(u->lodFadeLoc, -lod.targetMask());
        draw(lod.from);
        glUniform1f(u->lodFadeLoc, lod.targetMask());
        draw(lod.target);
        endFade();
    };

    // Animated crowd: subtle vertical oscillation + slight rotation (applause/enthusiasm)
    if (hasCrowd) {
        glm::mat4 prevCrowd = prevCrowdValid ? prevCrowdTransform : crowdTransform;
        drawDetail(crowdLevels[0], [&](int level) {
            drawLit(crowdModel(level), crowdTransform, glm::vec3(1), 0, 0, glm::vec3(0), &prevCrowd);
        });
        for (size_t i = 0; i < cornerCrowds.size(); ++i) {
            const auto& stand = cornerCrowds[i];
            const float distance = glm::distance(eye, glm::vec3(stand[3]));
            if (distance < 280.f) {
                glm::mat4 prevStandCrowd = stand * prevCrowd;
                auto drawStand = [&](int level) {
                    drawLit(crowdModel(level), stand * crowdTransform, glm::vec3(1), 0, 0, glm::vec3(0), &prevStandCrowd);
                };
                const auto& lod = crowdLevels[i + 1];
                if (!mirrored && lodEnabled && smoothLod && polygonMode == GL_FILL && distance > 260.f) {
                    beginFade();
                    glUniform1f(u->lodFadeLoc, (280.f - distance) / 20.f);
                    drawStand(lod.dominant());
                    endFade();
                } else {
                    drawDetail(lod, drawStand);
                }
            }
        }
        if (!mirrored) {
            prevCrowdTransform = crowdTransform;
            prevCrowdValid = true;
        }
    }

    glUniform1f(u->objectAlphaLoc, 1.0f);
    auto drawCar = [&](int c, bool ghost) {
        const CarState& state = Replay::sceneCars()[c];
        int liv = std::clamp(state.liveryIndex, 0, (int)carBodies.size() - 1);
        glm::vec3 carPos(state.renderPose[3]);
        bool rainOrPitLight = !ghost && ((sceneRain() > 0.06f || sceneWetness() > 0.15f) || state.pitStopActive || isInsidePitLane(carPos));
        glm::vec3 rainLightEmissive(0.0f);
        if (rainOrPitLight) {
            float strobePhase = std::fmod(timeNow * 3.8f + c * 0.23f, 1.0f);
            float strobe = (strobePhase < 0.20f || (strobePhase > 0.30f && strobePhase < 0.50f)) ? 1.0f : 0.12f;
            rainLightEmissive = glm::vec3(6.2f, 0.16f, 0.05f) * strobe;
        }
        const glm::mat4* prevBodyPtr = (!ghost && prevCarValid[c]) ? &prevCarBody[c] : nullptr;
        const glm::mat4* prevDrsPtr = (!ghost && prevCarValid[c]) ? &prevCarDrs[c] : nullptr;
        if (carBodies[liv]) {
            auto& body = carBodies[liv]->model;
            auto drawBody = [&](int level) {
                drawLit(level == 2 ? reducedBody->model : body, state.bodyTransform, state.accentColor,
                        state.accentMix, 0.f, rainLightEmissive, prevBodyPtr, Surface::Paint, &body);
            };
            if (carLevels[c].from == 2 || carLevels[c].target == 2) drawDetail(carLevels[c], drawBody);
            else drawBody(0);
        }
        if (state.frontWingDamage < 1.f && carFrontWings[liv])
            drawLit(carFrontWings[liv]->model, state.bodyTransform, state.accentColor, state.accentMix, 0.0f, glm::vec3(0.0f), prevBodyPtr, Surface::Paint);
        if (carHelmets[liv] && (mirrored || Replay::active() || c != focusedCar || followView != FollowView::Cockpit)) {
            drawLit(carHelmets[liv]->model, state.bodyTransform, state.helmetAccentColor, state.helmetAccentMix, 0.0f, glm::vec3(0.0f), prevBodyPtr);
        }
        if (carDrsFlaps[liv]) {
            drawLit(carDrsFlaps[liv]->model, state.drsTransform, state.accentColor, state.accentMix, 0.0f, glm::vec3(0.0f), prevDrsPtr, Surface::Paint);
        }
        const glm::vec3& tireColor = TIRE_COMPOUNDS[state.tireCompound].color;
        drawDetail(carLevels[c], [&](int level) {
            if (level) {
                drawGroup(wheelModel(level, 0), state.wheelTransforms,
                          !ghost && prevCarValid[c] ? &prevCarWheels[c] : nullptr, tireColor, -.95f, &state);
                return;
            }
            for (int i = 0; i < 4; ++i) {
                const auto* previous = (!ghost && prevCarValid[c]) ? &prevCarWheels[c][i] : nullptr;
                wheelVisuals(state, i, nullptr);
                drawLit(wheelModel(level, i), state.wheelTransforms[i], tireColor, -.95f, 0, glm::vec3(0), previous);
            }
        });
        if (!mirrored && !ghost) {
            prevCarBody[c] = state.bodyTransform;
            prevCarDrs[c] = state.drsTransform;
            prevCarWheels[c] = state.wheelTransforms;
            prevCarValid[c] = true;
        }
    };

    for (int c = 0; c < CAR_COUNT; ++c) {
        if (!opaqueCar(c)) {
            if (!mirrored) prevCarValid[c] = false;
            continue;
        }
        if (queries[c]) glBeginConditionalRender(queries[c], GL_QUERY_NO_WAIT);
        drawCar(c, false);
        if (queries[c]) glEndConditionalRender();
    }

    if (deferredGround) {
        drawLit(deferredGround->model, deferredGround->transform, glm::vec3(1), 0,
                deferredGround->relief ? 0.03f : 0.f, glm::vec3(0), nullptr, deferredGround->surface);
    }
    if (useZPrepass) {
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);
    }

    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE0);
    if (mirrored) { glBindSampler(8, 0); return; }

    if (useAO) {
        Performance::pass(Performance::AO);
        applyAmbientOcclusion();
        gps::Mesh::resetMaterialBindings();
        sceneShader.useShaderProgram();
    }

    Performance::pass(Performance::Effects);
    // Translucent / sky / rain passes must not overwrite the opaque velocity buffer.
    const GLenum hdrColorBright[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, hdrColorBright);

    if (scenePhase() == SessionPhase::Qualifying && showGhostCars) {
        glEnable(GL_BLEND);
        glBlendFunci(0, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glBlendFunci(1, GL_ONE, GL_ONE);
        glDepthMask(GL_FALSE);
        alpha = .3f;
        glUniform1f(u->objectAlphaLoc, alpha);
        for (int c = 0; c < CAR_COUNT; ++c) {
            if (c == selectedDriver || !qualiActive[c] || Replay::sceneCars()[c].retired) continue;
            drawCar(c, true);
        }
        glUniform1f(u->objectAlphaLoc, 1.0f);
        glDepthMask(GL_TRUE);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDisable(GL_BLEND);
    }
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE0);
    glBindSampler(8, 0);
    mainViewStats = stats;
    glUniform3fv(u->emissiveColorLoc, 1, glm::value_ptr(glm::vec3(0.0f)));
}
}

void renderScene(float dt) {
    currentFrameDt = dt;
    updateRubber();
    // Rebuild once at the frame boundary after applying settings or resizing.
    if (allocatedShadowSize != Graphics::preset().shadowSize) initShadowResources();
    if (allocatedQuality != Graphics::quality ||
        allocatedNativeWidth != fbWidth || allocatedNativeHeight != fbHeight ||
        allocatedWidth != Graphics::scaled(fbWidth, capacityScale()) ||
        allocatedHeight != Graphics::scaled(fbHeight, capacityScale()))
        createPostProcessFBOs(fbWidth, fbHeight);
    Graphics::width = Graphics::scaled(fbWidth, Graphics::scale);
    Graphics::height = Graphics::scaled(fbHeight, Graphics::scale);
    static int jitterFrame = 0;
    const int phases = Graphics::jitterPhaseCount(Graphics::width, fbWidth);
    const int phaseIndex = (jitterFrame++ % phases) + 1;
    const glm::vec2 sampleOffset(Graphics::halton(phaseIndex, 2) - 0.5f,
                                 Graphics::halton(phaseIndex, 3) - 0.5f);
    currentJitterPixels = taaEnabled ? sampleOffset : glm::vec2(0.0f);
    glm::vec2 jitter(0.0f);
    if (taaEnabled) jitter = (sampleOffset * 2.0f) / glm::vec2(Graphics::width, Graphics::height);
    glm::mat4 baseProjection = projection;
    if (Replay::active() || onboard()) {
        const float fov = Replay::active() ? Replay::fieldOfView() : 64.f + 5.f * headMotion.speedFraction;
        baseProjection = glm::perspective(glm::radians(fov), float(fbWidth) / float(fbHeight), 0.035f, 2000.f);
    }
    updateDetailLevels(baseProjection, dt);
    currentBaseProjection = baseProjection;
    renderProjection = baseProjection;
    renderProjection[2][0] += jitter.x;
    renderProjection[2][1] += jitter.y;

    glm::mat4 currUnjitteredVP = baseProjection * view;
    currentUnjitteredVP = currUnjitteredVP;

    updateSky(dt);
    updateLightSpaceMatrix();
    Performance::pass(Performance::Shadows);
    renderShadowPass();

    const glm::vec3 eye = myCamera.getPosition();
    float strength = 0.f;
    if (planarReflectionsEnabled && planarReflectionStrength > 0.f &&
        sceneWetness() >= 0.02f && polygonMode == GL_FILL) {
        const glm::vec4 plane = roadPlane(eye);
        if (glm::dot(plane, glm::vec4(eye, 1.f)) > 0.01f) {
            const glm::mat4 mirror = glm::mat4(1.f) - 2.f * glm::outerProduct(glm::vec4(glm::vec3(plane), 0.f), plane);
            const glm::mat4 reflectedView = view * mirror;
            sceneShader.useShaderProgram();
            glUniform4fv(sceneShader.getUniformLocation("reflectionPlane"), 1, glm::value_ptr(plane));
            glUniform2f(sceneShader.getUniformLocation("reflectionSize"),
                        Graphics::reflection(Graphics::width), Graphics::reflection(Graphics::height));
            glUniformMatrix4fv(sceneShader.getUniformLocation("reflectionVP"), 1, GL_FALSE,
                               glm::value_ptr(renderProjection * reflectedView));
            glFrontFace(GL_CW);
            glEnable(GL_CLIP_DISTANCE0);
            Performance::pass(Performance::Planar);
            renderWorld(reflectedView, glm::vec3(mirror * glm::vec4(eye, 1.f)), currUnjitteredVP, true, 0.f, plane);
            glDisable(GL_CLIP_DISTANCE0);
            glFrontFace(GL_CCW);
            renderSkybox(reflectedView);
            renderFog(glm::inverse(renderProjection * reflectedView), glm::vec3(mirror * glm::vec4(eye, 1.f)),
                      reflectionTex, plane);
            strength = planarReflectionStrength;
        }
    }

    Performance::pass(Performance::World);
    renderWorld(view, eye, currUnjitteredVP, false, strength);
    renderSkybox(view);
    renderRacingLine();
    const float weatherDt = Replay::active() ? (Replay::playing() ? dt * (Replay::slowMotion() ? 0.5f : 1.f) : 0.f) : dt;
    if (sceneRain() > 0.002f) {
        if (weatherDt > 0.f) updateRain(weatherDt);
        renderRain();
    }
    if (weatherDt > 0.f) updateRainParticles(weatherDt);
    renderRainParticles();

    postProcess();
    Performance::endScene();
    prevViewProjection = renderProjection * view;
    prevUnjitteredVP = currUnjitteredVP;
}

