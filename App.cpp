#include "Graphics.hpp"
#include "Performance.hpp"
#include "Game.hpp"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"

GLenum glCheckError_(const char *file, int line) {
    GLenum errorCode;
    while ((errorCode = glGetError()) != GL_NO_ERROR) {
        std::string error;
        switch (errorCode) {
            case GL_INVALID_ENUM: error = "INVALID_ENUM"; break;
            case GL_INVALID_VALUE: error = "INVALID_VALUE"; break;
            case GL_INVALID_OPERATION: error = "INVALID_OPERATION"; break;
            case GL_OUT_OF_MEMORY: error = "OUT_OF_MEMORY"; break;
            case GL_INVALID_FRAMEBUFFER_OPERATION: error = "INVALID_FRAMEBUFFER_OPERATION"; break;
        }
        std::cout << error << " | " << file << " (" << line << ")" << std::endl;
    }
    return errorCode;
}

void updateProjection(int width, int height) {
    projection = glm::perspective(glm::radians(60.0f), (float)width / (float)height, 0.1f, 2000.0f);
}

void windowResizeCallback(GLFWwindow* window, int width, int height) {
    if (width == 0 || height == 0) return;
    myWindow.setWindowDimensions({width, height});
    glViewport(0, 0, width, height);
    updateProjection(width, height);
    fbWidth = width;
    fbHeight = height;
    createPostProcessFBOs(width, height);
}

void mouseCallback(GLFWwindow* window, double xpos, double ypos) {
    if (Replay::active() || (ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse)) return;
    if (!cursorDisabled || !glfwGetWindowAttrib(window, GLFW_FOCUSED)) {
        firstMouse = true;
        return;
    }

    if (firstMouse) {
        lastMouseX = xpos;
        lastMouseY = ypos;
        firstMouse = false;
        return;
    }

    double dx = xpos - lastMouseX;
    double dy = ypos - lastMouseY;
    lastMouseX = xpos;
    lastMouseY = ypos;

    if (glfwGetTime() < ignoreMouseUntil) return;
    if (std::abs(dx) > 120.0 || std::abs(dy) > 120.0) return;

    if (onboard()) return;
    if (cameraTour) {
        cameraTour = false;
        return;
    }

    myCamera.rotate((float)(-dy * mouseSensitivity), (float)(dx * mouseSensitivity));
}

