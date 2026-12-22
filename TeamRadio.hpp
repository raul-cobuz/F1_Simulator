#pragma once

#include <array>
#include <deque>
#include <string>

enum class RadioTopic { Sector, Lap, Weather, Crossover, Tyres, Box, PitEntry, PitExit, Report, Strategy, DriverError, BlueFlag, Damage, Battle, Fuel, Count };

class TeamRadio {
public:
    bool tones = true;
    unsigned toneSequence = 0;
    bool speech = false;
    std::string transmission;
    std::deque<std::string> history;

    void queue(RadioTopic topic, std::string message, double cooldown);
    void update(double dt, bool audible);
    void changeDriver();
    ~TeamRadio();

private:
    struct Message { RadioTopic topic; std::string text; double queuedAt; };
    std::deque<Message> pending;
    std::array<double, static_cast<size_t>(RadioTopic::Count)> nextAllowed{};
    double clock = 0.0;
    double endsAt = 0.0;
    int speechProcess = -1;
};
