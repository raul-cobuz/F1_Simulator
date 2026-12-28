#include "Game.hpp"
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
std::array<LightingBuffer, 4> lightBuffers{{
    {0, 0, GL_RGBA32F, "lightPositions", lightCapacity * sizeof(glm::vec4)},
    {0, 0, GL_RGBA32F, "lightColors", lightCapacity * sizeof(glm::vec4)},
    {0, 0, GL_R32I, "tileCounts", LIGHT_TILE_X * LIGHT_TILE_Y * sizeof(int)},
    {0, 0, GL_R32I, "tileIndices", LIGHT_TILE_X * LIGHT_TILE_Y * MAX_TILE_LIGHTS * sizeof(int)}
}};

GLint normalDetailLoc = -1;
GLint roughnessSurfaceLoc = -1;
GLint clearCoatLoc = -1;
enum class Surface { Plain = 0, Asphalt = 1, Paint = 2 };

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
    glBindTexture(GL_TEXTURE_2D, 0);
}

GLuint pineVisibleVBO = 0;
std::vector<glm::mat4> visiblePines;
}

void initLighting() {
    initTrackLights();
    sceneShader.useShaderProgram();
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
        glUniform1i(glGetUniformLocation(sceneShader.shaderProgram, light.uniform), unit);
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

    const float tileW = (float)fbWidth / LIGHT_TILE_X;
    const float tileH = (float)fbHeight / LIGHT_TILE_Y;
    for (int li = 0; li < (int)lightPosRadius.size(); ++li) {
        glm::vec3 viewPos = glm::vec3(viewMatrix * glm::vec4(glm::vec3(lightPosRadius[li]), 1.0f));
        float depth = -viewPos.z;
        float radius = lightPosRadius[li].w;
        if (depth + radius < 0.1f) continue;

        int x0 = 0, x1 = LIGHT_TILE_X - 1, y0 = 0, y1 = LIGHT_TILE_Y - 1;
        if (depth - radius > 0.1f) {
            glm::vec4 clip = renderProjection * glm::vec4(viewPos, 1.0f);
            glm::vec2 ndc = glm::vec2(clip) / clip.w;
            glm::vec2 px = (ndc * 0.5f + 0.5f) * glm::vec2((float)fbWidth, (float)fbHeight);
            float rpx = radius * renderProjection[1][1] / depth * (fbHeight * 0.5f);
            x0 = std::max(0, (int)std::floor((px.x - rpx) / tileW));
            x1 = std::min(LIGHT_TILE_X - 1, (int)std::floor((px.x + rpx) / tileW));
            y0 = std::max(0, (int)std::floor((px.y - rpx) / tileH));
            y1 = std::min(LIGHT_TILE_Y - 1, (int)std::floor((px.y + rpx) / tileH));
            if (x0 > x1 || y0 > y1) continue;
        }
        for (int ty = y0; ty <= y1; ++ty) {
            for (int tx = x0; tx <= x1; ++tx) {
                int t = ty * LIGHT_TILE_X + tx;
                if (tileCounts[t] < MAX_TILE_LIGHTS) {
                    tileIndices[t * MAX_TILE_LIGHTS + tileCounts[t]++] = li;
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
    upload(lightBuffers[3], tileIndices);
    glBindBuffer(GL_TEXTURE_BUFFER, 0);
}

void initPineCulling() {
    if (!pineTreeAsset || pineInstances.empty()) return;
    visiblePines.reserve(pineInstances.size());
    // Each pass streams its own visible subset into the mesh-owned buffer.
    pineVisibleVBO = pineTreeAsset->model.GetInstanceBuffer();
}

void cullPines(const glm::mat4& vp) {
    visiblePineCount = 0;
    if (!circuitCatalog()[selectedCircuit].pineForest || !pineVisibleVBO) return;

    const gps::Frustum frustum(vp * pineTreeAsset->transform);
    visiblePines.clear();
    for (const glm::mat4& transform : pineInstances) {
        // Pine instances are translations of the same 9.6 m tree.
        const glm::vec3 base(transform[3]);
        const gps::Bounds box{base + glm::vec3(-1.55f, 0.f, -1.55f),
                              base + glm::vec3( 1.55f, 9.6f, 1.55f)};
        if (!frustumCullingEnabled || frustum.intersects(box)) visiblePines.push_back(transform);
    }
    visiblePineCount = static_cast<GLsizei>(visiblePines.size());
    glBindBuffer(GL_ARRAY_BUFFER, pineVisibleVBO);
    glBufferData(GL_ARRAY_BUFFER, visiblePines.size() * sizeof(glm::mat4), visiblePines.data(), GL_STREAM_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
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

void initShadowResources() {
    glGenFramebuffers(1, &shadowFBO);
    glGenTextures(1, &shadowMap);

    glBindTexture(GL_TEXTURE_2D, shadowMap);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, SHADOW_SIZE, SHADOW_SIZE, 0,
                 GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const float borderColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);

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

void updateRainParticles(float dt) {
    for (RainParticle& particle : rainParticles) {
        if (particle.life <= 0.0f) continue;
        particle.life -= dt;
        if (particle.life <= 0.0f) continue;
        particle.velocity.y -= 9.81f * dt;
        particle.velocity *= std::exp(-1.2f * dt);
        particle.position += particle.velocity * dt;
        if (particle.position.y < 0.02f) {
            particle.position.y = 0.02f;
            particle.velocity.y = std::abs(particle.velocity.y) * 0.15f;
            particle.velocity.x *= 0.7f;
            particle.velocity.z *= 0.7f;
        }
    }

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
        sprayAccumulator[c] += dt * (speed - 8.0f) * 1.5f * sceneWetness();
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
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
}

namespace {
gps::Shader ssaoShader, aoResolveShader, fogResolveShader;
GLuint fogResolveFBO = 0, fogNoise = 0;
GLuint reflectionFBO = 0, reflectionTex = 0, reflectionDepth = 0;
GLint reflectionStrengthLoc = -1;
constexpr int reflectionUnit = 13; // Forward+ buffers occupy 9 through 12.
GLuint ambientTex = 0, aoFBO = 0, aoTex = 0, aoResolveFBO = 0;
constexpr GLenum opaqueTargets[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1,
                                    GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3};

void applyAmbientOcclusion() {
    glDisable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, aoFBO);
    glViewport(0, 0, (fbWidth + 1) / 2, (fbHeight + 1) / 2);
    ssaoShader.useShaderProgram();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
    glUniform1i(ssaoShader.getUniformLocation("depthTexture"), 0);
    glUniformMatrix4fv(ssaoShader.getUniformLocation("invProjection"), 1, GL_FALSE,
                       glm::value_ptr(glm::inverse(renderProjection)));
    glUniform1f(ssaoShader.getUniformLocation("focalPixels"), 0.5f * fbHeight * renderProjection[1][1]);
    drawFullscreenQuad();

    // Only the HDR color is attached here, so depth and ambient are safe to sample.
    glBindFramebuffer(GL_FRAMEBUFFER, aoResolveFBO);
    glViewport(0, 0, fbWidth, fbHeight);
    aoResolveShader.useShaderProgram();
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

void destroyPostProcessFBOs() {
    if (reflectionFBO) { glDeleteFramebuffers(1, &reflectionFBO); reflectionFBO = 0; }
    if (reflectionTex) { glDeleteTextures(1, &reflectionTex); reflectionTex = 0; }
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
    if (volFBO) { glDeleteFramebuffers(1, &volFBO); volFBO = 0; }
    if (volTex) { glDeleteTextures(1, &volTex); volTex = 0; }
    for (int i = 0; i < 2; ++i) {
        if (taaFBO[i]) { glDeleteFramebuffers(1, &taaFBO[i]); taaFBO[i] = 0; }
        if (taaTex[i]) { glDeleteTextures(1, &taaTex[i]); taaTex[i] = 0; }
        if (blurFBO[i]) { glDeleteFramebuffers(1, &blurFBO[i]); blurFBO[i] = 0; }
        if (blurTex[i]) { glDeleteTextures(1, &blurTex[i]); blurTex[i] = 0; }
    }
}

// shortcut: HDR targets are single-sample (no MSAA); TAA hides most edge aliasing.
void createPostProcessFBOs(int width, int height) {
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

    const int rw = (width + 1) / 2, rh = (height + 1) / 2;
    makeColorTarget(reflectionFBO, reflectionTex, rw, rh, "reflectionFBO");
    glGenTextures(1, &reflectionDepth);
    glBindTexture(GL_TEXTURE_2D, reflectionDepth);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, rw, rh, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, reflectionDepth, 0);
    checkFramebufferComplete("reflectionFBO with depth");

    makeColorTarget(ssrFBO, ssrTex, width, height, "ssrFBO");
    for (int i = 0; i < 2; ++i) {
        makeColorTarget(taaFBO[i], taaTex[i], width, height, i == 0 ? "taaFBO[0]" : "taaFBO[1]");
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    // 64 logarithmic distance slices in an 8 x 8 atlas, one cell per 8 x 8 pixels.
    volWidth = (width + 7) / 8;
    volHeight = (height + 7) / 8;
    makeColorTarget(volFBO, volTex, volWidth * 8, volHeight * 8, "fog volume");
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
        makeColorTarget(blurFBO[i], blurTex[i], width, height, i == 0 ? "blurFBO[0]" : "blurFBO[1]");
    }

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

// Light the volume once per view, then integrate only as far as each pixel's depth.
// A reflected ray starts at the asphalt: the main view covers the camera-to-road leg.
static void renderFog(const glm::mat4& invVP, const glm::vec3& eye, GLuint color,
                      const glm::vec4& mirrorPlane = glm::vec4(0.f)) {
    if (!fogEnabled || fogDensity <= 0.f) return;
    const bool mirror = color == reflectionTex;
    const int width = mirror ? (fbWidth + 1) / 2 : fbWidth;
    const int height = mirror ? (fbHeight + 1) / 2 : fbHeight;
    const int gridX = (width + 7) / 8, gridY = (height + 7) / 8;
    glDisable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, volFBO);
    glViewport(0, 0, gridX * 8, gridY * 8);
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
    drawFullscreenQuad();

    // Keep depth detached while sampling it. Preserve HDR alpha (planar coverage).
    glBindFramebuffer(GL_FRAMEBUFFER, fogResolveFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, mirror ? 0 : hdrBrightTex, 0);
    glDrawBuffers(mirror ? 1 : 2, opaqueTargets);
    glViewport(0, 0, width, height);
    auto& resolve = fogResolveShader;
    resolve.useShaderProgram();
    glUniform2i(resolve.getUniformLocation("grid"), gridX, gridY);
    glUniformMatrix4fv(resolve.getUniformLocation("invViewProjection"), 1, GL_FALSE, glm::value_ptr(invVP));
    glUniform3fv(resolve.getUniformLocation("cameraPos"), 1, glm::value_ptr(eye));
    glUniform4fv(resolve.getUniformLocation("mirrorPlane"), 1, glm::value_ptr(mirrorPlane));
    glBindTexture(GL_TEXTURE_2D, volTex);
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
    glDisable(GL_DEPTH_TEST);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glm::mat4 currentVP = renderProjection * view;
    glm::mat4 invVP = glm::inverse(currentVP);

    GLuint sceneTex = hdrColorTex;

    // Screen-space reflections on the wet surface.
    const float wetness = sceneWetness();
    if (ssrEnabled && wetness >= 0.02f) {
        glBindFramebuffer(GL_FRAMEBUFFER, ssrFBO);
        glViewport(0, 0, fbWidth, fbHeight);
        ssrShader.useShaderProgram();
        glUniformMatrix4fv(ssrViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(currentVP));
        glUniformMatrix4fv(ssrInvViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(invVP));
        glUniformMatrix4fv(ssrViewLoc, 1, GL_FALSE, glm::value_ptr(view));
        glUniform3fv(ssrSkyColorLoc, 1, glm::value_ptr(currentFogColor()));
        glUniform3fv(ssrCameraPosLoc, 1, glm::value_ptr(myCamera.getPosition()));
        glUniform1f(ssrWetnessLoc, wetness);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneTex);
        glUniform1i(ssrSceneLoc, 0);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
        glUniform1i(ssrDepthLoc, 1);
        drawFullscreenQuad();
        sceneTex = ssrTex;
    }

    renderFog(invVP, myCamera.getPosition(), sceneTex);

    // Temporal accumulation with reprojection and neighbourhood clamp.
    static bool taaHistoryValid = false;
    if (taaEnabled) {
        int write = taaWrite;
        glBindFramebuffer(GL_FRAMEBUFFER, taaFBO[write]);
        glViewport(0, 0, fbWidth, fbHeight);
        taaShader.useShaderProgram();
        glUniformMatrix4fv(taaInvViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(invVP));
        glUniformMatrix4fv(taaPrevViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(prevViewProjection));
        glUniform1f(taaBlendLoc, (!taaFirstFrame && taaHistoryValid) ? 0.9f : 0.0f);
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
        taaRead = write;
        taaWrite = 1 - write;
        sceneTex = taaTex[taaRead];
        taaHistoryValid = true;
    } else {
        taaHistoryValid = false;
    }
    taaFirstFrame = false;

    // Bloom.
    GLuint bloomSrc = hdrBrightTex;
    if (bloomEnabled && bloomStrength > 0.0f) {
        for (int iteration = 0; iteration < 2; ++iteration) {
            glBindFramebuffer(GL_FRAMEBUFFER, blurFBO[0]);
            glViewport(0, 0, fbWidth, fbHeight);
            blurShader.useShaderProgram();
            glUniform1i(blurHorizontalLoc, 1);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, bloomSrc);
            glUniform1i(blurImageLoc, 0);
            drawFullscreenQuad();

            glBindFramebuffer(GL_FRAMEBUFFER, blurFBO[1]);
            blurShader.useShaderProgram();
            glUniform1i(blurHorizontalLoc, 0);
            glBindTexture(GL_TEXTURE_2D, blurTex[0]);
            glUniform1i(blurImageLoc, 0);
            drawFullscreenQuad();

            bloomSrc = blurTex[1];
        }
    }

    // Final composite: motion blur, bloom and tone mapping.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, fbWidth, fbHeight);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    postShader.useShaderProgram();
    glUniform1f(postExposureLoc, exposure);
    glUniform1f(postBloomStrengthLoc, bloomEnabled ? bloomStrength : 0.0f);
    glUniform1f(postMotionBlurLoc, motionBlurStrength);
    glUniformMatrix4fv(postInvViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(invVP));
    glUniformMatrix4fv(postPrevViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(prevViewProjection));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneTex);
    glUniform1i(postSceneLoc, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, bloomSrc);
    glUniform1i(postBloomLoc, 1);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, hdrDepthTex);
    glUniform1i(postDepthLoc, 3);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, hdrVelocityTex);
    glUniform1i(postVelocityLoc, 4);
    drawFullscreenQuad();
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
    glUniform1f(skyTimeLoc, (float)glfwGetTime());
    glUniform1f(skyCloudTimeLoc, cloudTime);
    glUniform1f(skyStarRotationLoc, sceneSkyHour() / 24.0f * 6.2831853f);
    glUniform1f(skyPollutionLoc, 1.0f);

    glBindVertexArray(skyboxVAO);
    glDrawArrays(GL_TRIANGLES, 0, 36);
    glBindVertexArray(0);

    glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
}

void updateRain(float dt) {
    glm::vec3 cam = myCamera.getPosition();
    float time = (float)glfwGetTime();
    glm::vec3 wind(std::sin(time * 0.7f) * 4.0f, 0.0f, std::cos(time * 0.5f) * 2.5f);

    const GLsizeiptr bufferBytes = (GLsizeiptr)(rainVertices.size() * sizeof(float));
    glBindBuffer(GL_ARRAY_BUFFER, rainVBO);
    // Orphan previous buffer storage and map directly to avoid an extra CPU copy
    glBufferData(GL_ARRAY_BUFFER, bufferBytes, nullptr, GL_STREAM_DRAW);
    float* dst = (float*)glMapBufferRange(GL_ARRAY_BUFFER, 0, bufferBytes,
                                          GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    float* out = dst ? dst : rainVertices.data();

    for (int i = 0; i < RAIN_COUNT; ++i) {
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

void initShaders() {
    sceneShader.loadShader("shaders/scene.vert", "shaders/scene.frag");
    depthShader.loadShader("shaders/depth.vert", "shaders/depth.frag");
    rainShader.loadShader("shaders/rain.vert", "shaders/rain.frag");
    rainParticleShader.loadShader("shaders/particles.vert", "shaders/particles.frag");
    skyboxShader.loadShader("shaders/skybox.vert", "shaders/skybox.frag");
    blurShader.loadShader("shaders/blur.vert", "shaders/blur.frag");
    ssaoShader.loadShader("shaders/postprocess.vert", "shaders/ssao.frag");
    aoResolveShader.loadShader("shaders/postprocess.vert", "shaders/ssao_resolve.frag");
    ssrShader.loadShader("shaders/postprocess.vert", "shaders/ssr.frag");
    taaShader.loadShader("shaders/postprocess.vert", "shaders/taa.frag");
    fogResolveShader.loadShader("shaders/postprocess.vert", "shaders/fog_resolve.frag");
    volumetricShader.loadShader("shaders/postprocess.vert", "shaders/volumetric.frag");
    postShader.loadShader("shaders/postprocess.vert", "shaders/postprocess.frag");
    racingLineShader.loadShader("shaders/racing_line.vert", "shaders/racing_line.frag");
}

void initUniforms() {
    sceneShader.useShaderProgram();
    GLuint program = sceneShader.shaderProgram;

    glUniform1i(sceneShader.getUniformLocation("reflectionTexture"), reflectionUnit);
    reflectionStrengthLoc = sceneShader.getUniformLocation("reflectionStrength");
    initRoughnessMap();
    glUniform1i(glGetUniformLocation(program, "roughnessMap"), 4);
    roughnessSurfaceLoc = glGetUniformLocation(program, "roughnessSurface");
    clearCoatLoc = glGetUniformLocation(program, "clearCoat");
    initDetailNormalMap();
    glUniform1i(glGetUniformLocation(program, "detailNormalMap"), 5);
    normalDetailLoc = glGetUniformLocation(program, "normalDetail");
    modelLoc = glGetUniformLocation(program, "model");
    prevModelLoc = glGetUniformLocation(program, "prevModel");
    viewLoc = glGetUniformLocation(program, "view");
    projectionLoc = glGetUniformLocation(program, "projection");
    currUnjitteredVPLoc = glGetUniformLocation(program, "currUnjitteredVP");
    prevUnjitteredVPLoc = glGetUniformLocation(program, "prevUnjitteredVP");
    normalMatrixLoc = glGetUniformLocation(program, "normalMatrix");
    viewPosLoc = glGetUniformLocation(program, "viewPos");
    flatShadingLoc = glGetUniformLocation(program, "flatShading");
    accentColorLoc = glGetUniformLocation(program, "accentColor");
    accentMixLoc = glGetUniformLocation(program, "accentMix");
    emissiveColorLoc = glGetUniformLocation(program, "emissiveColor");
    lightSpaceMatrixLoc = glGetUniformLocation(program, "lightSpaceMatrix");
    fogColorLoc = glGetUniformLocation(program, "fogColor");
    wetnessLoc = glGetUniformLocation(program, "wetness");
    objectAlphaLoc = glGetUniformLocation(program, "objectAlpha");
    sceneUseInstancingLoc = glGetUniformLocation(program, "useInstancing");

    glUniform1i(glGetUniformLocation(program, "shadowMap"), 8);
    glUniform3fv(fogColorLoc, 1, glm::value_ptr(fogColor));
    glUniform1f(objectAlphaLoc, 1.0f);
    glUniform1i(sceneUseInstancingLoc, 0);

    rainShader.useShaderProgram();
    rainViewProjectionLoc = glGetUniformLocation(rainShader.shaderProgram, "viewProjection");

    rainParticleShader.useShaderProgram();
    rainParticleViewProjectionLoc = glGetUniformLocation(rainParticleShader.shaderProgram, "viewProjection");

    blurShader.useShaderProgram();
    blurImageLoc = glGetUniformLocation(blurShader.shaderProgram, "image");
    blurHorizontalLoc = glGetUniformLocation(blurShader.shaderProgram, "horizontal");

    ssrShader.useShaderProgram();
    ssrSceneLoc = glGetUniformLocation(ssrShader.shaderProgram, "sceneTexture");
    ssrDepthLoc = glGetUniformLocation(ssrShader.shaderProgram, "depthTexture");
    ssrViewProjectionLoc = glGetUniformLocation(ssrShader.shaderProgram, "viewProjection");
    ssrInvViewProjectionLoc = glGetUniformLocation(ssrShader.shaderProgram, "invViewProjection");
    ssrViewLoc = glGetUniformLocation(ssrShader.shaderProgram, "view");
    ssrSkyColorLoc = glGetUniformLocation(ssrShader.shaderProgram, "skyColor");
    ssrCameraPosLoc = glGetUniformLocation(ssrShader.shaderProgram, "cameraPos");
    ssrWetnessLoc = glGetUniformLocation(ssrShader.shaderProgram, "wetness");

    taaShader.useShaderProgram();
    taaCurrentLoc = glGetUniformLocation(taaShader.shaderProgram, "currentTexture");
    taaHistoryLoc = glGetUniformLocation(taaShader.shaderProgram, "historyTexture");
    taaDepthLoc = glGetUniformLocation(taaShader.shaderProgram, "depthTexture");
    taaVelocityLoc = glGetUniformLocation(taaShader.shaderProgram, "velocityTexture");
    taaInvViewProjectionLoc = glGetUniformLocation(taaShader.shaderProgram, "invViewProjection");
    taaPrevViewProjectionLoc = glGetUniformLocation(taaShader.shaderProgram, "prevViewProjection");
    taaBlendLoc = glGetUniformLocation(taaShader.shaderProgram, "blend");

    volumetricShader.useShaderProgram();
    glUniform1i(volumetricShader.getUniformLocation("shadowMap"), 0);
    glUniform1i(volumetricShader.getUniformLocation("noiseVolume"), 1);
    glUniform2i(volumetricShader.getUniformLocation("tileGrid"), LIGHT_TILE_X, LIGHT_TILE_Y);
    glUniform1i(volumetricShader.getUniformLocation("maxTileLights"), MAX_TILE_LIGHTS);
    for (size_t i = 0; i < lightBuffers.size(); ++i)
        glUniform1i(volumetricShader.getUniformLocation(lightBuffers[i].uniform), firstLightTextureUnit + int(i));
    fogResolveShader.useShaderProgram();
    glUniform1i(fogResolveShader.getUniformLocation("depthTexture"), 0);
    glUniform1i(fogResolveShader.getUniformLocation("volume"), 1);

    sceneShader.useShaderProgram();
    parallaxStrengthLoc = glGetUniformLocation(sceneShader.shaderProgram, "parallaxStrength");
    sceneTileGridLoc = glGetUniformLocation(sceneShader.shaderProgram, "tileGrid");
    sceneTilePixelSizeLoc = glGetUniformLocation(sceneShader.shaderProgram, "tilePixelSize");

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

    updateProjection(myWindow.getWindowDimensions().width, myWindow.getWindowDimensions().height);
}

void renderShadowPass() {
    glViewport(0, 0, SHADOW_SIZE, SHADOW_SIZE);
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
    for (const auto& asset : sceneAssets) {
        drawDepth(asset->model, asset->transform);
    }
    if (showSafetyCar()) drawDepth(paceCarAsset->model,sceneSafetyCarPose());
    for (int i = 0; i < TEAM_COUNT; ++i) {
        glm::mat4 box = glm::translate(glm::mat4(1), glm::vec3(pitStations[i].x,0,0));
        std::array<glm::mat4,4> crew;
        computePitMechanicTransforms(i,crew);
        drawDepth(pitBoxAsset->model, box);
        for (const auto& mechanic : crew) drawDepth(pitMechanicAsset->model, mechanic);
    }
    if (circuitCatalog()[selectedCircuit].pineForest && pineTreeAsset && !pineInstances.empty()) {
        glUniformMatrix4fv(depthModelLoc, 1, GL_FALSE, glm::value_ptr(pineTreeAsset->transform));
        glUniform1i(depthUseInstancingLoc, 1);
        cullPines(lightSpaceMatrix);
        pineTreeAsset->model.DrawInstanced(depthShader, visiblePineCount);
        glUniform1i(depthUseInstancingLoc, 0);
    }
    for (int c = 0; c < CAR_COUNT; ++c) {
        if (Replay::sceneCars()[c].retired) continue;
        if (scenePhase() == SessionPhase::Qualifying && c != selectedDriver) continue;
        const CarState& state = Replay::sceneCars()[c];
        int liv = std::clamp(state.liveryIndex, 0, (int)carBodies.size() - 1);
        if (carBodies[liv]) drawDepth(carBodies[liv]->model, state.bodyTransform);
        if (state.frontWingDamage < 1.f && carFrontWings[liv]) drawDepth(carFrontWings[liv]->model, state.bodyTransform);
        if (carHelmets[liv]) drawDepth(carHelmets[liv]->model, state.bodyTransform);
        if (carDrsFlaps[liv]) drawDepth(carDrsFlaps[liv]->model, state.drsTransform);
        for (int i = 0; i < 4; ++i) {
            drawDepth(carWheels[i]->model, state.wheelTransforms[i]);
        }
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glCullFace(GL_BACK);

    // Double-sided objects (billboards, trees, crowd) - render without culling
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 4.0f);
    if (crowdAsset && circuitCatalog()[selectedCircuit].localScenery.empty()) drawDepth(crowdAsset->model, crowdAsset->transform);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);

    glPolygonMode(GL_FRONT_AND_BACK, polygonMode);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, fbWidth, fbHeight);
}

void renderRain() {
    rainShader.useShaderProgram();
    glm::mat4 viewProjection = renderProjection * view;
    glUniformMatrix4fv(rainViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(viewProjection));

    glBindVertexArray(rainVAO);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDrawArrays(GL_LINES, 0, 2 * static_cast<int>(RAIN_COUNT * sceneRain()));
    glDepthMask(GL_TRUE);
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
    glUniformMatrix4fv(rainParticleViewProjectionLoc, 1, GL_FALSE, glm::value_ptr(viewProjection));

    glBindVertexArray(rainParticleVAO);
    glBindBuffer(GL_ARRAY_BUFFER, rainParticleVBO);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(data.size() * sizeof(float)), data.data(), GL_STREAM_DRAW);

    glEnable(GL_PROGRAM_POINT_SIZE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glDepthMask(GL_FALSE);
    glDrawArrays(GL_POINTS, 0, count);
    glDepthMask(GL_TRUE);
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

    // Blend over the road color only, leaving the HDR bloom and scene depth intact.
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.0f, -1.0f);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, static_cast<GLsizei>(mesh.size()));
    glDisable(GL_POLYGON_OFFSET_FILL);
    glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    const GLenum drawBuffers[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, drawBuffers);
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

// The mirror shares the opaque geometry, but only the main view advances motion history.
void renderWorld(const glm::mat4& cameraView, const glm::vec3& eye, const glm::mat4& currUnjitteredVP,
                 bool mirrored, float reflectionStrength) {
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
    cullPines(viewProjection);
    updateLighting(cameraView);

    const int width = mirrored ? (fbWidth + 1) / 2 : fbWidth;
    const int height = mirrored ? (fbHeight + 1) / 2 : fbHeight;
    glBindFramebuffer(GL_FRAMEBUFFER, mirrored ? reflectionFBO : hdrFBO);
    const bool useAO = ssaoEnabled && ssaoStrength > 0.f && polygonMode == GL_FILL;
    if (!mirrored) glDrawBuffers(useAO ? 4 : 3, opaqueTargets);
    glViewport(0, 0, width, height);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const float zeroVelocity[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    if (!mirrored) glClearBufferfv(GL_COLOR, 2, zeroVelocity);

    sceneShader.useShaderProgram();
    glUniformMatrix4fv(projectionLoc, 1, GL_FALSE, glm::value_ptr(renderProjection));
    glUniformMatrix4fv(viewLoc, 1, GL_FALSE, glm::value_ptr(cameraView));
    glUniformMatrix4fv(currUnjitteredVPLoc, 1, GL_FALSE, glm::value_ptr(currUnjitteredVP));
    glUniformMatrix4fv(prevUnjitteredVPLoc, 1, GL_FALSE, glm::value_ptr(prevUnjitteredVP));
    glUniform3fv(viewPosLoc, 1, glm::value_ptr(eye));
    glUniform1i(flatShadingLoc, flatShading ? 1 : 0);
    glUniformMatrix4fv(lightSpaceMatrixLoc, 1, GL_FALSE, glm::value_ptr(lightSpaceMatrix));
    glm::vec3 sceneFog = currentFogColor();
    glUniform3fv(fogColorLoc, 1, glm::value_ptr(sceneFog));
    glUniform1f(wetnessLoc, sceneWetness());
    glUniform2i(sceneTileGridLoc, LIGHT_TILE_X, LIGHT_TILE_Y);
    glUniform2f(sceneTilePixelSizeLoc, (float)width / LIGHT_TILE_X, (float)height / LIGHT_TILE_Y);
    setLightUniforms(sceneShader);

    glActiveTexture(GL_TEXTURE0 + reflectionUnit);
    glBindTexture(GL_TEXTURE_2D, reflectionStrength > 0.f ? reflectionTex : 0);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, roughnessMap);
    glActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D, detailNormalMap);
    glActiveTexture(GL_TEXTURE8);
    glBindTexture(GL_TEXTURE_2D, shadowMap);
    glActiveTexture(GL_TEXTURE0);

    auto drawLit = [reflectionStrength, &viewProjection, &stats](gps::Model3D& model, const glm::mat4& transform, const glm::vec3& accent, float accentMix, float parallax,
                      const glm::vec3& emissive = glm::vec3(0.0f), const glm::mat4* prevTransform = nullptr,
                      Surface surface = Surface::Plain) {
        glm::mat3 normalMatrix = glm::mat3(glm::transpose(glm::inverse(transform)));
        glUniformMatrix4fv(modelLoc, 1, GL_FALSE, glm::value_ptr(transform));
        glUniformMatrix4fv(prevModelLoc, 1, GL_FALSE, glm::value_ptr(prevTransform ? *prevTransform : transform));
        glUniformMatrix3fv(normalMatrixLoc, 1, GL_FALSE, glm::value_ptr(normalMatrix));
        glUniform3fv(accentColorLoc, 1, glm::value_ptr(accent));
        glUniform1f(accentMixLoc, accentMix);
        glUniform3fv(emissiveColorLoc, 1, glm::value_ptr(emissive));
        glUniform1f(parallaxStrengthLoc, parallaxEnabled ? parallax : 0.0f);
        glUniform1f(reflectionStrengthLoc, surface == Surface::Asphalt ? reflectionStrength : 0.f);
        glUniform1i(roughnessSurfaceLoc, roughnessMappingEnabled ? static_cast<int>(surface) : 0);
        glUniform2f(clearCoatLoc, clearCoatEnabled && surface == Surface::Paint ? clearCoatStrength : 0.f,
                    clearCoatRoughness);
        // UV repeats and slope strength for each material.
        if (normalMappingEnabled && surface == Surface::Asphalt)
            glUniform3f(normalDetailLoc, 3.0f, 7.0f, 0.38f);
        else if (normalMappingEnabled && surface == Surface::Paint)
            glUniform3f(normalDetailLoc, 1.0f, 1.0f, 0.075f);
        else
            glUniform3f(normalDetailLoc, 0, 0, 0);
        const gps::Frustum frustum(viewProjection * transform);
        model.Draw(sceneShader, frustumCullingEnabled ? &frustum : nullptr, stats);
    };
    for (const auto& asset : sceneAssets) {
        if (mirrored && asset->name == "track") continue;
        bool relief = asset->name == "track" || asset->name == "curbs" ||
                      asset->name == "barriers" || asset->name == "pit_building";
        drawLit(asset->model, asset->transform, glm::vec3(1.0f), 0.0f, relief ? 0.03f : 0.0f,
                asset->name == "tunnel_lights" ? glm::vec3(3.f, 2.45f, 1.65f) : glm::vec3(0), nullptr,
                asset->name == "track" ? Surface::Asphalt : Surface::Plain);
    }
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
        std::array<glm::mat4,4> crew;
        computePitMechanicTransforms(i,crew);
        drawLit(pitBoxAsset->model, box, TEAMS[i].crewColor, .35f, 0, currentPitSignalColor(i));
        for (int m = 0; m < 4; ++m) {
            drawLit(pitMechanicAsset->model, crew[m], TEAMS[i].crewColor, .65f, 0, glm::vec3(0.0f),
                    prevPitCrewValid ? &prevPitCrew[i][m] : &crew[m]);
            if (!mirrored) prevPitCrew[i][m] = crew[m];
        }
    }
    if (!mirrored) prevPitCrewValid = true;
    if (circuitCatalog()[selectedCircuit].pineForest && pineTreeAsset && !pineInstances.empty()) {
        glm::mat3 normalMatrix = glm::mat3(glm::transpose(glm::inverse(pineTreeAsset->transform)));
        glUniformMatrix4fv(modelLoc, 1, GL_FALSE, glm::value_ptr(pineTreeAsset->transform));
        glUniformMatrix4fv(prevModelLoc, 1, GL_FALSE, glm::value_ptr(pineTreeAsset->transform));
        glUniformMatrix3fv(normalMatrixLoc, 1, GL_FALSE, glm::value_ptr(normalMatrix));
        glUniform3fv(accentColorLoc, 1, glm::value_ptr(glm::vec3(1.0f)));
        glUniform1f(accentMixLoc, 0.0f);
        glUniform3fv(emissiveColorLoc, 1, glm::value_ptr(glm::vec3(0.0f)));
        glUniform1i(sceneUseInstancingLoc, 1);
        glUniform3f(normalDetailLoc, 0, 0, 0);
        glUniform1i(roughnessSurfaceLoc, 0);
        glUniform1f(reflectionStrengthLoc, 0.f);
        glUniform2f(clearCoatLoc, 0.f, 0.f);
        pineTreeAsset->model.DrawInstanced(sceneShader, visiblePineCount);
        glUniform1i(sceneUseInstancingLoc, 0);
    }

    // Animated crowd: subtle vertical oscillation + slight rotation (applause/enthusiasm)
    if (crowdAsset && circuitCatalog()[selectedCircuit].localScenery.empty()) {
        float t = (float)glfwGetTime();
        float sway = 0.015f * sinf(t * 2.3f) + 0.008f * sinf(t * 3.7f);
        float twist = 0.003f * sinf(t * 1.9f) + 0.002f * cosf(t * 2.8f);
        glm::mat4 crowdTransform = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, sway, 0.0f))
                                 * glm::rotate(glm::mat4(1.0f), twist, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 prevCrowd = prevCrowdValid ? prevCrowdTransform : crowdTransform;
        drawLit(crowdAsset->model, crowdTransform, glm::vec3(1.0f), 0.0f, 0.0f, glm::vec3(0.0f), &prevCrowd);
        for (const auto& stand : cornerCrowds) {
            if (glm::distance(eye, glm::vec3(stand[3])) < 280) {
                glm::mat4 prevStandCrowd = stand * prevCrowd;
                drawLit(crowdAsset->model, stand * crowdTransform, glm::vec3(1), 0, 0, glm::vec3(0.0f), &prevStandCrowd);
            }
        }
        if (!mirrored) {
            prevCrowdTransform = crowdTransform;
            prevCrowdValid = true;
        }
    }

    glUniform1f(objectAlphaLoc, 1.0f);
    float timeNow = (float)glfwGetTime();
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
            drawLit(carBodies[liv]->model, state.bodyTransform, state.accentColor, state.accentMix, 0.0f, rainLightEmissive, prevBodyPtr, Surface::Paint);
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
        for (int i = 0; i < 4; ++i) {
            const glm::mat4* prevWheelPtr = (!ghost && prevCarValid[c]) ? &prevCarWheels[c][i] : nullptr;
            drawLit(carWheels[i]->model, state.wheelTransforms[i], tireColor, -0.95f, 0.0f, glm::vec3(0.0f), prevWheelPtr);
        }
        if (!mirrored && !ghost) {
            prevCarBody[c] = state.bodyTransform;
            prevCarDrs[c] = state.drsTransform;
            prevCarWheels[c] = state.wheelTransforms;
            prevCarValid[c] = true;
        }
    };

    for (int c = 0; c < CAR_COUNT; ++c) {
        if (Replay::sceneCars()[c].retired || (scenePhase() == SessionPhase::Qualifying && c != selectedDriver)) {
            if (!mirrored) prevCarValid[c] = false;
            continue;
        }
        drawCar(c, false);
    }

    if (mirrored) return;

    if (useAO) {
        applyAmbientOcclusion();
        sceneShader.useShaderProgram();
    }

    // Translucent / sky / rain passes must not overwrite the opaque velocity buffer.
    const GLenum hdrColorBright[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, hdrColorBright);

    if (scenePhase() == SessionPhase::Qualifying && showGhostCars) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glUniform1f(objectAlphaLoc, 0.30f);
        for (int c = 0; c < CAR_COUNT; ++c) {
            if (c == selectedDriver || !qualiActive[c] || Replay::sceneCars()[c].retired) continue;
            drawCar(c, true);
        }
        glUniform1f(objectAlphaLoc, 1.0f);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
    mainViewStats = stats;
    glUniform3fv(emissiveColorLoc, 1, glm::value_ptr(glm::vec3(0.0f)));
}
}