void keyboardCallback(GLFWwindow* window, int key, int scancode, int action, int mode) {
    if (key >= 0 && key < 1024) {
        pressedKeys[key] = action != GLFW_RELEASE;
    }

    if (action != GLFW_PRESS) return;
    if (key == GLFW_KEY_F6) {
        Performance::overlay = !Performance::overlay;
        return;
    }

    if (Replay::active()) {
        switch (key) {
        case GLFW_KEY_ESCAPE:
        case GLFW_KEY_F4: Replay::stop(); break;
        case GLFW_KEY_SPACE: Replay::togglePlayback(); break;
        case GLFW_KEY_LEFT: Replay::seek(Replay::elapsed() - 2.f); break;
        case GLFW_KEY_RIGHT: Replay::seek(Replay::elapsed() + 2.f); break;
        default: break;
        }
        return;
    }
    if (key == GLFW_KEY_F4) {
        Replay::start();
        return;
    }

    if (key == GLFW_KEY_ESCAPE) {
        if (phase == SessionPhase::Garage) {
            phase = garageReturnPhase;
        } else if (phase == SessionPhase::RaceSetup) {
            phase = SessionPhase::Menu;
        } else if (phase == SessionPhase::Grid || phase == SessionPhase::Racing ||
                   phase == SessionPhase::Qualifying || phase == SessionPhase::Practice) {
            setPauseMenuOpen(!pauseMenuOpen);
        } else {
            glfwSetWindowShouldClose(window, GL_TRUE);
        }
        return;
    }

    if (phase == SessionPhase::Menu || phase == SessionPhase::Garage || phase == SessionPhase::RaceSetup ||
        phase == SessionPhase::QualiResults || phase == SessionPhase::Finished) return;
    if (key == GLFW_KEY_F2) {
        enterMenu();
        return;
    }
    if (pauseMenuOpen) return;
    if (phase == SessionPhase::Grid && key != GLFW_KEY_N && key != GLFW_KEY_V) return;
    if ((phase == SessionPhase::Racing || phase == SessionPhase::Qualifying) &&
        (key == GLFW_KEY_C || key == GLFW_KEY_P || key == GLFW_KEY_B)) return;
    if (key == GLFW_KEY_H) {
        showUI = !showUI;
        cursorDisabled = !showUI;
        glfwSetInputMode(window, GLFW_CURSOR, cursorDisabled ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
        firstMouse = true;
        ignoreMouseUntil = glfwGetTime() + 0.25;
        if (showUI) std::fill(pressedKeys, pressedKeys + 1024, GL_FALSE);
        std::cout << "UI: " << (showUI ? "visible" : "hidden") << std::endl;
        return;
    }

    if (key == GLFW_KEY_N) {
        audioMix.muted = !audioMix.muted;
        return;
    }
    if (key == GLFW_KEY_U) {
        selectPitTyres((cars[focusedCar].nextTireCompound + 1) % TIRE_COMPOUNDS.size());
        return;
    }
    if (key == GLFW_KEY_Y) {
        if (pitSuggestion.active) acceptPitSuggestion();
        else toggleBoxRequest();
        return;
    }
    if (key == GLFW_KEY_5 && pitSuggestion.active) {
        acceptPitSuggestion();
        return;
    }
    if ((key == GLFW_KEY_6 || key == GLFW_KEY_BACKSPACE) && pitSuggestion.active) {
        refusePitSuggestion();
        return;
    }
    if (key == GLFW_KEY_F3) {
        if (fastForwardToPit) setFastForwardToPit(false);
        else if (canFastForwardToPit()) setFastForwardToPit(true);
        return;
    }
    if (key == GLFW_KEY_I) {
        requestRadioReport();
        return;
    }

    if (key == GLFW_KEY_J) {
        showLiveTiming = !showLiveTiming;
        return;
    }

    if (driveMode && gamepad.useKeyboard() && key == GLFW_KEY_Q) {
        RaceRules& rules = cars[focusedCar].rules;
        bool braking = pressedKeys[GLFW_KEY_S] || pressedKeys[GLFW_KEY_LEFT_SHIFT] ||
                       pressedKeys[GLFW_KEY_RIGHT_SHIFT] ||
                       (gamepad.useGamepad() && (gamepad.brake > 0.05f || gamepad.handbrake));
        rules.drsActive = !rules.drsActive && rules.drsAvailable && !braking;
        return;
    }

    if (driveMode && gamepad.useKeyboard() && key == GLFW_KEY_M) {
        RaceRules& rules = cars[focusedCar].rules;
        rules.pitLimiter = !rules.pitLimiter;
        return;
    }

    if (driveMode && gamepad.useKeyboard() && (key == GLFW_KEY_UP || key == GLFW_KEY_PERIOD)) {
        requestUpshift(cars[focusedCar]);
        return;
    }

    if (driveMode && gamepad.useKeyboard() && (key == GLFW_KEY_DOWN || key == GLFW_KEY_COMMA)) {
        requestDownshift(cars[focusedCar]);
        return;
    }

    if (driveMode && key == GLFW_KEY_7) {
        cars[focusedCar].engineMode = EngineMode::Save;
        return;
    }
    if (driveMode && key == GLFW_KEY_8) {
        cars[focusedCar].engineMode = EngineMode::Normal;
        return;
    }
    if (driveMode && key == GLFW_KEY_9) {
        cars[focusedCar].engineMode = EngineMode::Push;
        return;
    }
    if (driveMode && key == GLFW_KEY_F5) {
        CarState& focus = cars[focusedCar];
        focus.engineMode = static_cast<EngineMode>((static_cast<int>(focus.engineMode) + 1) % ENGINE_MODE_COUNT);
        return;
    }

    if (showUI && key != GLFW_KEY_1 && key != GLFW_KEY_2 && key != GLFW_KEY_3 && key != GLFW_KEY_4) return;

    switch (key) {
        case GLFW_KEY_TAB:
            cursorDisabled = !cursorDisabled;
            glfwSetInputMode(window, GLFW_CURSOR, cursorDisabled ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
            firstMouse = true;
            ignoreMouseUntil = glfwGetTime() + 0.25;
            break;
        case GLFW_KEY_SPACE:
            carsMoving = !carsMoving;
            std::cout << "Cars: " << (carsMoving ? "moving" : "paused") << std::endl;
            break;
        case GLFW_KEY_C:
            if (driveMode) {
                exitDriveMode();
                std::cout << "Drive mode: off" << std::endl;
            } else {
                enterDriveMode();
                const auto& drv = CAR_SETUPS[focusedCar];
                std::cout << "Drive mode: on (#" << drv.driverNumber << " " << drv.driverName
                          << " - " << TEAMS[drv.teamIndex].name << ")" << std::endl;
            }
            break;
        case GLFW_KEY_V:
            cycleFollowView();
            break;
        case GLFW_KEY_T:
            skyTime = skyTime < 5.0f ? 6.2f : (skyTime < 10.0f ? 12.0f : (skyTime < 16.0f ? 18.3f : 0.5f));
            std::cout << "Sky time: " << skyTime << " h" << std::endl;
            break;
        case GLFW_KEY_B:
            if (driveMode) {
                std::cout << "Exit drive mode to switch car" << std::endl;
            } else {
                focusedCar = (focusedCar + 1) % CAR_COUNT;
                radioChannel.changeDriver();
                if (followView == FollowView::Chase) snapChaseCamera();
                const auto& drv = CAR_SETUPS[focusedCar];
                std::cout << "Spotlight car: #" << drv.driverNumber << " " << drv.driverName
                          << " (" << TEAMS[drv.teamIndex].name << ", " << focusedCar + 1 << "/" << CAR_COUNT << ")" << std::endl;
            }
            break;
        case GLFW_KEY_R:
            if (phase == SessionPhase::Qualifying) {
                startQualifyingRound(qualiRound);
                std::cout << "Qualifying lap restarted" << std::endl;
            } else {
                resetFocusedCar();
                std::cout << "Car reset" << std::endl;
            }
            break;
        case GLFW_KEY_E:
        case GLFW_KEY_G: {
            CarState& focus = cars[focusedCar];
            glm::vec3 pos(focus.pose[3]);
            bool raceOrQuali = (phase == SessionPhase::Racing || phase == SessionPhase::Qualifying);
            if (raceOrQuali && key == GLFW_KEY_G) {
                radioChannel.queue(RadioTopic::PitEntry,
                                   "Pit teleport is disabled during a Race. Press Y to box this lap (or F3 to fast-forward if damaged).",
                                   4.0);
                break;
            }
            if (!focus.pitStopActive) {
                if (raceOrQuali) {
                    if (isInsidePitBox(pos, focus.pitStation) && std::abs(focus.speed) < 7.5f &&
                        focus.pitStopCooldown <= 0.0f && servicingCarAtStation(focus.pitStation) < 0) {
                        startPitStop(focusedCar, false);
                    }
                } else if (key == GLFW_KEY_G || isInsidePitLane(pos) ||
                           glm::distance(glm::vec2(pos.x, pos.z), glm::vec2(pitStations[focus.pitStation].x, pitStations[focus.pitStation].z)) < 26.0f) {
                    startPitStop(focusedCar, !isInsidePitBox(pos, focus.pitStation));
                } else {
                    std::cout << "Drive into the Pit Box in front of the Pit Building (or press G in Practice)" << std::endl;
                }
            }
            break;
        }
        case GLFW_KEY_P:
            toggleCameraTour();
            break;
        case GLFW_KEY_1:
            polygonMode = GL_FILL;
            glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
            break;
        case GLFW_KEY_2:
            polygonMode = GL_LINE;
            glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
            break;
        case GLFW_KEY_3:
            polygonMode = GL_POINT;
            glPolygonMode(GL_FRONT_AND_BACK, polygonMode);
            glPointSize(3.0f);
            break;
        case GLFW_KEY_4:
            flatShading = !flatShading;
            std::cout << "Shading: " << (flatShading ? "flat" : "smooth") << std::endl;
            break;
        case GLFW_KEY_K:
            floodlightsEnabled = !floodlightsEnabled;
            std::cout << "Floodlights: " << (floodlightsEnabled ? "on" : "off") << std::endl;
            break;
        case GLFW_KEY_L:
            spotlightsEnabled = !spotlightsEnabled;
            std::cout << "Car spotlight: " << (spotlightsEnabled ? "on" : "off") << std::endl;
            break;
        case GLFW_KEY_Z:
            cars[focusedCar].scale = std::max(0.5f, cars[focusedCar].scale - 0.1f);
            std::cout << "Car scale: " << cars[focusedCar].scale << std::endl;
            break;
        case GLFW_KEY_X:
            cars[focusedCar].scale = std::min(2.0f, cars[focusedCar].scale + 0.1f);
            std::cout << "Car scale: " << cars[focusedCar].scale << std::endl;
            break;
        case GLFW_KEY_F:
            fogEnabled = !fogEnabled;
            std::cout << "Fog: " << (fogEnabled ? "on" : "off") << std::endl;
            break;
        case GLFW_KEY_EQUAL:
            fogDensity = std::min(fogDensity + 0.0005f, 0.01f);
            std::cout << "Fog density: " << fogDensity << std::endl;
            break;
        case GLFW_KEY_MINUS:
            fogDensity = std::max(fogDensity - 0.0005f, 0.0f);
            std::cout << "Fog density: " << fogDensity << std::endl;
            break;
        case GLFW_KEY_O:
            bloomEnabled = !bloomEnabled;
            std::cout << "Bloom: " << (bloomEnabled ? "on" : "off") << std::endl;
            break;
        case GLFW_KEY_LEFT_BRACKET:
            exposure = std::max(0.2f, exposure - 0.1f);
            std::cout << "Exposure: " << exposure << std::endl;
            break;
        case GLFW_KEY_RIGHT_BRACKET:
            exposure = std::min(4.0f, exposure + 0.1f);
            std::cout << "Exposure: " << exposure << std::endl;
            break;
        default:
            break;
    }
}

void initOpenGLWindow() {
    myWindow.Create(Graphics::windowWidth, Graphics::windowHeight, "Monza | Autodromo Nazionale", Graphics::borderlessWindow);
}

void setWindowCallbacks() {
    glfwSetFramebufferSizeCallback(myWindow.getWindow(), windowResizeCallback);
    glfwSetKeyCallback(myWindow.getWindow(), keyboardCallback);
    glfwSetCursorPosCallback(myWindow.getWindow(), mouseCallback);
}

const char* currentModeLabel() {
    if (followView == FollowView::Cockpit) return driveMode ? "Drive / Cockpit" : "Cockpit";
    if (followView == FollowView::TCam) return driveMode ? "Drive / T-Cam" : "T-Cam";
    if (driveMode) return "Drive / Chase";
    if (cameraTour) return "Presentation Tour";
    if (followView == FollowView::Chase) return "Chase Camera";
    return "Free Cam";
}

bool cameraBlocked(const glm::vec3& position) {
    for (const Aabb& box : colliders) {
        if (position.x > box.min.x - CAMERA_RADIUS && position.x < box.max.x + CAMERA_RADIUS &&
            position.y > box.min.y - CAMERA_RADIUS && position.y < box.max.y + CAMERA_RADIUS &&
            position.z > box.min.z - CAMERA_RADIUS && position.z < box.max.z + CAMERA_RADIUS) {
            return true;
        }
    }
    return false;
}

void moveCameraStep(gps::MOVE_DIRECTION direction, float distance) {
    glm::vec3 before = myCamera.getPosition();
    myCamera.move(direction, distance);

    glm::vec3 target = myCamera.getPosition();
    target.x = std::clamp(target.x, sceneMin.x, sceneMax.x);
    target.z = std::clamp(target.z, sceneMin.z, sceneMax.z);

    glm::vec3 resolved = before;
    if (!cameraBlocked(glm::vec3(target.x, before.y, before.z))) resolved.x = target.x;
    if (!cameraBlocked(glm::vec3(resolved.x, before.y, target.z))) resolved.z = target.z;
    myCamera.setPosition(resolved);
}

void pollGamepadInput() {
    static std::array<unsigned char, GLFW_GAMEPAD_BUTTON_LAST + 1> prevButtons{};
    static bool hadConnection = false;

    int found = -1;
    for (int id = GLFW_JOYSTICK_1; id <= GLFW_JOYSTICK_LAST; ++id) {
        if (glfwJoystickPresent(id) == GLFW_TRUE) {
            found = id;
            break;
        }
    }
    if (found < 0) {
        gamepad.connected = false;
        gamepad.isGamepad = false;
        gamepad.joystickId = -1;
        gamepad.name.clear();
        gamepad.steer = gamepad.throttle = gamepad.brake = gamepad.glance = 0.0f;
        gamepad.handbrake = gamepad.ersBoost = gamepad.clutch = false;
        if (hadConnection) prevButtons.fill(0);
        hadConnection = false;
        return;
    }

    gamepad.connected = true;
    gamepad.joystickId = found;
    gamepad.isGamepad = glfwJoystickIsGamepad(found) == GLFW_TRUE;
    const char* joyName = gamepad.isGamepad ? glfwGetGamepadName(found) : glfwGetJoystickName(found);
    gamepad.name = joyName ? joyName : "Controller";

    if (!gamepad.useGamepad()) {
        gamepad.steer = gamepad.throttle = gamepad.brake = gamepad.glance = 0.0f;
        gamepad.handbrake = gamepad.ersBoost = gamepad.clutch = false;
        if (hadConnection) prevButtons.fill(0);
        hadConnection = false;
        return;
    }

    std::array<unsigned char, GLFW_GAMEPAD_BUTTON_LAST + 1> currButtons{};
    GLFWgamepadstate state{};
    if (gamepad.isGamepad && glfwGetGamepadState(found, &state) == GLFW_TRUE) {
        gamepad.steer = -GamepadState::shapeAxis(state.axes[GLFW_GAMEPAD_AXIS_LEFT_X], gamepad.deadzone, gamepad.linearity);
        float rt = state.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER];
        float lt = state.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER];
        if (gamepad.invertPedals) { rt = -rt; lt = -lt; }
        gamepad.throttle = GamepadState::normalizeTrigger(rt, 0.04f);
        gamepad.brake = GamepadState::normalizeTrigger(lt, 0.04f);
        gamepad.ersBoost = state.buttons[GLFW_GAMEPAD_BUTTON_A] == GLFW_PRESS;
        gamepad.handbrake = state.buttons[GLFW_GAMEPAD_BUTTON_B] == GLFW_PRESS;
        gamepad.clutch = state.buttons[GLFW_GAMEPAD_BUTTON_B] == GLFW_PRESS;
        gamepad.glance = (state.buttons[GLFW_GAMEPAD_BUTTON_DPAD_RIGHT] == GLFW_PRESS ? 1.f : 0.f)
                       - (state.buttons[GLFW_GAMEPAD_BUTTON_DPAD_LEFT] == GLFW_PRESS ? 1.f : 0.f);
        for (size_t i = 0; i < currButtons.size(); ++i) currButtons[i] = state.buttons[i];
    } else {
        // Raw steering wheel / non-mapped joystick fallback.
        gamepad.isGamepad = false;
        int axisCount = 0;
        const float* axes = glfwGetJoystickAxes(found, &axisCount);
        gamepad.steer = (axes && axisCount >= 1)
            ? -GamepadState::shapeAxis(axes[0], gamepad.deadzone, gamepad.linearity) : 0.0f;
        float rawThr = (axes && axisCount >= 3) ? axes[2] : (axes && axisCount >= 2 ? -axes[1] : -1.0f);
        float rawBrk = (axes && axisCount >= 4) ? axes[3] : (axes && axisCount >= 2 ? axes[1] : -1.0f);
        if (gamepad.invertPedals) { rawThr = -rawThr; rawBrk = -rawBrk; }
        gamepad.throttle = GamepadState::normalizeTrigger(rawThr, 0.04f);
        gamepad.brake = GamepadState::normalizeTrigger(rawBrk, 0.04f);
        int btnCount = 0;
        const unsigned char* btns = glfwGetJoystickButtons(found, &btnCount);
        auto btn = [&](int idx) { return btns && idx < btnCount && btns[idx] == GLFW_PRESS; };
        gamepad.ersBoost = btn(0);
        gamepad.handbrake = btn(1);
        gamepad.clutch = btn(1);
        gamepad.glance = 0.0f;
        if (btn(4)) currButtons[GLFW_GAMEPAD_BUTTON_LEFT_BUMPER] = GLFW_PRESS;
        if (btn(5)) currButtons[GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER] = GLFW_PRESS;
        if (btn(2)) currButtons[GLFW_GAMEPAD_BUTTON_X] = GLFW_PRESS;
        if (btn(3)) currButtons[GLFW_GAMEPAD_BUTTON_Y] = GLFW_PRESS;
        if (btn(6)) currButtons[GLFW_GAMEPAD_BUTTON_BACK] = GLFW_PRESS;
        if (btn(7)) currButtons[GLFW_GAMEPAD_BUTTON_START] = GLFW_PRESS;
    }

    auto justPressed = [&](int b) {
        return hadConnection && currButtons[b] == GLFW_PRESS && prevButtons[b] != GLFW_PRESS;
    };

    if (!Replay::active() && !pauseMenuOpen && driveMode) {
        if (justPressed(GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER)) requestUpshift(cars[focusedCar]);
        if (justPressed(GLFW_GAMEPAD_BUTTON_LEFT_BUMPER)) requestDownshift(cars[focusedCar]);
        if (justPressed(GLFW_GAMEPAD_BUTTON_Y)) {
            RaceRules& rules = cars[focusedCar].rules;
            bool braking = (gamepad.useKeyboard() && (pressedKeys[GLFW_KEY_S] ||
                           pressedKeys[GLFW_KEY_LEFT_SHIFT] || pressedKeys[GLFW_KEY_RIGHT_SHIFT])) ||
                           gamepad.brake > 0.05f || gamepad.handbrake;
            rules.drsActive = !rules.drsActive && rules.drsAvailable && !braking;
        }
        if (justPressed(GLFW_GAMEPAD_BUTTON_X)) {
            cars[focusedCar].rules.pitLimiter = !cars[focusedCar].rules.pitLimiter;
        }
    }
    if (!Replay::active() && justPressed(GLFW_GAMEPAD_BUTTON_BACK) &&
        (phase == SessionPhase::Racing || phase == SessionPhase::Practice ||
         phase == SessionPhase::Qualifying || phase == SessionPhase::Grid)) {
        cycleFollowView();
    }
    if (!Replay::active() && justPressed(GLFW_GAMEPAD_BUTTON_START) &&
        (phase == SessionPhase::Racing || phase == SessionPhase::Practice || phase == SessionPhase::Qualifying)) {
        setPauseMenuOpen(!pauseMenuOpen);
    }

    prevButtons = currButtons;
    hadConnection = true;
}

