#pragma once

#include <array>
#include <cmath>
#include <random>

enum class WeatherPhase { Clear, Drizzle, Heavy, Drying };

inline constexpr std::array<const char*, 4> weatherNames{
    "Clear / Dry", "Light Rain / Drizzle", "Heavy Rain", "Drying Track"
};

struct ForecastWindow {
    WeatherPhase phase;
    float meanRain;
    float endWetness;
};

struct WeatherDirector {
    bool dynamic = true;
    WeatherPhase manualPhase = WeatherPhase::Clear;
    float rate = 1.0f;
    float rain = 0.0f;
    float wetness = 0.0f;
    double elapsed = 0.0;
    std::array<double, 4> duration{55, 50, 75, 130};
    std::minstd_rand sequence{2024};

    WeatherPhase phase() const {
        if (!dynamic) return manualPhase;
        if (elapsed < duration[0]) return WeatherPhase::Clear;
        if (elapsed < duration[0] + duration[1]) return WeatherPhase::Drizzle;
        if (elapsed < duration[0] + duration[1] + duration[2]) return WeatherPhase::Heavy;
        return WeatherPhase::Drying;
    }

    void advance(double seconds) {
        double step = seconds * rate;
        if (dynamic) {
            elapsed += step;
            double cycle = duration[0] + duration[1] + duration[2] + duration[3];
            while (elapsed >= cycle) {
                elapsed -= cycle;
                std::uniform_real_distribution<double> vary(0.75, 1.35);
                duration = {55 * vary(sequence), 50 * vary(sequence), 75 * vary(sequence), 130 * vary(sequence)};
                cycle = duration[0] + duration[1] + duration[2] + duration[3];
            }
        }
        WeatherPhase target = phase();
        float precipitation = target == WeatherPhase::Heavy ? 0.95f : target == WeatherPhase::Drizzle ? 0.25f : 0.0f;
        rain += (precipitation - rain) * -std::expm1(-step / 6.0);
        double dryingTime = target == WeatherPhase::Drying ? 40.0 : 55.0;
        wetness += (rain - wetness) * -std::expm1(-step / (rain > wetness ? 20.0 : dryingTime));
    }

    // Six consecutive 30-second race-time windows, using the same evolution as the track.
    std::array<ForecastWindow, 6> forecast() const {
        WeatherDirector prediction = *this;
        std::array<ForecastWindow, 6> windows{};
        for (auto& window : windows) {
            for (int i = 0; i < 120; ++i) {
                prediction.advance(0.25);
                window.meanRain += prediction.rain / 120.0f;
            }
            window.phase = prediction.phase();
            window.endWetness = prediction.wetness;
        }
        return windows;
    }
};
