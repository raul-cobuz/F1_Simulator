#include "TeamRadio.hpp"

#include <algorithm>
#include <utility>
#ifdef __linux__
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace {
int play(const char* program, const char* first, const char* second = nullptr) {
#ifdef __linux__
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions) != 0) return -1;
    posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    const char* args[] = {program, first, second, nullptr};
    pid_t pid;
    int result = posix_spawnp(&pid, program, &actions, nullptr, const_cast<char**>(args), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (result == 0) return pid;
#endif
    return -1;
}

void reap(int& pid, bool stop = false, bool shuttingDown = false) {
#ifdef __linux__
    if (pid > 0) {
        if (stop) kill(pid, SIGKILL);
        pid_t result;
        do {
            result = waitpid(pid, nullptr, shuttingDown ? 0 : WNOHANG);
        } while (result < 0 && errno == EINTR);
        if (result != 0) pid = -1;
    }
#endif
}
}

void TeamRadio::queue(RadioTopic topic, std::string message, double cooldown) {
    auto existing = std::find_if(pending.begin(), pending.end(), [topic](const Message& entry) {
        return entry.topic == topic;
    });
    if (existing != pending.end()) {
        existing->text = std::move(message);
        existing->queuedAt = clock;
        return;
    }
    auto& allowed = nextAllowed[static_cast<size_t>(topic)];
    if (clock < allowed) return;
    allowed = clock + cooldown;
    if (pending.size() >= 8) pending.pop_front();
    Message entry{topic, std::move(message), clock};
    if (topic == RadioTopic::Report) pending.push_front(std::move(entry));
    else pending.push_back(std::move(entry));
}

void TeamRadio::update(double dt, bool audible) {
    clock += dt;
    reap(speechProcess, !speech || !audible);
    if (!transmission.empty()) {
        if (clock < endsAt || (speechProcess > 0 && clock < endsAt + 8.0)) return;
        reap(speechProcess, true);
        transmission.clear();
        if (tones && audible) ++toneSequence;
        endsAt = clock + 0.35;
        return;
    }
    while (!pending.empty() && clock - pending.front().queuedAt > 18.0) pending.pop_front();
    if (clock < endsAt || pending.empty()) return;
    transmission = std::move(pending.front().text);
    pending.pop_front();
    history.push_front(transmission);
    if (history.size() > 8) history.pop_back();
    endsAt = clock + std::clamp(transmission.size() / 17.0, 2.4, 8.5);
    if (tones && audible) ++toneSequence;
    if (speech && audible && speechProcess < 0) {
        speechProcess = play("espeak-ng", transmission.c_str());
        if (speechProcess < 0) speechProcess = play("spd-say", "-w", transmission.c_str());
    }
}

void TeamRadio::changeDriver() {
    pending.clear();
    history.clear();
    transmission.clear();
    nextAllowed.fill(0.0);
    endsAt = clock;
    reap(speechProcess, true);
}

TeamRadio::~TeamRadio() {
    reap(speechProcess, true, true);
}
