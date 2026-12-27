// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <cstdint>
#include <cstring>
#include "../game/jar_campaign_random.h"

namespace jar { namespace host {

// Shared data is pointer-free, protected by a local kernel mutex, and never
// sent over the game protocol. No profile files contain IPC credentials.
using Tick = std::uint64_t;
constexpr int Slots = 8;
constexpr int Players = 32;
constexpr int PathBytes = 256;
constexpr int MapBytes = 64;
constexpr int SessionBytes = 33;
constexpr int Names = 40;
constexpr int ChatSlots = 128;
constexpr int ChatBytes = 150;
constexpr unsigned Schema = 8;
constexpr Tick SaveTimeout = 15000;
constexpr Tick ReturnWindow = 75000;
constexpr Tick BootTimeout = 120000;

enum Phase : unsigned { Unused, Starting, Ready, Failed, Stopping, Saving, Sleeping };
enum Problem : unsigned { None, Launch, Port, Map, TimedOut, Exited, Profile, Restore, PartyBusy };

struct Process {
    std::uint32_t id;
    std::uint64_t created;
};

struct Settings {
    char base[PathBytes], home[PathBytes], game[MapBytes], hostname[64], suffix[10];
    int port, capacity, autosave, idleSeconds;
    bool cheats, shared, cleanup, tools, actors, editing, restore;
    bool campaign, load;
    int slot;
    char party[17];
    jarCampaignRandom_t random;
};

struct Transfer {
    Tick expires;
    unsigned ip;
    int qport, id, ticket;
    int builder;
    bool blocked;
    char receipt[SessionBytes];
};

struct Visitor {
    unsigned ip;
    int qport, builder;
};

struct Worker {
    char map[MapBytes];
    int port, population, capacity;
    Phase phase;
    Problem error;
    Tick changed, heartbeat;
    Process process;
    bool launch, quit, resume, announce;
    int occupants;
    Tick idleSince, inbound;
    unsigned offer, revision;
    Transfer departed[Players];
    Visitor online[Players];
    char suffix[10];
    bool saveSettings, restore;
    int autosave;
    char names[Players][Names];
};

// The campaign worker publishes one complete journal selection at a time.
// A replacement opens the chosen bank only after its predecessor exits.
struct CampaignCheckpoints {
    long active; // zero before the first selection, otherwise 1 or 2
    char bank[2][128];
};

struct Registry {
    unsigned schema, bytes;
    char session[SessionBytes];
    Process controller, manager;
    int localPort, qport;
    Settings settings;
    bool shutdown;
    Worker worlds[Slots];
    unsigned latestOffer;
    int lastBuilder;
    Tick chatSequence;
    char chat[ChatSlots][ChatBytes];
    CampaignCheckpoints checkpoints;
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
    worker.idleSince = 0;
    worker.inbound = 0;
    worker.occupants = 0;
    for (auto& reserved : worker.departed) reserved = {};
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

inline const char* Label(Phase phase) {
    switch (phase) {
        case Ready: return "ready";
        case Starting: return "loading";
        case Sleeping: return "sleeping";
        case Stopping:
        case Saving: return "stopping";
        default: return "failed";
    }
}

inline bool CanSleep(Worker& world, Tick now, int seconds) {
    if (!seconds || world.phase != Ready || world.population || world.inbound > now) {
        world.idleSince = 0;
        return false;
    }
    for (const auto& reservation : world.departed)
        if (reservation.expires > now) { world.idleSince = 0; return false; }
    if (!world.idleSince) world.idleSince = now;
    return now >= world.idleSince + Tick(seconds) * 1000;
}

inline bool Hibernate(Worker& world, Tick now, int result) {
    if (world.phase != Saving) return false;
    if (result == 1 && !world.population) {
        world.resume = true;
        world.phase = Stopping;
        world.quit = true;
        return true;
    }
    if (result < 0 || world.population || now - world.changed >= SaveTimeout) {
        world.idleSince = now;
        world.phase = Ready;
    }
    return false;
}

inline void FinishWorker(Worker& world, Tick now, bool primary) {
    world.process = {};
    world.population = world.occupants = 0;
    if (world.phase == Stopping && world.resume) {
        world.phase = Sleeping;
        world.changed = now;
    } else if (primary && world.phase == Ready) {
        // Restore discovery after a primary crash. If its relaunch also
        // fails before readiness, wait for manual retry instead of spinning.
        Start(world, now);
    } else if (world.phase != Failed) Fail(world, Exited, now);
}

inline bool CanTravel(int base, int id, int port) {
    return id >= 1 && id <= Slots && base >= 1 && port <= 65535 && port == base + id - 1;
}

inline bool Accepted(const Transfer& entry, unsigned ip, int qport, int id, int ticket, Tick now) {
    return entry.expires > now && entry.ip == ip && entry.qport == qport &&
        entry.ticket == ticket && entry.id == id;
}

// A transfer reserves a destination place and a return place until the
// new map is acknowledged. An already connected player occupies a single
// place, including the frames between approval and actually disconnecting.
inline bool Present(const Worker& worker, unsigned ip, int qport) {
    for (int n = 0; n < worker.population && n < Players; ++n)
        if (worker.online[n].ip == ip && worker.online[n].qport == qport) return true;
    return false;
}

inline bool HasPlace(const Registry& state, int slot, unsigned ip, int qport, Tick now) {
    const Worker& world = state.worlds[slot];
    if (Present(world, ip, qport)) return true;
    int occupied = world.occupants;
    for (int n = 0; n < Slots; ++n) {
        for (const auto& trip : state.worlds[n].departed) {
            if (trip.expires <= now || (slot != n && slot+1 != trip.id)) continue;
            if (trip.ip == ip && trip.qport == qport) return true;
            if (!Present(world, trip.ip, trip.qport)) ++occupied;
        }
    }
    return occupied < world.capacity;
}

inline bool Reserve(Registry& state, int origin, int target, unsigned ip, int qport, int ticket, Tick now) {
    if (!HasPlace(state, target, ip, qport, now)) return false;
    Transfer* available = nullptr;
    for (auto& trip : state.worlds[origin].departed) {
        if (trip.expires <= now) available = &trip;
        else if (trip.ip == ip && trip.qport == qport) {
            if (trip.builder) return false;
            available = &trip;
            break;
        }
    }
    if (!available) return false;
    *available = {now + ReturnWindow, ip, qport, target + 1, ticket, 0, false, {}};
    return true;
}

// A receipt is consumed only by the same pending transfer. Legacy
// clients without a receipt can complete a move but cannot claim a builder.
inline bool Receipt(const Transfer& trip, const char* value) {
    return trip.builder && Session(value) && !std::strcmp(trip.receipt, value);
}

inline bool BuilderPresent(const Registry& state, int id, Tick now) {
    if (id <= 0) return false;
    for (const Worker& world : state.worlds) {
        for (const auto& trip : world.departed)
            if (trip.builder == id && trip.expires > now) return true;
        if (world.phase != Ready) continue;
        for (int i = 0; i < world.population && i < Players; ++i)
            if (world.online[i].builder == id) return true;
    }
    return false;
}

inline Tick LastInbound(const Registry& state, int slot, Tick now) {
    Tick expiry = 0;
    for (const Worker& source : state.worlds)
        for (const auto& trip : source.departed)
            if (trip.id == slot+1 && trip.expires > now && trip.expires > expiry) expiry = trip.expires;
    return expiry;
}

}} // namespace jar::host
