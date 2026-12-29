#include "RaceAudio.hpp"
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#define MINIAUDIO_IMPLEMENTATION
#include "third_party/miniaudio.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>

namespace RaceAudio {
namespace {
constexpr float rate = 48000, tau = 6.283185307f;
ma_device device;
bool running = false;
static_assert(std::atomic<unsigned>::is_always_lock_free);
// One producer, one consumer. Release the slot only after copying the frame.
std::array<Frame, 8> queue;
std::atomic<unsigned> head{0}, tail{0}, stopping{0}, silent{0};
std::atomic<unsigned> uiClickSeq{0};
std::atomic<float> uiClickHz{760.f}, uiClickVol{1.f};
float smooth(float& value, float target, float coefficient) {
    value += coefficient * (target - value);
    return value;
}
float advance(float& phase, float hz) {
    phase += hz / rate;
    if (phase >= 1) phase -= 1;
    return phase;
}
struct Synth {
    Frame frame;
    float rpm = 3800, ignition = 0, turbo = 0, squeal = 0, impact = 0, limiter = 0;
    float bass = 0, low = 0, mid = 0, spool = 0, load = 0, pop = 0, crackle = 0;
    float limiterGain = 1;
    float gain = 0, motor = 0, road = 0, fx = 0, distanceGain = 1, pitch = 1;
    float rolling = 0, skid = 0, spray = 0, rush = 0, gun = 0, beep = 0, beepPhase = 0;
    float kerb = 0, kerbPhase = 0, offTrack = 0, impactBurst = 0, impactPhase = 0;
    float startBeep = 0, startBeepPhase = 0, startBeepHz = 523.f;
    unsigned lastUiSeq = 0;
    float uiEnv = 0, uiPhase = 0, uiHz = 760.f, uiGain = 1.f;
    unsigned random = 1;
    int gear = 0;
    // Road speeds in m/s at the engine redline for the eight ratios.
    const std::array<float, 8> redline{12,19,26,33,40,47,52,55};

    void accept(const Frame& next) {
        bool switched = frame.driver != next.driver;
        if (switched) gear = 0;
        int previousGear = gear;
        if (next.gear > 0) {
            gear = std::clamp(next.gear - 1, 0, 7);
        } else {
            while (gear < 7 && next.speed > redline[gear] * 0.98f) ++gear;
            while (gear > 0 && next.speed < redline[gear-1] * 0.88f) --gear;
        }
        if (!switched && gear == previousGear + 1 && next.throttle > 0.25f) pop = 1;
        if (!switched && frame.throttle - next.throttle > 0.35f && (next.speed > 8 || next.freeRevs > 0.45f)) crackle = 1;
        if (next.radioTone != frame.radioTone) beep = 1;
        if (next.startTone != frame.startTone) { startBeep = 1; startBeepHz = next.startToneHz; }
        if (next.impact > 0.15f && next.impact > frame.impact + 0.08f) impactBurst = std::max(impactBurst, next.impact);
        frame = next;
    }