void processMovement(float dt) {
    if (driveMode || onboard() || showUI) return;

    float speed = cameraSpeed * dt;
    if (pressedKeys[GLFW_KEY_LEFT_SHIFT] || pressedKeys[GLFW_KEY_RIGHT_SHIFT]) speed *= 3.0f;

    bool moved = false;
    if (pressedKeys[GLFW_KEY_W]) { moveCameraStep(gps::MOVE_FORWARD, speed); moved = true; }
    if (pressedKeys[GLFW_KEY_S]) { moveCameraStep(gps::MOVE_BACKWARD, speed); moved = true; }
    if (pressedKeys[GLFW_KEY_A]) { moveCameraStep(gps::MOVE_LEFT, speed); moved = true; }
    if (pressedKeys[GLFW_KEY_D]) { moveCameraStep(gps::MOVE_RIGHT, speed); moved = true; }

    if (moved && cameraTour) cameraTour = false;
}

void chaseDesired(const CarState& state, glm::vec3& position, glm::vec3& target) {
    glm::vec3 heading = glm::normalize(glm::vec3(state.renderPose[0][0], 0.0f, state.renderPose[0][2]));
    glm::vec3 chaseDir = heading;
    if (state.manual) {
        float speed = glm::length(glm::vec2(state.velocity.x, state.velocity.z));
        float forwardDot = glm::dot(state.velocity, heading);
        if (speed > 3.0f && forwardDot > 0.0f) {
            glm::vec3 velDir = glm::normalize(glm::vec3(state.velocity.x, 0.0f, state.velocity.z));
            float velWeight = 0.45f * glm::clamp((speed - 3.0f) / 15.0f, 0.0f, 1.0f);
            chaseDir = glm::normalize(glm::mix(heading, velDir, velWeight));
        }
    }
    glm::vec3 carPosition(state.renderPose[3]);
    // Keep the chase view inside narrow streets and below the tunnel beams.
    const bool narrow = trackHalfWidth < 6.f;
    float distance = (narrow ? 6.0f : 8.0f) * state.scale;
    float height = narrow ? std::min(3.6f, 3.2f * state.scale) : 5.5f * state.scale;
    position = carPosition - chaseDir * distance + glm::vec3(0.0f, height, 0.0f);
    target = carPosition + heading * (5.0f * state.scale) + glm::vec3(0.0f, 1.0f * state.scale, 0.0f);
}

