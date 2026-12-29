#pragma once

#include <filesystem>

namespace Performance {
enum Pass { Shadows, Planar, World, AO, Effects, SSR, Fog, TAA, Bloom, Composite, CAS, Count };
extern bool overlay;
extern bool recording;
extern unsigned drawCalls;
inline void draw() { if (recording) ++drawCalls; }

void beginFrame();
void pass(Pass next);
void endScene();
void endCpu();
void endFrame();
void display();
void shutdown();
float animationTime();
void benchmark(const std::filesystem::path& output);
void captureComparison(const std::filesystem::path& directory);
}