    float sample(bool fade) {
        const auto& f = frame;
        const float fallbackRpm = std::clamp(3800 + (12200-3800) * std::max(f.freeRevs, f.speed / redline[gear]),3800.f,12200.f);
        const float targetRpm = f.rpm > 100.f ? std::clamp(f.rpm, 3800.f, 12300.f) : fallbackRpm;
        smooth(rpm,targetRpm,0.0014f);
        smooth(load,f.throttle,0.002f);
        smooth(pitch,f.doppler,0.001f);
        smooth(distanceGain,f.proximity,0.001f);
        float firing = rpm * 3 / 60 * pitch; // Six cylinders, four-stroke.
        float p = advance(ignition,firing);
        random = random * 1664525u + 1013904223u;
        float noise = (random >> 8) / 8388608.f - 1;
        smooth(low,noise,0.035f);
        smooth(mid,noise,0.31f);
        float triangle = 1 - 4 * std::abs(p - 0.5f);
        float cylinders = 0.42f * triangle + 0.34f * (2*p-1) + 0.18f * std::sin(2*tau*p);
        smooth(bass,cylinders,0.09f + distanceGain * (0.12f + 0.16f*load));
        bool cut = rpm > 11800 && advance(limiter,28) < 0.38f;
        smooth(spool,load,0.00015f);
        float engine = bass * (0.30f+0.52f*load) * smooth(limiterGain,cut ? 0.25f : 1.f,0.015f);
        engine += 0.055f * spool * std::sin(tau*advance(turbo,(1250+2100*spool)*pitch));
        engine += mid * (0.8f*pop + 0.38f*crackle*std::max(0.f,std::sin(12*tau*p)));
        pop *= 0.9988f;
        crackle *= 0.9998f;

        unsigned nextUi = uiClickSeq.load(std::memory_order_acquire);
        if (nextUi != lastUiSeq) {
            lastUiSeq = nextUi;
            uiEnv = 1.0f;
            uiPhase = 0.0f;
            uiHz = uiClickHz.load(std::memory_order_relaxed);
            uiGain = uiClickVol.load(std::memory_order_relaxed);
        }

        float motion = std::min(1.f,f.speed/55);
        smooth(rolling,motion,0.001f);
        smooth(skid,f.slip * std::min(1.f,f.speed/3),0.001f);
        smooth(spray,motion*f.water,0.001f);
        smooth(kerb,f.kerb,0.008f);
        smooth(offTrack,f.offTrack,0.004f);
        float kerbHz = std::clamp(18.f + f.speed * 1.45f, 18.f, 125.f);
        float kerbWave = std::sin(tau * advance(kerbPhase, kerbHz));
        float kerbRipple = 0.65f * kerbWave + 0.35f * std::sin(2.f * tau * kerbPhase);
        float environment = rolling*(0.32f*(mid-low) + 1.3f*rolling*low);
        environment += skid * 0.19f * std::sin(tau*advance(squeal,(750+320*skid+120*low)*pitch));
        environment += spray * 0.25f * (noise-mid);
        environment += kerb * (0.28f * kerbRipple + 0.18f * low);
        environment += offTrack * (0.26f * low + 0.16f * mid);
        smooth(rush,f.pass,0.001f);
        smooth(gun,f.gun,0.001f);
        float wrench = std::max(0.f,std::sin(tau*advance(impact,38)));
        float thud = impactBurst * (0.55f * std::sin(tau * advance(impactPhase, 62.f)) + 0.45f * low);
        impactBurst *= 0.99965f;
        float effects = rush*(mid+low)*0.7f*distanceGain + gun*wrench*(0.5f*noise + 0.2f*wrench) + 0.35f*thud;
        effects += 0.13f*beep*std::sin(tau*advance(beepPhase,1080));
        beep *= 0.99945f;
        effects += 0.22f*startBeep*std::sin(tau*advance(startBeepPhase,startBeepHz));
        startBeep *= 0.99985f;
        float uiSample = 0.0f;
        if (uiEnv > 0.0005f) {
            float pUi = advance(uiPhase, uiHz);
            uiSample = 0.09f * uiGain * uiEnv * (0.78f * std::sin(tau * pUi) + 0.22f * std::sin(2.0f * tau * pUi));
            uiEnv *= 0.9965f;
        }
        smooth(motor,f.mix.engine,0.001f);
        smooth(road,f.mix.environment,0.001f);
        smooth(fx,f.mix.effects,0.001f);
        bool muteAll = fade || f.mix.muted;
        bool muteCar = muteAll || f.pauseCarAudio || f.driver < 0;
        smooth(gain, muteCar ? 0.f : f.mix.master, 0.003f);
        float uiMix = muteAll ? 0.f : f.mix.master * f.mix.effects;
        float sum = gain*((engine*motor + environment*road)*distanceGain + fx*effects) + uiMix * uiSample;
        return sum / (1 + std::abs(sum));
    }
} synth;

void callback(ma_device*, void* out, const void*, ma_uint32 count) {
    unsigned read = tail.load(std::memory_order_relaxed), end = head.load(std::memory_order_acquire);
    while (read != end) synth.accept(queue[read++ % queue.size()]);
    tail.store(read,std::memory_order_release);
    bool fade = stopping.load(std::memory_order_acquire);
    auto* samples = static_cast<float*>(out);
    for (ma_uint32 i = 0; i < count; ++i) {
        float s = synth.sample(fade);
        *samples++ = s;
        *samples++ = s;
    }
    if (fade && synth.gain < 0.00001f) silent.store(1,std::memory_order_release);
}
}
bool start() {
    auto config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate = static_cast<ma_uint32>(rate);
    config.dataCallback = callback;
    if (ma_device_init(nullptr,&config,&device) != MA_SUCCESS) return false;
    running = ma_device_start(&device) == MA_SUCCESS;
    if (!running) ma_device_uninit(&device);
    return running;
}
void submit(const Frame& frame) {
    if (!running) return;
    unsigned write = head.load(std::memory_order_relaxed);
    if (write-tail.load(std::memory_order_acquire) >= queue.size()) return;
    queue[write % queue.size()] = frame;
    head.store(write+1,std::memory_order_release);
}
void playUiClick(float hz, float volume) {
    if (!running) return;
    uiClickHz.store(std::clamp(hz, 240.f, 2200.f), std::memory_order_relaxed);
    uiClickVol.store(std::clamp(volume, 0.f, 1.5f), std::memory_order_relaxed);
    uiClickSeq.fetch_add(1, std::memory_order_release);
}
void stop() {
    if (!running) return;
    stopping.store(1,std::memory_order_release);
    for (int i=0; i<100 && !silent.load(std::memory_order_acquire); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    ma_device_uninit(&device);
    running = false;
}
}