void snapChaseCamera() {
    chaseDesired(cars[focusedCar], chasePosition, chaseTarget);
}

void cycleFollowView() {
    cameraTour = false;
    switch (followView) {
        case FollowView::Free: followView = FollowView::Chase; break;
        case FollowView::Chase: followView = FollowView::Cockpit; break;
        case FollowView::Cockpit: followView = FollowView::TCam; break;
        case FollowView::TCam:
            followView = driveMode ? FollowView::Chase : FollowView::Free;
            break;
    }
    snapChaseCamera();
    if (followView == FollowView::Free) myCamera.setView(chasePosition, chaseTarget);
    std::cout << "Camera: " << currentModeLabel() << std::endl;
}

void toggleCameraTour() {
    if (phase == SessionPhase::Racing) return;
    cameraTour = !cameraTour;
    tourTime = 0.0f;
    if (cameraTour) {
        followView = FollowView::Free;
        if (driveMode) exitDriveMode();
    }
    std::cout << "Camera tour: " << (cameraTour ? "on" : "off") << std::endl;
}

void updateChaseCamera(float dt) {
    glm::vec3 position;
    glm::vec3 target;
    chaseDesired(cars[focusedCar], position, target);

    float blend = 1.0f - std::exp(-(trackHalfWidth < 6.f ? 12.f : 6.f) * dt);
    chasePosition = glm::mix(chasePosition, position, blend);
    chaseTarget = glm::mix(chaseTarget, target, blend);
    chasePosition.y = std::max(chasePosition.y, 1.0f);
    myCamera.setView(chasePosition, chaseTarget);
}

