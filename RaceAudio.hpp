#pragma once

namespace RaceAudio {
struct Mix {
    bool muted = false;
    float master = 0.75f, engine = 0.85f, environment = 0.7f, effects = 0.8f;
};
struct Frame {
    float speed = 0, throttle = 0, slip = 0, water = 0, pass = 0, gun = 0;
    float kerb = 0, offTrack = 0, impact = 0;
    float freeRevs = 0;
    float rpm = 0;
    int gear = 0;
    float proximity = 1, doppler = 1;
    int driver = -1;
    bool pauseCarAudio = false;
    unsigned radioTone = 0;
    unsigned startTone = 0;
    float startToneHz = 523.f;
    Mix mix;
};
bool start();
void submit(const Frame&);
void playUiClick(float hz = 760.f, float volume = 1.f);
void stop();
}
