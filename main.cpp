#include "Game.hpp"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"

#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>

int main(int argc, const char * argv[]) {
    try {
        namespace fs = std::filesystem;
#ifdef __linux__
        const fs::path executable = fs::canonical("/proc/self/exe");
#else
        const fs::path executable = fs::canonical(argv[0]);
#endif
        fs::path resources = executable.parent_path();
        // An in-tree CMake build places its executable one level below the assets.
        if (!fs::is_regular_file(resources / "tracks/circuits.json"))
            resources = resources.parent_path();
        if (!fs::is_regular_file(resources / "tracks/circuits.json")) {
            std::cerr << "Lipsesc resursele. Extrage intregul pachet inainte de pornire.\n";
            return EXIT_FAILURE;
        }
        fs::current_path(resources);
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
              << "O: bloom | [ / ]: exposure | T: sky time | H: UI panel | J: live timing | N: mute audio | Esc: quit" << std::endl;

    glCheckError();

    lastFrameTime = (float)glfwGetTime();
    float accumulator = 0.0f;

    while (!glfwWindowShouldClose(myWindow.getWindow())) {
        float now = (float)glfwGetTime();
        deltaTime = std::min(now - lastFrameTime, 0.1f);
        lastFrameTime = now;
        float simScale = (fastForwardToPit && !pauseMenuOpen && carsMoving) ? 8.0f : 1.0f;
        accumulator += deltaTime * simScale;

        int maxTicks = fastForwardToPit ? 24 : 8;
        int ticks = 0;
        while (accumulator >= FIXED_DT && ticks < maxTicks) {
            sessionTick();
            accumulator -= FIXED_DT;
            ++ticks;
            if (!fastForwardToPit && simScale > 1.0f) {
                accumulator = 0.0f;
                break;
            }
        }

        float alpha = accumulator / FIXED_DT;
        for (CarState& state : cars) {
            interpolateCarRenderState(state, alpha);
        }

        updateCamera(deltaTime);
        updateRaceAudio(deltaTime);
        renderScene(deltaTime);

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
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