void updateOnboardCamera(float dt) {
    const CarState& car = cars[focusedCar];
    const bool cockpit = followView == FollowView::Cockpit;
    const float speed = carsMoving ? groundSpeed(car) : 0.0f;
    const float blend = 1.0f - std::exp(-8.0f * dt);
    auto& head = headMotion;
    float acceleration = carsMoving ? (speed - car.prev.speed) / FIXED_DT : 0.0f;
    head.accel = glm::mix(head.accel, glm::clamp(acceleration / 18.f, -1.f, 1.f), blend);
    head.speedFraction = glm::mix(head.speedFraction, glm::clamp(speed / DRIVE_MAX_SPEED, 0.f, 1.f), blend);
    head.steer = glm::mix(head.steer, glm::clamp(car.steerAngle * 2.f, -1.f, 1.f), blend);
    const float kbGlance = gamepad.useKeyboard()
        ? float(pressedKeys[GLFW_KEY_RIGHT]) - float(pressedKeys[GLFW_KEY_LEFT]) : 0.0f;
    const float gpGlance = gamepad.useGamepad() ? gamepad.glance : 0.0f;
    float glance = glm::clamp(kbGlance + gpGlance, -1.f, 1.f);
    head.glance = glm::mix(head.glance, glance, 1.f - std::exp(-12.f * dt));
    head.vibrationPhase = std::fmod(head.vibrationPhase + dt * 68.f, 6.2831853f);
    // Model space is +X forward, +Y up, +Z right. The interpolated body
    // transform already includes suspension pitch, roll, kerb motion and scale.
    glm::vec3 eye = cockpit ? glm::vec3(-0.06f, 0.76f, 0) : glm::vec3(-0.40f, 1.115f, 0);
    float gridVib = (phase == SessionPhase::Grid || clutchHeld) ? (0.0005f + 0.0022f * gridRevs) : 0.0f;
    eye.x -= 0.015f * head.accel;
    eye.y += (0.002f * head.speedFraction + gridVib) * std::sin(head.vibrationPhase);
    eye.z += 0.014f * head.steer;
    float yaw = glm::radians(48.f * head.glance - 6.f * head.steer);
    float pitch = glm::radians((cockpit ? -4.f : -10.f) + 1.8f * head.accel);
    float roll = glm::radians(1.7f * head.steer);
    glm::vec3 forward(std::cos(yaw)*std::cos(pitch), std::sin(pitch), std::sin(yaw)*std::cos(pitch));
    glm::vec3 position = glm::vec3(car.bodyTransform * glm::vec4(eye, 1));
    glm::mat3 basis(car.renderPose);
    glm::vec3 target = position + basis * forward;
    glm::vec3 up = basis * glm::vec3(0, std::cos(roll), std::sin(roll));
    myCamera.setView(position, target);
    view = glm::lookAt(position, target, up);
}

