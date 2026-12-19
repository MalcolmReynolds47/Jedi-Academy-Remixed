// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cstdint>
#include <cstring>

namespace jar { namespace host {

// Shared data is pointer-free, protected by a local kernel mutex, and never
// sent over the game protocol. No profile files contain IPC credentials.
using Tick = std::uint64_t;
constexpr int Slots = 1;
constexpr int Players = 32;
constexpr int PathBytes = 256;
constexpr int MapBytes = 64;
constexpr int SessionBytes = 33;
constexpr unsigned Schema = 1;
constexpr Tick BootTimeout = 120000;

enum Phase : unsigned { Unused, Starting, Ready, Failed, Stopping };
enum Problem : unsigned { None, Launch, Port, Map, TimedOut, Exited, Profile };

struct Process {
    std::uint32_t id;
    std::uint64_t created;
};

struct Settings {
    char base[PathBytes], home[PathBytes], game[MapBytes], hostname[64], suffix[10];
    int port, capacity, autosave;
    bool cheats, shared, cleanup, tools, actors, editing, restore;
};

struct Worker {
    char map[MapBytes];
    int port, population, capacity;
    Phase phase;
    Problem error;
    Tick changed, heartbeat;
    Process process;
    bool launch, quit;
};

struct Registry {
    unsigned schema, bytes;
    char session[SessionBytes];
    Process controller, manager;
    int localPort, qport;
    Settings settings;
    bool shutdown;
    Worker worlds[Slots];
};

// Strict decimal parsing for all public identifiers. Never accept a valid
// prefix of an invalid number or rely on signed atoi overflow.
inline int Number(const char* text, int limit) {
    int value = 0;
    if (!text || !*text) return 0;
    for (int i = 0; text[i]; ++i) {
        if (i >= 5 || text[i] < '0' || text[i] > '9') return 0;
        value = value * 10 + text[i] - '0';
        if (value > limit) return 0;
    }
    return value;
}

inline bool Session(const char* value) {
    return value && std::strlen(value) == SessionBytes - 1 &&
        std::strspn(value, "0123456789abcdef") == SessionBytes - 1;
}

inline bool Same(const Process& a, const Process& b) {
    return a.id && a.id == b.id && a.created == b.created;
}

inline void Start(Worker& worker, Tick now) {
    worker.phase = Starting;
    worker.error = None;
    worker.population = 0;
    worker.launch = true;
    worker.quit = false;
    worker.changed = worker.heartbeat = now;
    worker.process = {};
}

inline void Fail(Worker& worker, Problem problem, Tick now) {
    worker.phase = Failed;
    worker.error = problem;
    worker.launch = false;
    worker.quit = true;
    worker.changed = now;
}

inline bool Monitor(Worker& worker, Tick now) {
    if ((worker.phase == Starting || worker.phase == Ready) &&
            now - worker.heartbeat > BootTimeout) {
        Fail(worker, TimedOut, now);
        return false;
    }
    return true;
}

}} // namespace jar::host
