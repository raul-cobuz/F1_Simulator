#include "Graphics.hpp"
#include "Performance.hpp"
#include "Game.hpp"
#include "imgui.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <numeric>
#include <stdexcept>

namespace Performance {
bool overlay = false;
bool recording = false;
unsigned drawCalls = 0;

namespace {
using Clock = std::chrono::steady_clock;
constexpr const char* names[] = {"Shadows", "Planar", "World", "SSAO", "Effects",
                                 "SSR", "Fog", "TAA", "Bloom", "Composite", "CAS"};
static_assert(std::size(names) == Count);
struct Sample {
    double frame = 0, cpu = 0;
    std::array<double, Count> passes{};
    unsigned draws = 0, models = 0, triangles = 0;
    int pines = 0;
    int scale = 100, width = 0, height = 0;
    unsigned generation = 0;
    bool warmup = false;
    double worldCpu = 0;
    unsigned worldDraws = 0;
    double gpu() const { return std::accumulate(passes.begin(), passes.end(), 0.0); }
};
struct Slot {
    GLuint queries[Count]{};
    bool used[Count]{};
    Sample sample;
};
std::array<Slot, 12> queue;
size_t head = 0, pending = 0;
Slot* active = nullptr;
Pass current = Count;
bool initialized = false, gpuTimers = false, benchmarking = false;
float fixedTime = 0;
Clock::time_point start;
std::vector<Sample> samples;
constexpr int history = 120;

double elapsed() {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// Poll the oldest frame first. Only the offline benchmark waits for outstanding work.
void collect(bool wait) {
    while (pending) {
        auto& slot = queue[head];
        for (int i = 0; i < Count; ++i) {
            if (!slot.used[i]) continue;
            if (!wait) {
                GLint ready = 0;
                glGetQueryObjectiv(slot.queries[i], GL_QUERY_RESULT_AVAILABLE, &ready);
                if (!ready) return;
            }
            GLuint64 ns = 0;
            glGetQueryObjectui64v(slot.queries[i], GL_QUERY_RESULT, &ns);
            slot.sample.passes[i] = double(ns) / 1e6;
            slot.used[i] = false;
        }
        const Sample& sample = slot.sample;
        if (Graphics::scaling.automatic)
            Graphics::observe(gpuTimers ? sample.gpu() : sample.frame, sample.generation, gpuTimers);
        if (!sample.warmup && (overlay || benchmarking)) {
            if (!benchmarking && samples.size() == history) samples.erase(samples.begin());
            samples.push_back(sample);
        }
        head = (head + 1) % queue.size();
        --pending;
    }
}

double percentile(std::vector<double> values, double fraction) {
    std::sort(values.begin(), values.end());
    return values[size_t(std::ceil(fraction * values.size())) - 1];
}
}

float animationTime() { return benchmarking ? fixedTime : float(glfwGetTime()); }

void beginFrame() {
    if (!overlay && !benchmarking && !Graphics::scaling.automatic) {
        if (!samples.empty() || pending) {
            samples.clear();
            pending = head = 0;
            for (auto& slot : queue) std::fill_n(slot.used, Count, false);
        }
        return;
    }
    if (!initialized) {
        GLint bits = 0;
        glGetQueryiv(GL_TIME_ELAPSED, GL_QUERY_COUNTER_BITS, &bits);
        gpuTimers = bits > 0;
        if (gpuTimers) for (auto& slot : queue) glGenQueries(Count, slot.queries);
        initialized = true;
    }
    start = Clock::now();
    collect(false);
    if (pending == queue.size()) {
        if (!benchmarking) return;
        collect(true);
    }
    active = &queue[(head + pending) % queue.size()];
    active->sample = {};
    active->sample.generation = Graphics::generation;
    active->sample.scale = Graphics::scale;
    drawCalls = 0;
    recording = true;
}

void pass(Pass next) {
    if (!recording) return;
    if (current == World) {
        active->sample.worldCpu = elapsed() - active->sample.worldCpu;
        active->sample.worldDraws = drawCalls - active->sample.worldDraws;
    }
    if (next == World) {
        active->sample.worldCpu = elapsed();
        active->sample.worldDraws = drawCalls;
    }
    if (gpuTimers && current != Count) glEndQuery(GL_TIME_ELAPSED);
    current = next;
    if (!gpuTimers) return;
    if (next != Count) {
        active->used[next] = true;
        glBeginQuery(GL_TIME_ELAPSED, active->queries[next]);
    }
}

void endScene() {
    if (!recording) return;
    pass(Count);
    active->sample.width = Graphics::width;
    active->sample.height = Graphics::height;
    active->sample.draws = drawCalls;
    active->sample.models = mainViewStats.models;
    active->sample.triangles = mainViewStats.submittedTriangles;
    active->sample.pines = visiblePineCount;
    recording = false;
}

void endCpu() {
    if (active) active->sample.cpu = elapsed();
}

void endFrame() {
    if (!active) return;
    active->sample.frame = elapsed();
    active = nullptr;
    ++pending;
}

void shutdown() {
    if (gpuTimers) for (auto& slot : queue) glDeleteQueries(Count, slot.queries);
    initialized = gpuTimers = false;
}

void display() {
    if (!overlay) return;
    const bool timing = !Replay::active() && showLiveTiming && !cameraTour && followView != FollowView::Free &&
        (phase == SessionPhase::Racing || phase == SessionPhase::Practice || phase == SessionPhase::Qualifying);
    const auto size = ImGui::GetIO().DisplaySize;
    const bool left = timing && !showUI;
    const bool below = timing && showUI;
    ImGui::SetNextWindowPos(ImVec2(left ? 12.f : size.x - 12.f, below ? size.y - 12.f : 12.f),
                            ImGuiCond_Always, ImVec2(left ? 0.f : 1.f, below ? 1.f : 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 2));
    ImGui::SetNextWindowBgAlpha(.91f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(13,11));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.f);
    ImGui::Begin("##Performance", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                 ImGuiWindowFlags_NoFocusOnAppearing |
                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
    const ImVec4 mint(.31f,.92f,.77f,1);
    ImGui::TextColored(mint, "PERFORMANCE    %d x %d    [F6]", fbWidth, fbHeight);
    ImGui::TextDisabled("%s   %d%%   Scene %d x %d", Graphics::custom() ? "Custom" : Graphics::preset().name,
                        Graphics::scale, Graphics::width, Graphics::height);
    ImGui::TextDisabled("%s   CAS %.0f%%", taaEnabled ? Graphics::upscalerName() : "AA Off",
                        Graphics::sharpening * 100.f);
    if (Graphics::scaling.automatic) {
        const auto& cfg = Graphics::scaling;
        ImGui::TextColored(mint, "Auto %d FPS   %d-%d%%", cfg.target, cfg.minimum, cfg.maximum);
        ImGui::TextDisabled("%s %.2f ms   Budget %.2f ms", gpuTimers ? "GPU avg" : "Frame avg",
                            Graphics::controller.average, 1000.0 / cfg.target);
    }
    if (samples.empty()) {
        ImGui::TextDisabled("Collecting frames...");
    } else {
        std::vector<double> times;
        float graph[history];
        double sum = 0, cpu = 0, gpu = 0;
        std::array<double, Count> costs{};
        for (const auto& s : samples) {
            graph[times.size()] = float(s.frame);
            times.push_back(s.frame);
            sum += s.frame;
            cpu += s.cpu;
            gpu += s.gpu();
            for (int i = 0; i < Count; ++i) costs[i] += s.passes[i];
        }
        const double n = samples.size();
        ImGui::Text("%.1f FPS     %.2f ms / frame", 1000*n/sum, sum/n);
        ImGui::Text("P95 %.2f ms    Peak %.2f ms", percentile(times,.95), *std::max_element(times.begin(),times.end()));
        ImGui::PushStyleColor(ImGuiCol_PlotLines, mint);
        ImGui::PlotLines("##frame",graph,int(n),0,nullptr,0.f,float(std::max(33.33, percentile(times,.99))),ImVec2(244,36));
        ImGui::PopStyleColor();
        ImGui::Text("CPU %.2f ms", cpu/n);
        if (gpuTimers) {
            ImGui::SameLine();
            ImGui::Text("  GPU %.2f ms", gpu/n);
            ImGui::Separator();
            const int hottest = int(std::max_element(costs.begin(), costs.end()) - costs.begin());
            for (int i = 0; i < Count; ++i) {
                if (i%2) ImGui::SameLine(137);
                ImGui::TextColored(i == hottest ? mint : ImGui::GetStyleColorVec4(ImGuiCol_Text),
                                   "%-9s %5.2f", names[i], costs[i]/n);
            }
        } else ImGui::TextDisabled("GPU timers unavailable");
        const auto& s = samples.back();
        ImGui::Separator();
        ImGui::Text("Scene draws   %u", s.draws);
        ImGui::Text("Main models   %u   Pines %d", s.models, s.pines);
        ImGui::Text("Mesh triangles   %u", s.triangles);
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
}

namespace {
constexpr int warmup = 16, measured = 64, sections = 3;

void setBenchmarkScene(float distance, float height) {
    glm::vec3 tangent;
    const auto eye = samplePath(distance, tangent) + glm::vec3(0, height, 0);
    const auto target = samplePath(distance + 15.f, tangent) + glm::vec3(0, .8f, 0);
    myCamera.setView(eye, target);
    view = myCamera.getViewMatrix();
    for (int c = 0; c < CAR_COUNT; ++c) {
        auto& car = cars[c];
        const float d = distance + 10.f + 9.f*c;
        const auto pos = lanePoint(d, (c%2 ? 1.f : -1.f) * 1.65f);
        samplePath(d, tangent);
        car.yaw = std::atan2(-tangent.z, tangent.x);
        car.pitch = std::asin(glm::clamp(tangent.y, -1.f, 1.f));
        car.pose = buildCarPose(pos, car.yaw, 0.f, car.pitch);
        car.speed = 48.f;
        car.wheelSpin.fill(-fixedTime * car.speed / .36f);
        syncCarRenderState(car);
    }
}

void writeResults(std::ostream& out, const std::string& circuit, const char* conditions) {
    std::vector<double> frames, cpus, gpus;
    for (size_t i = 0; i < samples.size(); ++i) {
        const auto& s = samples[i];
        frames.push_back(s.frame);
        cpus.push_back(s.cpu);
        gpus.push_back(s.gpu());
        out << std::quoted(circuit) << ',' << conditions << ',' << fbWidth << ',' << fbHeight
            << ',' << i/measured << ',' << i%measured << ',' << s.frame << ',' << s.cpu << ',';
        if (gpuTimers) out << s.gpu();
        for (double ms : s.passes) {
            out << ',';
            if (gpuTimers) out << ms;
        }
        out << ',' << s.draws << ',' << s.models << ',' << s.triangles << ',' << s.pines
            << ',' << Graphics::preset().name << ',' << s.scale << ',' << s.width
            << ',' << s.height << ',' << s.worldCpu << ',' << s.worldDraws
            << ',' << Graphics::scaling.automatic << ',' << Graphics::scaling.target
            << ',' << Graphics::scaling.minimum << ',' << Graphics::scaling.maximum
            << ',' << (taaEnabled ? Graphics::upscalerName() : "Off") << ',' << Graphics::sharpening << '\n';
    }
    out.flush();
    if (!out) throw std::runtime_error("Could not write benchmark results");
    const double mean = std::accumulate(frames.begin(), frames.end(), 0.) / frames.size();
    std::cout << std::fixed << std::setprecision(2) << circuit << " / " << conditions
              << " | " << frames.size() << " frames | " << 1000/mean << " FPS"
              << " | frame median " << percentile(frames,.5) << " ms | p95 " << percentile(frames,.95)
              << " ms | CPU median " << percentile(cpus,.5) << " ms";
    if (gpuTimers) std::cout << " | GPU median " << percentile(gpus,.5) << " ms";
    const double scaleSum = std::accumulate(samples.begin(), samples.end(), 0.0,
        [](double total, const Sample& sample) { return total + sample.scale; });
    std::cout << " | average scale " << scaleSum / samples.size() << "%" << std::endl;
}
}

void benchmark(const std::filesystem::path& output) {
    if (std::filesystem::exists(output))
        throw std::runtime_error("Benchmark output already exists. Choose a new CSV path: " + output.string());
    std::ofstream out(output);
    if (!out) throw std::runtime_error("Cannot create " + output.string());
    out << "circuit,weather,width,height,section,frame,frame_ms,cpu_ms,gpu_ms";
    for (auto name : names) out << ',' << name << "_ms";
    out << ",scene_draws,main_models,main_mesh_triangles,main_pines,preset,scale_percent,render_width,render_height,world_cpu_ms,world_draws,auto_scale,target_fps,min_scale,max_scale,upscaler,sharpening\n";
    std::cout << Graphics::preset().name << " at " << Graphics::scale << "% | scene "
              << Graphics::width << " x " << Graphics::height
              << " | " << (taaEnabled ? Graphics::upscalerName() : "AA Off")
              << " | CAS " << std::fixed << std::setprecision(2) << Graphics::sharpening << std::endl;
    benchmarking = true;
    glfwSwapInterval(0);
    GLFWwindow* window = myWindow.getWindow();
    updateProjection(fbWidth, fbHeight);
    skyTime = 12.f;
    skyAnimated = false;
    carsMoving = true;
    samples.reserve(sections * measured);
    for (size_t track = 0; track < circuitCatalog().size(); ++track) {
        if (track) selectCircuit(int(track));
        const float starts[] = {lapLength - 100.f, 380.f, lapLength * .63f};
        for (int wet = 0; wet < 2; ++wet) {
            const char* conditions = wet ? "Wet" : "Dry";
            const auto& name = circuitCatalog()[track].name;
            glfwSetWindowTitle(window, ("Benchmark | " + name + " | " + conditions).c_str());
            weather.rain = weather.wetness = float(wet);
            samples.clear();
            if (Graphics::scaling.automatic) {
                Graphics::scale = std::clamp(Graphics::manualScale, Graphics::scaling.minimum, Graphics::scaling.maximum);
                Graphics::resetTiming();
            }
            for (int section = 0; section < sections; ++section) {
                taaFirstFrame = true;
                cloudTime = 0.f;
                rng.seed(2024 + section);
                rainParticles.assign(rainParticles.size(), RainParticle{});
                rainParticleCursor = 0;
                sprayAccumulator.fill(0);
                // Respawn drops around the camera during the unmeasured lead-in.
                std::fill(rainDrops.begin(), rainDrops.end(), glm::vec3(0,-10,0));
                for (int frame = -warmup; frame < measured; ++frame) {
                    if (glfwWindowShouldClose(window) || glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
                        throw std::runtime_error("Benchmark cancelled");
                    int w, h;
                    glfwGetFramebufferSize(window, &w, &h);
                    if (w != fbWidth || h != fbHeight)
                        throw std::runtime_error("Framebuffer size changed during benchmark");
                    if (frame == 0) glFinish();
                    if (frame >= 0 || Graphics::scaling.automatic) {
                        beginFrame();
                        active->sample.warmup = frame < 0;
                    }
                    fixedTime = float(frame + warmup) / 60.f;
                    setBenchmarkScene(starts[section] + .8f * frame, section == 2 ? 5.f : 1.6f);
                    renderScene(1.f/60.f);
                    endCpu();
                    glfwPollEvents();
                    glfwSwapBuffers(window);
                    endFrame();
                }
                collect(true);
                if (glGetError() != GL_NO_ERROR) throw std::runtime_error("OpenGL error during benchmark");
            }
            writeResults(out, name, conditions);
        }
    }
    std::cout << "Benchmark saved to " << output << std::endl;
}

void captureComparison(const std::filesystem::path& directory) {
    std::filesystem::create_directories(directory);
    benchmarking = true;
    glfwSwapInterval(0);
    GLFWwindow* window = myWindow.getWindow();
    updateProjection(fbWidth, fbHeight);
    skyTime = 12.f;
    skyAnimated = false;
    carsMoving = true;

    struct Shot {
        int track;
        bool wet;
        float distanceFraction;
        float height;
        const char* tag;
    };
    // Representative views covering cars, asphalt, barriers, pine vegetation, and distant Monaco buildings.
    const std::array<Shot, 3> shots{{
        {0, false, 0.0f,  1.6f, "monza_dry"},
        {0, true,  0.63f, 5.0f, "monza_wet"},
        {2, false, 0.63f, 5.0f, "monaco_dry"}
    }};

    std::vector<unsigned char> pixels(size_t(fbWidth) * size_t(fbHeight) * 3);
    int loadedTrack = 0;
    for (const auto& shot : shots) {
        if (shot.track != loadedTrack) {
            selectCircuit(shot.track);
            loadedTrack = shot.track;
        }
        weather.rain = weather.wetness = shot.wet ? 1.f : 0.f;
        taaFirstFrame = true;
        cloudTime = 0.f;
        rng.seed(2024);
        rainParticles.assign(rainParticles.size(), RainParticle{});
        rainParticleCursor = 0;
        sprayAccumulator.fill(0);
        std::fill(rainDrops.begin(), rainDrops.end(), glm::vec3(0, -10, 0));

        const float startDist = shot.distanceFraction <= 0.f ? lapLength - 100.f : lapLength * shot.distanceFraction;
        constexpr int frames = 32;
        for (int frame = 0; frame < frames; ++frame) {
            fixedTime = float(frame) / 60.f;
            setBenchmarkScene(startDist + 0.8f * frame, shot.height);
            renderScene(1.f / 60.f);
            glfwPollEvents();
            if (frame == frames - 1) {
                glFinish();
                glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, fbWidth, fbHeight, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
            }
            glfwSwapBuffers(window);
        }
        const auto path = directory / (std::string(shot.tag) + ".ppm");
        std::ofstream out(path, std::ios::binary);
        if (!out) throw std::runtime_error("Cannot write " + path.string());
        out << "P6\n" << fbWidth << ' ' << fbHeight << "\n255\n";
        for (int y = fbHeight - 1; y >= 0; --y) {
            out.write(reinterpret_cast<const char*>(pixels.data() + size_t(y) * size_t(fbWidth) * 3),
                      std::streamsize(fbWidth * 3));
        }
    }
    benchmarking = false;
    std::cout << "Captured comparison frames to " << directory << std::endl;
}
}