void updateCamera(float dt) {
    if (phase == SessionPhase::Menu || phase == SessionPhase::Garage || phase == SessionPhase::RaceSetup) {
        menuOrbitAngle += dt * 0.14f;
        const CarState& hero = cars[selectedDriver];
        glm::vec3 carPos(hero.renderPose[3]);
        glm::vec3 forward(std::cos(hero.yaw), 0.0f, -std::sin(hero.yaw));
        glm::vec3 right(std::sin(hero.yaw), 0.0f, std::cos(hero.yaw));
        float sway = std::sin(menuOrbitAngle) * 0.28f;
        glm::vec3 desiredPos = carPos + forward * (6.2f + std::cos(menuOrbitAngle) * 0.6f)
                             + right * (3.4f + sway * 2.2f)
                             + glm::vec3(0.0f, 2.05f, 0.0f);
        glm::vec3 desiredTarget = carPos + forward * 0.4f - right * 0.85f + glm::vec3(0.0f, 0.62f, 0.0f);
        static bool menuCamInit = false;
        static glm::vec3 menuCamPos(0.0f), menuCamTarget(0.0f);
        if (!menuCamInit) {
            menuCamPos = desiredPos;
            menuCamTarget = desiredTarget;
            menuCamInit = true;
        } else {
            float blend = 1.0f - std::exp(-5.0f * dt);
            menuCamPos = glm::mix(menuCamPos, desiredPos, blend);
            menuCamTarget = glm::mix(menuCamTarget, desiredTarget, blend);
        }
        myCamera.setView(menuCamPos, menuCamTarget);
        view = myCamera.getViewMatrix();
        return;
    }

    static FollowView lastView = FollowView::Free;
    static int lastDriver = -1;
    static bool lastTour = false;
    if (lastView != followView || lastDriver != focusedCar || lastTour != cameraTour) {
        headMotion = {};
        taaFirstFrame = true;
        lastView = followView;
        lastDriver = focusedCar;
        lastTour = cameraTour;
    }
    if (onboard()) {
        updateOnboardCamera(dt);
        return;
    }
    if (cameraTour) {
        tourTime += dt;
        glm::vec3 tangent;
        glm::vec3 center = samplePath(tourTime * 62, tangent);
        glm::vec3 position = center - tangent * 85.f + glm::vec3(-tangent.z*55,66,tangent.x*55);
        myCamera.setView(position, center);
    } else if (followView == FollowView::Chase) {
        updateChaseCamera(dt);
    }

    view = myCamera.getViewMatrix();
}

