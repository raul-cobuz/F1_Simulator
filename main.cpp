#include "Game.hpp"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"

#include <cmath>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace {
namespace fs = std::filesystem;

#ifdef _WIN32
fs::path executablePath() {
    std::wstring path(512, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (!length) throw std::runtime_error("Could not locate the executable");
        if (length < path.size()) return fs::path(path.substr(0, length));
        path.resize(path.size() * 2);
    }
}
#elif defined(__APPLE__)
fs::path executablePath() {
    uint32_t length = 0;
    _NSGetExecutablePath(nullptr, &length);
    std::vector<char> path(length);
    if (_NSGetExecutablePath(path.data(), &length) != 0)
        throw std::runtime_error("Could not locate the executable");
    return fs::canonical(path.data());
}
#else
fs::path executablePath() {
    return fs::canonical("/proc/self/exe");
}
#endif

void locateResources() {
    const fs::path directory = executablePath().parent_path();
    const auto hasAssets = [](const fs::path& root) {
        return fs::is_regular_file(root / "tracks/circuits.json");
    };
#ifdef __APPLE__
    const fs::path bundleResources = directory.parent_path() / "Resources";
    if (hasAssets(bundleResources)) {
        fs::current_path(bundleResources);
        return;
    }
#endif
    // Build directories in the checkout may sit one level below the assets.
    for (const auto& candidate : {directory, directory.parent_path()}) {
        if (hasAssets(candidate)) {
            fs::current_path(candidate);
            return;
        }
    }
    throw std::runtime_error("Game assets missing. Extract the full simulator package before launching.");
}
}

int main() {
    try {
        locateResources();
        initOpenGLWindow();
        initOpenGLState();
        initShaders();
        initRacingLine();
        initModels();
        initShadowResources();
        initUniforms();
        initLighting();
        initPineCulling();
        initSkybox();
        initRain();
        glfwGetFramebufferSize(myWindow.getWindow(), &fbWidth, &fbHeight);
        initPostProcessQuad();
        createPostProcessFBOs(fbWidth, fbHeight);
        setWindowCallbacks();
        initImGui();
        audioReady = RaceAudio::start();
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
#ifdef _WIN32
        MessageBoxA(nullptr, e.what(), "F1 Simulator", MB_OK | MB_ICONERROR);
#endif
        cleanup();
        return EXIT_FAILURE;
    }

    cursorDisabled = false;
    glfwSetInputMode(myWindow.getWindow(), GLFW_CURSOR, cursorDisabled ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    ignoreMouseUntil = glfwGetTime() + 0.5;

    std::cout << "WASD: move | mouse: look | Shift: boost / handbrake | Tab: capture/release mouse | Space: pause cars\n"
              << "C: drive mode (WASD drive, Shift handbrake) | V: cycle Chase/Cockpit/T-Cam (arrows: glance) | R: reset car | B: switch car\n"
              << "In Drive Mode: Q: DRS | Left Alt: hold ERS boost with throttle | Up/Down (or ./,): shift gears | M: pit limiter (80 km/h)\n"
              << "U: next pit tyres | Y: box this lap / accept pit call | 6 / Backspace: refuse pit call | I: radio report\n"
              << "P: camera tour | 1/2/3: solid/wire/points | 4: flat/smooth | Z/X: scale car\n"
              << "K: floodlights | L: car spotlight | F: fog | -/=: fog density\n"
              << "O: bloom | [ / ]: exposure | T: sky time | H: UI panel | J: live timing | F4: instant replay | N: mute audio | Esc: quit" << std::endl;

    glCheckError();

    lastFrameTime = (float)glfwGetTime();
    // Accumulate fractional ticks to avoid rounding down a full 0.1 s frame.
    double pendingTicks = 0.0;

    while (!glfwWindowShouldClose(myWindow.getWindow())) {
        float now = (float)glfwGetTime();
        deltaTime = std::min(now - lastFrameTime, 0.1f);
        lastFrameTime = now;
        if (Replay::active()) {
            Replay::update(deltaTime);
        } else {
            const int simScale = (fastForwardToPit && !pauseMenuOpen && carsMoving) ? 8 : 1;
            pendingTicks += double(deltaTime) * TICKS_PER_SECOND * simScale;
            const int maxTicks = (TICKS_PER_SECOND / 10) * simScale;
            int ticks = 0;
            while (pendingTicks >= 1.0 && ticks < maxTicks) {
                const SessionPhase tickPhase = phase;
                sessionTick();
                Replay::recordTick(tickPhase);
                pendingTicks -= 1.0;
                ++ticks;
                // sessionTick() can disable fastForwardToPit mid-frame (e.g. upon reaching the pit box).
                if (!fastForwardToPit && simScale > 1) {
                    pendingTicks = 0.0;
                    break;
                }
            }
            const float alpha = static_cast<float>(std::min(pendingTicks, 1.0));
            for (CarState& state : cars) {
                interpolateCarRenderState(state, alpha);
            }

            updateCamera(deltaTime);
        }
        updateRaceAudio(deltaTime);
        renderScene(deltaTime);

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        if (Replay::active()) {
            renderReplayHud();
        } else {
            if (phase == SessionPhase::Qualifying || phase == SessionPhase::Racing || phase == SessionPhase::Practice) {
                if (showUI) renderUI();
                renderLiveTiming();
                renderBroadcastHud();
                renderPowertrainHud();
            }
            if (phase == SessionPhase::Qualifying || phase == SessionPhase::Grid ||
                phase == SessionPhase::Racing || phase == SessionPhase::Practice) {
                radioChannel.update(deltaTime, !audioMix.muted && audioMix.master > 0);
                renderRadioBanner();
            }
            renderGrandPrix();
            renderRaceAlertsHud();
            renderPauseMenu();
        }
        ImGui::Render();
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, fbWidth, fbHeight);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glPolygonMode(GL_FRONT_AND_BACK, polygonMode);

        glfwPollEvents();
        glfwSwapBuffers(myWindow.getWindow());

        glCheckError();
    }

    cleanup();

    return EXIT_SUCCESS;
}
