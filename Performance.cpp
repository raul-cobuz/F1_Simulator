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
                                 "SSR", "Fog", "TAA", "Bloom", "Composite"};
static_assert(std::size(names) == Count);
struct Sample {
    double frame = 0, cpu = 0;
    std::array<double, Count> passes{};
    unsigned draws = 0, models = 0, triangles = 0;
    int pines = 0;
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
        if (!benchmarking && samples.size() == history) samples.erase(samples.begin());
        samples.push_back(slot.sample);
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
    if (!overlay && !benchmarking) {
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
    drawCalls = 0;
    recording = true;
}

void pass(Pass next) {
    if (!recording || !gpuTimers) return;
    if (current != Count) glEndQuery(GL_TIME_ELAPSED);
    current = next;
    if (next != Count) {
        active->used[next] = true;
        glBeginQuery(GL_TIME_ELAPSED, active->queries[next]);
    }
}

void endScene() {
    if (!recording) return;
    pass(Count);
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
            << ',' << Graphics::preset().name << ',' << Graphics::scale << ',' << Graphics::width
            << ',' << Graphics::height << '\n';
    }
    out.flush();
    if (!out) throw std::runtime_error("Could not write benchmark results");
    const double mean = std::accumulate(frames.begin(), frames.end(), 0.) / frames.size();
    std::cout << std::fixed << std::setprecision(2) << circuit << " / " << conditions
              << " | " << frames.size() << " frames | " << 1000/mean << " FPS"
              << " | frame median " << percentile(frames,.5) << " ms | p95 " << percentile(frames,.95)
              << " ms | CPU median " << percentile(cpus,.5) << " ms";
    if (gpuTimers) std::cout << " | GPU median " << percentile(gpus,.5) << " ms";
    std::cout << std::endl;
}
}

void benchmark(const std::filesystem::path& output) {
    if (std::filesystem::exists(output))
        throw std::runtime_error("Benchmark output already exists. Choose a new CSV path: " + output.string());
    std::ofstream out(output);
    if (!out) throw std::runtime_error("Cannot create " + output.string());
    out << "circuit,weather,width,height,section,frame,frame_ms,cpu_ms,gpu_ms";
    for (auto name : names) out << ',' << name << "_ms";
    out << ",scene_draws,main_models,main_mesh_triangles,main_pines,preset,scale_percent,render_width,render_height\n";
    std::cout << Graphics::preset().name << " at " << Graphics::scale << "% | scene "
              << Graphics::width << " x " << Graphics::height << std::endl;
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
                    if (frame >= 0) beginFrame();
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
}