void updateRaceAudio(float dt) {
    if (!audioReady) return;
    const bool replay = Replay::active();
    const int audioDriver = replay ? Replay::driver() : focusedCar;
    const auto& displayCars = Replay::sceneCars();
    const auto& car = displayCars[audioDriver];
    glm::vec3 listener = myCamera.getPosition(), source(car.renderPose[3]);
    float distance = glm::distance(listener, source);
    bool external = replay || cameraTour || (followView == FollowView::Free);
    static int lastDriver = -1;
    static bool lastExternal = false;
    static float previousDistance = 0;
    RaceAudio::Frame frame;
    frame.driver = audioDriver;
    frame.mix = audioMix;
    frame.radioTone = radioChannel.toneSequence;
    frame.startTone = startBeepSeq;
    frame.startToneHz = startBeepHz;
    if (external) {
        frame.proximity = 1.0f / (1 + distance * 0.025f);
        if (lastDriver == audioDriver && lastExternal && dt > 0) {
            float radialSpeed = (distance - previousDistance) / dt;
            if (std::abs(radialSpeed) < 120) frame.doppler = glm::clamp(343.f/(343.f+radialSpeed),0.89f,1.12f);
        }
    }
    lastDriver = audioDriver;
    lastExternal = external;
    previousDistance = distance;
    if (replay ? Replay::playing() : carsMoving) {
        frame.speed = groundSpeed(car);
        frame.rpm = car.rpm;
        frame.gear = car.gear;
        if (!car.pitStopActive && car.pitRoute == PitRoute::Racing) {
            frame.throttle = car.audioThrottle;
            frame.slip = car.audioSlip;
        }
        frame.water = replay ? std::max(Replay::scene().wetness, Replay::scene().rain)
                             : std::max(trackWetness, weather.rain);
        glm::vec3 velocity = (glm::vec3(car.pose[3])-car.prev.position)/FIXED_DT;
        for (const auto& other : displayCars) {
            glm::vec3 pos(other.renderPose[3]);
            if (other.pitStopActive) {
                float p = other.pitStopTimer / other.pitServiceDuration;
                frame.gun = std::max(frame.gun, glm::smoothstep(0.20f,0.28f,p)*(1-glm::smoothstep(0.70f,0.78f,p))
                          / (1+0.07f*glm::distance(pos,listener)));
            }
            if (replay || &other == &car || phase == SessionPhase::Qualifying) continue;
            float relative = glm::length((glm::vec3(other.pose[3])-other.prev.position)/FIXED_DT - velocity);
            if (relative > 120) continue; // Ignore repositioning.
            float near = 1-glm::smoothstep(2.f,20.f,glm::distance(source,pos));
            frame.pass = std::max(frame.pass, near * glm::smoothstep(3.f,22.f,relative)
                                             * glm::smoothstep(15.f,32.f,std::max(frame.speed,groundSpeed(other))));
        }
    }
    if (!replay && (phase == SessionPhase::Grid || clutchHeld)) {
        frame.freeRevs = gridRevs;
        frame.rpm = ENGINE_IDLE_RPM + (ENGINE_REDLINE_RPM - ENGINE_IDLE_RPM) * gridRevs;
        frame.gear = cars[focusedCar].gear;
        const float kbThr = (gamepad.useKeyboard() && pressedKeys[GLFW_KEY_W]) ? 1.f : 0.f;
        const float gpThr = gamepad.useGamepad() ? gamepad.throttle : 0.f;
        frame.throttle = std::max(kbThr, gpThr);
    }
    if (replay ? !Replay::playing() :
        (pauseMenuOpen || phase == SessionPhase::Menu || phase == SessionPhase::Garage || phase == SessionPhase::RaceSetup ||
         phase == SessionPhase::QualiResults || phase == SessionPhase::Finished)) frame.mix.muted = true;
    RaceAudio::submit(frame);
}