void renderScene(float dt) {
    static int jitterFrame = 0;
    static const glm::vec2 halton[8] = {
        {0.5f, 0.333333f}, {0.25f, 0.666667f}, {0.75f, 0.111111f}, {0.125f, 0.444444f},
        {0.625f, 0.777778f}, {0.375f, 0.222222f}, {0.875f, 0.555556f}, {0.0625f, 0.888889f}
    };
    glm::vec2 jitter(0.0f);
    if (taaEnabled) jitter = (halton[jitterFrame++ % 8] * 2.0f - 1.0f) / glm::vec2(fbWidth, fbHeight);
    glm::mat4 baseProjection = projection;
    if (Replay::active() || onboard()) {
        const float fov = Replay::active() ? Replay::fieldOfView() : 64.f + 5.f * headMotion.speedFraction;
        baseProjection = glm::perspective(glm::radians(fov), float(fbWidth) / float(fbHeight), 0.035f, 2000.f);
    }
    renderProjection = baseProjection;
    renderProjection[2][0] += jitter.x;
    renderProjection[2][1] += jitter.y;

    glm::mat4 currUnjitteredVP = baseProjection * view;

    updateSky(dt);
    updateLightSpaceMatrix();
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
            glUniformMatrix4fv(sceneShader.getUniformLocation("reflectionVP"), 1, GL_FALSE,
                               glm::value_ptr(renderProjection * reflectedView));
            glFrontFace(GL_CW);
            glEnable(GL_CLIP_DISTANCE0);
            renderWorld(reflectedView, glm::vec3(mirror * glm::vec4(eye, 1.f)), currUnjitteredVP, true, 0.f);
            glDisable(GL_CLIP_DISTANCE0);
            glFrontFace(GL_CCW);
            renderSkybox(reflectedView);
            renderFog(glm::inverse(renderProjection * reflectedView), glm::vec3(mirror * glm::vec4(eye, 1.f)),
                      reflectionTex, plane);
            strength = planarReflectionStrength;
        }
    }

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
    prevViewProjection = renderProjection * view;
    prevUnjitteredVP = currUnjitteredVP;
}

