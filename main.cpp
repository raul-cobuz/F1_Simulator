#include "Graphics.hpp"
#include "Performance.hpp"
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

int main(int argc, char** argv) {
    bool benchmark = false;
    bool capture = false;
    fs::path report = "benchmark.csv";
    fs::path captureDir;
    int quality = 2, percent = 100;
    Graphics::Scaling scaling;
    for (int i = 1; i < argc; ++i) {
        const std::string option = argv[i];
        if (option == "--benchmark") {
            benchmark = true;
            if (i + 1 < argc && argv[i+1][0] != '-') report = argv[++i];
        } else if (option == "--capture" && i + 1 < argc) {
            capture = true;
            captureDir = argv[++i];
        } else if (option == "--overlay") {
            Performance::overlay = true;
        } else if (option == "--preset" && i + 1 < argc) {
            const std::string name = argv[++i];
            quality = name == "low" ? 0 : name == "medium" ? 1 : name == "high" ? 2 : -1;
            if (quality < 0) {
                std::cerr << "Expected --preset low, medium or high\n";
                return EXIT_FAILURE;
            }
        } else if (option == "--upscaler" && i + 1 < argc) {
            const std::string name = argv[++i];
            if (name == "temporal") Graphics::upscaler = Graphics::Upscaler::Temporal;
            else if (name == "taa") Graphics::upscaler = Graphics::Upscaler::TAA;
            else {
                std::cerr << "Expected --upscaler temporal or taa\n";
                return EXIT_FAILURE;
            }
        } else if (option == "--sharpening" && i + 1 < argc) {
            try {
                const float value = std::stof(argv[++i]);
                if (!std::isfinite(value) || value < 0.f || value > 1.f) throw std::out_of_range("range");
                Graphics::sharpening = value;
            } catch (...) {
                std::cerr << "Expected --sharpening from 0.0 to 1.0\n";
                return EXIT_FAILURE;
            }
        } else if (option == "--size" && i + 1 < argc) {
            const std::string value = argv[++i];
            const auto sep = value.find('x');
            if (sep == std::string::npos) {
                std::cerr << "Expected --size WxH (e.g. 1920x1080)\n";
                return EXIT_FAILURE;
            }
            try {
                const int w = std::stoi(value.substr(0, sep));
                const int h = std::stoi(value.substr(sep + 1));
                if (w < 320 || h < 200 || w > 7680 || h > 4320) throw std::out_of_range("range");
                Graphics::windowWidth = w;
                Graphics::windowHeight = h;
            } catch (...) {
                std::cerr << "Expected --size WxH (e.g. 1920x1080)\n";
                return EXIT_FAILURE;
            }
        } else if (option == "--zprepass" && i + 1 < argc) {
            const std::string value = argv[++i];
            if (value == "1" || value == "on" || value == "true") zPrepassEnabled = true;
            else if (value == "0" || value == "off" || value == "false") zPrepassEnabled = false;
            else {
                std::cerr << "Expected --zprepass 0|1\n";
                return EXIT_FAILURE;
            }
        } else if (option == "--dynamic") {
            scaling.automatic = true;
        } else if ((option == "--scale" || option == "--min-scale" || option == "--max-scale" ||
                    option == "--target-fps") && i + 1 < argc) {
            const std::string value = argv[++i];
            const int n = !value.empty() && value.size() <= 3 && value.find_first_not_of("0123456789") == std::string::npos
                ? std::stoi(value) : -1;
            if (option == "--target-fps") {
                if (std::find(Graphics::targets.begin(), Graphics::targets.end(), n) == Graphics::targets.end()) {
                    std::cerr << "Expected target FPS of 30, 60, 90, 120 or 144\n";
                    return EXIT_FAILURE;
                }
                scaling.target = n;
            } else if (n < 50 || n > 100) {
                std::cerr << "Expected scale from 50 to 100\n";
                return EXIT_FAILURE;
            } else if (option == "--scale") percent = n;
            else if (option == "--min-scale") scaling.minimum = n;
            else scaling.maximum = n;
        } else {
            std::cerr << "Usage: opengl_app [--benchmark [file.csv]] [--capture dir] [--overlay] [--size WxH] [--preset low|medium|high] [--scale 50..100] [--dynamic] [--target-fps 30|60|90|120|144] [--min-scale N] [--max-scale N] [--upscaler temporal|taa] [--sharpening 0.0..1.0]\n";
            return EXIT_FAILURE;
        }
    }
    if (scaling.minimum > scaling.maximum) {
        std::cerr << "Minimum scale exceeds maximum scale\n";
        return EXIT_FAILURE;
    }
    if (benchmark || capture) Graphics::borderlessWindow = true;
    Graphics::apply(quality, percent);
    Graphics::configure(scaling, percent);
    try {
        if (benchmark) report = fs::absolute(report);
        if (capture) captureDir = fs::absolute(captureDir);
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
        if (capture) {
            Performance::captureComparison(captureDir);
            cleanup();
            return EXIT_SUCCESS;
        }
        if (benchmark) {
            Performance::benchmark(report);
            cleanup();
            return EXIT_SUCCESS;
        }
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
              << "O: bloom | [ / ]: exposure | T: sky time | H: UI panel | J: live timing | F4: instant replay | F6: performance | N: mute audio | Esc: quit" << std::endl;

    glCheckError();

    lastFrameTime = (float)glfwGetTime();
    // Accumulate fractional ticks to avoid rounding down a full 0.1 s frame.
    double pendingTicks = 0.0;

    while (!glfwWindowShouldClose(myWindow.getWindow())) {
        Performance::beginFrame();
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
        Performance::display();
        ImGui::Render();
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, fbWidth, fbHeight);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glPolygonMode(GL_FRONT_AND_BACK, polygonMode);

        Performance::endCpu();
        glfwPollEvents();
        glfwSwapBuffers(myWindow.getWindow());
        Performance::endFrame();

        glCheckError();
    }

    cleanup();

    return EXIT_SUCCESS;
}