void cleanup() {
    RaceAudio::stop();
    Performance::shutdown();
    shutdownImGui();
    destroyOcclusionResources();
    destroyPostProcessFBOs();
    sceneAssets.clear();
    for (auto& asset : carBodies) asset.reset();
    for (auto& asset : carHelmets) asset.reset();
    for (auto& asset : carFrontWings) asset.reset();
    for (auto& asset : carDrsFlaps) asset.reset();
    for (auto& asset : carWheels) asset.reset();
    paceCarAsset.reset();
    crowdAsset.reset();
    for (auto& tree : pineTrees) tree.reset();
    reducedCrowd.reset();
    reducedBody.reset();
    mediumWheel.reset();
    lowWheel.reset();
    pitBoxAsset.reset();
    pitMechanicAsset.reset();
    if (detailNormalMap) { glDeleteTextures(1, &detailNormalMap); detailNormalMap = 0; }
    if (roughnessMap) { glDeleteTextures(1, &roughnessMap); roughnessMap = 0; }
    if (racingLineVAO) { glDeleteVertexArrays(1, &racingLineVAO); racingLineVAO = 0; }
    if (racingLineVBO) { glDeleteBuffers(1, &racingLineVBO); racingLineVBO = 0; }
    if (racingLineShader.shaderProgram) { glDeleteProgram(racingLineShader.shaderProgram); racingLineShader.shaderProgram = 0; }
    myWindow.Delete();
}

