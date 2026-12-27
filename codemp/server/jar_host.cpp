// SPDX-License-Identifier: GPL-2.0-only
#include "server/jar_host.h"

#if defined(_WIN64)
#include <winsock2.h>
#include <iphlpapi.h>
#include "server/server.h"
#ifdef DEDICATED
#include "server/sv_gameapi.h"
#endif
#include "qcommon/jar_mp_host_policy.h"
#include "qcommon/jar_release.h"
#include "server/jar_host_state.h"
#include "server/jar_campaign_host.h"
#include "qcommon/jar_sleep_state.h"
#include "sys/jar_test_desktop.h"
#include "ui/jar_map_bsp.h"

#ifndef DEDICATED
#include "client/client.h"
#include "server/jar_campaign_index.h"
#endif

#include <algorithm>
#include <cstdio>
#include <string>

namespace jar { namespace host {
namespace {

static_assert(MAX_CLIENTS == Players && MAX_QPATH == MapBytes, "Host protocol limits");
constexpr DWORD FrameWait = 2;

class Handle {
    HANDLE value = nullptr;
public:
    Handle() = default;
    explicit Handle(HANDLE handle): value(handle) {}
    ~Handle() { reset(); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HANDLE get() const { return value; }
    void reset(HANDLE handle = nullptr) {
        if (value) CloseHandle(value);
        value = handle;
    }
    bool alive() const { return value && WaitForSingleObject(value, 0) == WAIT_TIMEOUT; }
};

Process Identity(HANDLE handle) {
    FILETIME created, exit, kernel, user;
    if (!handle || !GetProcessTimes(handle, &created, &exit, &kernel, &user)) return {};
    return { GetProcessId(handle), Tick(created.dwHighDateTime) << 32 | created.dwLowDateTime };
}

bool Observe(Process process, Handle& result) {
    result.reset(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process.id));
    return result.alive() && Same(process, Identity(result.get()));
}

// A denied query is not proof that a controller has exited.
bool ControllerGone(Process controller) {
    Handle current(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, controller.id));
    if (!current.get()) return GetLastError() == ERROR_INVALID_PARAMETER;
    if (WaitForSingleObject(current.get(), 0) == WAIT_OBJECT_0) return true;
    const Process live = Identity(current.get());
    return live.id && !Same(controller, live);
}

// The manager keeps these pages alive when a worker exits. A new
// manager gets zeroed pages, including when reusing the same UDP port.
struct HostMemory {
    Registry state;
    jarSleepState_t sleeping[Slots];
};
static_assert(JAR_SLEEP_BUILDERS == Slots * Players, "sleep builder limit");

class Channel {
    Handle table, mutex;
    HostMemory* memory = nullptr;
public:
    Registry* registry = nullptr;
    jarSleepState_t& saved(int slot) { return memory->sleeping[slot]; }
    ~Channel() { close(); }
    void close() {
        if (memory) UnmapViewOfFile(memory);
        memory = nullptr;
        registry = nullptr;
        table.reset();
        mutex.reset();
    }
    bool open(int port, bool create) {
        if (registry || port < 1 || port > 65535) return false;
        const std::wstring key = L"Local\\JAR.Worlds." + std::to_wstring(port);
        const std::wstring gate = key + L".Lock";
        if (create) {
            table.reset(CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                sizeof(HostMemory), key.c_str()));
            if (!table.get() || GetLastError() == ERROR_ALREADY_EXISTS) { close(); return false; }
            mutex.reset(CreateMutexW(nullptr, FALSE, gate.c_str()));
            if (!mutex.get() || GetLastError() == ERROR_ALREADY_EXISTS) { close(); return false; }
        } else {
            table.reset(OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, key.c_str()));
            mutex.reset(OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, gate.c_str()));
            if (!table.get() || !mutex.get()) { close(); return false; }
        }
        memory = static_cast<HostMemory*>(MapViewOfFile(table.get(), FILE_MAP_READ | FILE_MAP_WRITE,
            0, 0, sizeof(HostMemory)));
        if (!memory) { close(); return false; }
        registry = &memory->state;
        return true;
    }
    HANDLE gate() const { return mutex.get(); }
};

Channel channel;

class Lock {
    HANDLE mutex = nullptr;
public:
    explicit Lock(DWORD timeout = FrameWait) {
        if (!channel.registry) return;
        DWORD result = WaitForSingleObject(channel.gate(), timeout);
        // A worker may have crashed while publishing its last heartbeat.
        // Process handles, not a worker's cached phase, decide liveness.
        if (result == WAIT_OBJECT_0 || result == WAIT_ABANDONED)
            mutex = channel.gate();
    }
    ~Lock() { if (mutex) ReleaseMutex(mutex); }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
    explicit operator bool() const { return mutex != nullptr; }
    Registry* operator->() const { return channel.registry; }
};

bool Valid(const Registry& state, int port) {
    return state.schema == Schema && state.bytes == sizeof(state) &&
        state.settings.port == port && state.session[SessionBytes-1] == 0 && Session(state.session);
}

// Never execute a user-provided path, script, map or command here. The only
// child executable is the packaged dedicated runtime next to this binary.
bool LaunchServer(const Registry& state, int slot, Handle& result) {
    wchar_t path[32768];
    DWORD length = GetModuleFileNameW(nullptr, path, 32768);
    if (!length || length >= 32768) return false;
    std::wstring directory(path, length);
    size_t slash = directory.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return false;
    directory.resize(slash);
    const std::wstring exe = directory + L"\\jar_server.x86_64.exe";
    const std::wstring session(state.session, state.session + SessionBytes - 1);
    std::wstring args = L"\"" + exe + (slot < 0 ? L"\" --jar-manager " : L"\" --jar-worker ") +
        std::to_wstring(state.settings.port) + L" " + session;
    if (slot >= 0) args += L" " + std::to_wstring(slot + 1);

    std::wstring desktop;
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW | STARTF_FORCEOFFFEEDBACK;
    startup.wShowWindow = SW_HIDE;
    if (_wgetenv(L"JAR_TEST_DESKTOP") || _wgetenv(L"JAR_TEST_STATION") || _wgetenv(L"JAR_TEST_SILENT")) {
        if (!JAR_VerifiedTestDesktop(&desktop)) return false;
        startup.lpDesktop = &desktop[0];
    }
    // Keep the caller's environment, including the isolated silent test
    // settings and QA job. No inheritable window or file handles are needed.
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), &args[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
            nullptr, directory.c_str(), &startup, &pi)) return false;
    CloseHandle(pi.hThread);
    result.reset(pi.hProcess);
    return true;
}

#ifdef DEDICATED

int workerSlot = -1;
Handle manager;
Settings settings = {};
CampaignRestore campaignRestore = {};
char map[MapBytes];
int wantedPort;
bool accepting, quitting, resume;
#include "server/jar_worlds.inc"
#include "server/jar_campaign_server.inc"

int Supervise() {
    Handle children[Slots];
    for (;;) {
        bool running = false;
        for (int i = 0; i < Slots; ++i) {
            bool launch = false;
            {
                Lock state(100);
                if (!state) { running = true; continue; }
                if (state->settings.campaign && state->settings.capacity == 1 && !soloOwner.alive())
                    state->shutdown = true;
                Worker& world = state->worlds[i];
                Tick now = GetTickCount64();
                if (children[i].get() && !children[i].alive()) {
                    children[i].reset();
                    FinishWorker(world, now, i == 0 && !state->shutdown);
                }
                if (world.phase == Unused) continue;
                if (state->shutdown) {
                    world.quit = true;
                    world.launch = false;
                    world.phase = Stopping;
                } else {
                    Monitor(world, now);
                    if (world.launch && !children[i].get()) {
                        world.launch = false;
                        launch = true;
                    }
                }
                if (children[i].get() || launch) running = true;
            }

            // Never wait for process creation under the cross-world lock.
            if (launch) {
                bool ok = LaunchServer(*channel.registry, i, children[i]);
                Lock state(INFINITE);
                if (!state) return 3;
                Worker& world = state->worlds[i];
                if (!ok) Fail(world, Launch, GetTickCount64());
                else world.process = Identity(children[i].get());
            }
        }
        if (!running) return 0;
        Sleep(50);
    }
}

// Executed before console, filesystem or networking initialization. A
// manager does not allocate the game engine, create windows or bind a port.
bool Bootstrap(int& argc, char** argv, int& exitCode) {
    const bool supervisor = argc > 1 && !std::strcmp(argv[1], "--jar-manager");
    const bool worker = argc > 1 && !std::strcmp(argv[1], "--jar-worker");
    if (!supervisor && !worker) return false;
    exitCode = 2;
    if (argc != (supervisor ? 4 : 5) || !Session(argv[3])) return true;
    if ((_wgetenv(L"JAR_TEST_DESKTOP") || _wgetenv(L"JAR_TEST_STATION") || _wgetenv(L"JAR_TEST_SILENT"))
            && !JAR_VerifiedTestDesktop()) return true;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    const int port = Number(argv[2], 65535);
    if (!channel.open(port, false)) return true;
    const Process self = Identity(GetCurrentProcess());
    if (!self.id) return true;
    // The manager starts workers outside its mutex. Give it time to
    // register this specific process before accepting a worker role.
    if (worker) {
        workerSlot = Number(argv[4], Slots) - 1;
        if (workerSlot < 0) return true;
        const Tick until = GetTickCount64() + 5000;
        while (GetTickCount64() < until) {
            {
                Lock state(50);
                if (state && Valid(*channel.registry, port) && state->worlds[workerSlot].process.id) break;
            }
            Sleep(5);
        }
    }
    {
        Lock state(2000);
        if (!state || !Valid(*channel.registry, port) || std::strcmp(argv[3], state->session) ||
                state->shutdown) return true;
        if (supervisor) {
            if (!Same(state->manager, self)) return true;
            if (!PartyGate(state->settings, true)) {
                Fail(state->worlds[0], PartyBusy, GetTickCount64());
                return true;
            }
            if (state->settings.campaign && state->settings.capacity == 1 &&
                    !Observe(state->controller, soloOwner)) return true;
        } else {
            if (!Observe(state->manager, manager)) return true;
            const Worker& world = state->worlds[workerSlot];
            if (!Same(world.process, self) || world.phase != Starting || world.launch || world.quit ||
                    world.map[MapBytes-1] || !mapPicker::SafeName(world.map)) return true;
            settings = state->settings;
            if (settings.campaign && (workerSlot || !Mission(world.map) || settings.capacity < 1 ||
                    settings.capacity > 4 || !PartyGate(settings, false))) return true;
            if (world.saveSettings) {
                Q_strncpyz(settings.suffix, world.suffix, sizeof(settings.suffix));
                settings.restore = world.restore;
                settings.autosave = world.autosave;
            }
            wantedPort = world.port;
            resume = world.resume;
            lastChat = state->chatSequence;
            lastOffer = state->latestOffer;
            std::memcpy(map, world.map, sizeof(map));
            if (settings.campaign && !RestoreCampaign(state->checkpoints,settings,map,campaignRestore)) {
                Fail(state->worlds[workerSlot], Restore, GetTickCount64());
                return true;
            }
        }
    }
    if (supervisor) { exitCode = Supervise(); return true; }
    argc = 1;
    return false;
}

void Configure() {
    if (workerSlot < 0) return;
    char home[PathBytes];
    if (settings.campaign) {
        if (!CampaignHome(settings.home, settings.party, home))
            Com_Error(ERR_FATAL, "Invalid campaign profile.");
    } else {
        std::snprintf(home, sizeof(home), "%s/hosts/%i/world-%i",
            settings.home, settings.port, workerSlot+1);
    }
    Cvar_Set("dedicated", "1");
    Cvar_Set("fs_basepath", settings.base);
    Cvar_Set("fs_homepath", home);
    Cvar_Set("fs_game", settings.game);
    if (JAR_TestSilentRequested() || (settings.campaign && settings.capacity == 1))
        Cvar_Set("net_ip", "127.0.0.1");
    Cvar_SetValue("net_port", wantedPort);
    Cvar_Set("net_socksEnabled", "0");
}

void WorkerError(Problem problem) {
    Lock state(100);
    if (state) Fail(state->worlds[workerSlot], problem, GetTickCount64());
    accepting = false;
    if (!quitting) Cbuf_AddText("quit\n");
    quitting = true;
}

void ServerInfo(const char* key, const char* value) {
    Cvar_Get(key, value, CVAR_SERVERINFO | CVAR_ROM);
    Cvar_Set(key, value);
}

void Init() {
    if (workerSlot < 0) return;
    if (NET_JAR_BoundPort() != wantedPort) { WorkerError(Port); return; }
    if (settings.campaign ? !Mission(map) : !Playable(map)) { WorkerError(Map); return; }
    Cvar_SetValue("jar_worldResume", resume);
    Cvar_Set("jar_worldResumeStatus", "0");
    Cvar_Set("jar_worldHibernateStatus", "0");
    Cvar_SetValue("jar_worldIdleSeconds", settings.idleSeconds);
    // Seeds may be larger than 2^24. Never pass them through Cvar_SetValue.
    const auto& rules = settings.random;
    Cvar_Set("jar_campaignRandom", settings.campaign && rules.flags ?
        va("%i:%i:%i",rules.flags,rules.seed,rules.mode) : "");
    if (settings.campaign) {
        ServerInfo("jar_campaign", "1");
        Cvar_Set("jar_campaignParty", settings.party);
        Cvar_SetValue("jar_campaignLoad", settings.load);
        Cvar_SetValue("jar_campaignSlot", settings.slot);
        Cvar_Get("jar_campaignHost", "-1", CVAR_ROM);
        Cvar_Set("jar_campaignHost", "-1");
        Cvar_Get("jar_campaignWorkerCheckpoint", "", CVAR_INTERNAL | CVAR_ROM);
        Cvar_Set("jar_campaignWorkerCheckpoint", !*campaignRestore.stamp ? "launch" :
                 campaignRestore.uncertain ? "uncertain" : "recover");
        if (*campaignRestore.stamp) {
            Cvar_Get("jar_campaignRestartStamp", "", CVAR_INTERNAL | CVAR_ROM);
            Cvar_Get("jar_campaignPriorAuto", "", CVAR_INTERNAL | CVAR_ROM);
            Cvar_Set("jar_campaignRestartStamp", campaignRestore.stamp);
            Cvar_Set("jar_campaignBackupStamp", "");
            Cvar_Set("jar_campaignPriorAuto", campaignRestore.priorAuto);
            Cvar_Set("jar_campaignRecovery", "0");
        }
    } else {
        Cvar_Set("jar_campaign", "0");
        Cvar_Set("jar_campaignParty", "");
        Cvar_Set("jar_campaignLoad", "0");
        Cvar_Set("jar_campaignSlot", "0");
        ServerInfo("jar_worldId", va("%i", workerSlot+1));
        ServerInfo("jar_worldBasePort", va("%i", settings.port));
        ServerInfo("jar_worldSession", channel.registry->session);
    }
    Cvar_Set("sv_hostname", settings.hostname);
    Cvar_SetValue("sv_maxclients", settings.capacity);
    Cvar_Set("sv_privateClients", "0");
    Cvar_Set("g_gametype", "0");
    Cvar_Set("fraglimit", "0");
    Cvar_Set("timelimit", "0");
    Cvar_Set("g_doWarmup", "0");
    // Travel and first joins both put the player in the live session.
    // The retail first-login Force menu otherwise leaves them spectating.
    Cvar_Set("g_teamAutoJoin", "1");
    if (settings.campaign) Cvar_Set("g_allowNPC", "1");
    // Keep the 1024-byte server info record valid with a long host name,
    // map path and world identity. The detailed build stays in the log.
    ServerInfo("version", "JA:R " JAR_RELEASE_STRING);
    ServerInfo("gamename", "Jedi Academy Remixed");
    Cvar_Set("g_allowVote", "0");
    Cvar_Set("g_autoMapCycle", "0");
    Cvar_Set("jar_sandbox", settings.campaign ? "0" : "1");
    Cvar_SetValue("jar_hostCheats", settings.cheats);
    Cvar_SetValue("jar_sharedEditing", settings.shared);
    Cvar_SetValue("jar_cleanupDisconnect", settings.cleanup);
    Cvar_SetValue("jar_playerTools", settings.tools);
    Cvar_SetValue("jar_mapActorEditing", settings.actors);
    Cvar_SetValue("jar_worldEditing", settings.editing);
    Cvar_SetValue("jar_worldAutoLoad", settings.restore);
    Cvar_SetValue("jar_worldAutoSave", settings.autosave);
    Cvar_Set("jar_worldSuffix", settings.suffix);
    Cvar_Set("jar_worldLoad", "");
    Cvar_Set("logfile", "2");
    Cbuf_AddText(va("map %s\n", map));
}

void Frame() {
    if (workerSlot < 0 || quitting) return;
    if (!manager.alive()) {
        accepting = false;
        quitting = true;
        Cbuf_AddText("quit\n");
        return;
    }
    Tick now = GetTickCount64();
    // ClientBegin can run game callbacks. Never hold the manager mutex
    // through a retry, or depend on obtaining it to expire an admission.
    if (settings.campaign && com_sv_running->integer && sv.state == SS_GAME)
        RetryCampaignEntry(now);
    Lock state;
    if (!state) return;
    Worker& world = state->worlds[workerSlot];
    if (state->shutdown || world.quit) {
        accepting = false;
        quitting = true;
        Cbuf_AddText("quit\n");
        return;
    }
    if (!com_sv_running->integer || sv.state != SS_GAME) {
        if (settings.campaign && world.phase == Ready) {
            // A campaign can cross maps and replace game state without
            // replacing the dedicated process, profile or participants.
            world.phase = Starting;
            world.changed = now;
            accepting = false;
        }
        if (now - world.changed > (settings.campaign ? BootTimeout : 5000)) WorkerError(Map);
        return;
    }
    if (settings.campaign) {
        if (!Mission(sv_mapname->string)) { WorkerError(Map); return; }
        if (Q_stricmp(world.map, sv_mapname->string)) {
            Q_strncpyz(world.map, sv_mapname->string, sizeof(world.map));
            world.changed = now;
        }
    } else if (Q_stricmp(sv_mapname->string, map)) {
        WorkerError(Map);
        return;
    }
    if (world.phase == Starting) {
        if (resume) {
            const int restored = Cvar_VariableIntegerValue("jar_worldResumeStatus");
            if (!restored && now - world.changed < BootTimeout) return;
            if (restored != 1 || !ResumeBuilders()) { WorkerError(Restore); return; }
            world.resume = false;
        }
        if (world.announce) {
            world.offer = ++state->latestOffer;
            world.announce = false;
        }
        world.phase = Ready;
        world.changed = now;
        world.capacity = sv_maxclients->integer;
        accepting = true;
        if (JAR_VerifiedTestDesktop()) {
            const Process self = Identity(GetCurrentProcess());
            Com_Printf("JA:R QA worker=%u thread=%u born=%llu manager=%u owner=%u session=%s\n",
                unsigned(self.id), unsigned(GetCurrentThreadId()), static_cast<unsigned long long>(self.created),
                unsigned(state->manager.id), unsigned(state->controller.id), state->session);
        }
        Com_Printf("JA:R world %i ready on UDP %i (%s).\n", workerSlot+1, wantedPort, world.map);
    }
    world.heartbeat = now;
    if (settings.campaign) CampaignPlayers(*channel.registry, now);
    else Service(*channel.registry, now);
}

#else // graphical host controls

Handle manager;
bool waiting, stopping, waitingForSeat;

void Status(const char* text) {
    Cvar_Set("ui_jarManagerStatus", text);
    Com_Printf("JA:R host: %s\n", text);
}

const char* Message(Problem error) {
    switch (error) {
        case Port: return "The requested UDP port is busy.";
        case Map: return "The server could not load this map.";
        case Launch: return "Cannot launch the packaged dedicated server.";
        case Profile: return "The server profile is unavailable.";
        case PartyBusy: return "That party is already active in another campaign.";
        case Restore: return "The saved world could not be restored.";
        case TimedOut: return "The world stopped responding.";
        default: return "The dedicated server exited.";
    }
}

void Release() {
    channel.close();
    manager.reset();
    waiting = stopping = waitingForSeat = false;
    Cvar_Set("ui_jarManagerPort", "0");
}

bool Setting(const char* name, const char* fallback) {
    return Cvar_Get(name, fallback, 0)->integer != 0;
}

bool ReadSettings(Settings& out, int port) {
    const char* home = Cvar_VariableString("fs_homepath");
    const char* base = Cvar_VariableString("fs_basepath");
    const char* game = Cvar_VariableString("fs_game");
    const char* suffix = Cvar_VariableString("jar_worldSuffix");
    if (!*home || !*base || std::strlen(base) >= sizeof(out.base) ||
            std::strlen(home) + std::strlen(game) + 90 >= sizeof(out.home) ||
            !mapPicker::SafeName(game) || std::strchr(game, '/') || !JAR_MP_WorldSuffix(suffix))
        return false;
    Q_strncpyz(out.base, base, sizeof(out.base));
    Q_strncpyz(out.home, home, sizeof(out.home));
    Q_strncpyz(out.game, game, sizeof(out.game));
    Q_strncpyz(out.suffix, suffix, sizeof(out.suffix));
    const char* hostname = Cvar_VariableString("sv_hostname");
    if (!*hostname || std::strlen(hostname) > 48 || std::strpbrk(hostname, "\\\"\n\r;")) return false;
    Q_strncpyz(out.hostname, hostname, sizeof(out.hostname));
    out.port = port;
    out.idleSeconds = std::max(0, Cvar_VariableIntegerValue("jar_worldIdleSeconds"));
    out.capacity = std::max(2, std::min(Players, Cvar_VariableIntegerValue("sv_maxclients")));
    out.cheats = Setting("jar_hostCheats", "0");
    out.shared = Setting("jar_sharedEditing", "1");
    out.cleanup = Setting("jar_cleanupDisconnect", "0");
    out.tools = Setting("jar_playerTools", "1");
    out.actors = Setting("jar_mapActorEditing", "1");
    out.editing = out.shared && Setting("jar_worldEditing", "1");
    out.restore = Setting("jar_worldAutoLoad", "1");
    out.autosave = JAR_MP_AutosaveSeconds(Cvar_Get("jar_worldAutoSave", "120", 0)->integer);
    return true;
}

bool Available() {
    if (com_sv_running->integer || (cls.state != CA_DISCONNECTED && cls.state != CA_CINEMATIC)) {
        Status("Leave the current game before starting a host.");
        return false;
    }
    return true;
}

void RegisterController(Registry& state) {
    state.controller = Identity(GetCurrentProcess());
    state.localPort = NET_JAR_BoundPort();
    state.qport = Cvar_VariableIntegerValue("net_qport");
    waiting = true;
    stopping = waitingForSeat = false;
    Cvar_SetValue("ui_jarManagerPort", state.settings.port);
    Status("Starting the independent server...");
}

void StartManager(const std::string& map, const Settings& settings);

void StartHost() {
    if (!Available()) return;
    const int port = Number(Cmd_Argv(2), 65535);
    const std::string map = Cmd_Argv(1);
    if (Cmd_Argc() != 3 || !port || !mapPicker::SafeName(map) ||
            FS_ReadFile(va("maps/%s.bsp", map.c_str()), nullptr) < int(sizeof(dheader_t))) {
        Status("Choose an installed map and a valid UDP port.");
        return;
    }
    Settings settings = {};
    if (!ReadSettings(settings, port)) { Status("Check the server name, game folder and host settings."); return; }
    StartManager(map, settings);
}

#include "server/jar_campaign_client.inc"

void StartManager(const std::string& map, const Settings& settings) {
    const int port = settings.port;
    if (channel.registry) { Status("A server is already attached. Open Server options to rejoin."); return; }
    if (!channel.open(port, true)) { Status("A local server uses this port. Open Server options to rejoin."); return; }
    if (!NET_JAR_ReleaseHostPort(port)) {
        Release();
        Status("The client could not free the requested server port.");
        return;
    }
    bool ok = false;
    {
        Lock state;
        if (state) {
            state->schema = Schema;
            state->bytes = sizeof(Registry);
            state->settings = settings;
            byte random[16];
            Com_RandomBytes(random, sizeof(random));
            for (int i = 0; i < 16; ++i)
                std::snprintf(state->session + 2*i, 3, "%02x", unsigned(random[i]));
            RegisterController(*channel.registry);
            Worker& first = state->worlds[0];
            Q_strncpyz(first.map, map.c_str(), sizeof(first.map));
            first.port = port;
            first.capacity = settings.capacity;
            Start(first, GetTickCount64());
            ok = LaunchServer(*channel.registry, -1, manager);
            if (ok) state->manager = Identity(manager.get());
        }
    }
    if (!ok) { Release(); Status(Message(Launch)); }
}

void AttachHost() {
    if (!Available()) return;
    const int port = Cmd_Argc() == 2 ? Number(Cmd_Argv(1), 65535) : 0;
    if (!port || !NET_JAR_BoundPort()) { Status("Use jar_manager_attach with a valid server port."); return; }
    const bool attached = channel.registry != nullptr;
    if (!attached && !channel.open(port, false)) { Status("No local manager found on that port."); return; }
    bool ok = false;
    {
        Lock state(100);
        if (state && Valid(*channel.registry, port) && !state->shutdown &&
                (Same(state->controller, Identity(GetCurrentProcess())) || ControllerGone(state->controller)) &&
                NET_JAR_ReleaseHostPort(port) && Observe(state->manager, manager)) {
            RegisterController(*channel.registry);
            Worker& entry = state->worlds[0];
            if (entry.phase == Failed && !entry.process.id) Start(entry, GetTickCount64());
            ok = true;
        }
    }
    if (!ok) {
        if (!attached) Release();
        Status("Manager unavailable or controlled by another local client.");
    }
}

void StopHost() {
    Lock state(100);
    if (!state || !Same(state->controller, Identity(GetCurrentProcess()))) {
        Status("Attach to your manager before stopping it.");
        return;
    }
    state->shutdown = true;
    stopping = true;
    waiting = false;
    Status("Stopping the server...");
}

void Init() {
    Cvar_Get("jar_worldIdleSeconds", "300", CVAR_ARCHIVE,
        "Save and unload empty secondary worlds after this many seconds. Zero keeps them running.");
    Cvar_Get("ui_jarManagerStatus", "", CVAR_TEMP);
    Cvar_Get("ui_jarManagerPort", "0", CVAR_TEMP);
    for (int i = 0; i <= 9; ++i) Cvar_Get(va("ui_jarCampaignSlot%i", i), "", CVAR_TEMP);
    Cmd_AddCommand("jar_campaign_index", CampaignIndex, "Read this party's ten campaign summaries");
    Cmd_AddCommand("jar_manager_campaign", StartCampaign, "Start a campaign: map port players party load [slot [flags:seed:mode]]");
    Cmd_AddCommand("jar_manager_start", StartHost, "Start a separate JA:R server: map port");
    Cmd_AddCommand("jar_manager_attach", AttachHost, "Return to a local JA:R server by port");
    Cmd_AddCommand("jar_manager_stop", StopHost, "Stop your managed server and save its worlds");
}

void Frame() {
    if (!channel.registry) return;
    if (!manager.alive()) {
        Status(stopping || channel.registry->shutdown ? "Server stopped." : Message(channel.registry->worlds[0].error));
        Release();
        return;
    }
    if (!waiting) return;
    Lock state;
    if (!state || state->shutdown) return;
    const Worker& world = state->worlds[0];
    if (world.phase == Failed) {
        waiting = false;
        Status(Message(world.error));
    } else if (world.phase == Ready && channel.registry->manager.id) {
        // Keep manager control even when a guest took the owner's place.
        // Do not start the client's connection retry loop against a full party.
        if (state->settings.campaign) {
            const CampaignSeat seat = CampaignAdmission(world);
            if (seat == CampaignSeat::Full) {
                waiting = false;
                Status("Campaign full. Rejoin when a player leaves, or stop the server.");
                return;
            }
            if (seat == CampaignSeat::Departing) {
                if (!waitingForSeat) Status("Waiting for a departing player's place...");
                waitingForSeat = true;
                return;
            }
        }
        waiting = false;
        if (!Available()) return;
        Status("Server ready. Connecting...");
        Cbuf_AddText(va("connect 127.0.0.1:%i\n", world.port));
    }
}
#endif

} // namespace
}} // namespace jar::host

bool JAR_HostBootstrap(int& argc, char** argv, int& exitCode) {
#ifdef DEDICATED
    return jar::host::Bootstrap(argc, argv, exitCode);
#else
    return false;
#endif
}

void JAR_HostConfigure() {
#ifdef DEDICATED
    jar::host::Configure();
#endif
}

void JAR_HostInit() { jar::host::Init(); }
void JAR_HostFrame() { jar::host::Frame(); }
bool JAR_HostAccepting() {
#ifdef DEDICATED
    return jar::host::workerSlot < 0 || jar::host::accepting;
#else
    return true;
#endif
}

#else
bool JAR_HostBootstrap(int&, char**, int&) { return false; }
void JAR_HostConfigure() {}
void JAR_HostInit() {}
void JAR_HostFrame() {}
bool JAR_HostAccepting() { return true; }
#endif

#if defined(_WIN64) && defined(DEDICATED)
void JAR_HostCampaignCheckpoint(const char* selection) {
    using namespace jar::host;
    if (workerSlot != 0 || !settings.campaign) return;
    // Campaigns have one worker. The supervisor waits for its process
    // to exit before starting a replacement. No frame-lock timeout may
    // discard a verified save, including during the map change itself.
    auto& saved = channel.registry->checkpoints;
    const long next = StageCheckpoint(saved,selection);
    InterlockedExchange(&saved.active,next);
}
JAR_CampaignEntry JAR_HostEnterCampaign(client_t* peer) {
    using namespace jar::host;
    if (!settings.campaign || !peer) return JAR_CampaignEntry::Admit;
    const netadr_t& endpoint = peer->netchan.remoteAddress;
    CampaignRole role = CampaignRole::Guest;
    if (ControllerAddress(endpoint)) {
        Lock state;
        if (!state) role = CampaignRole::Unverified;
        else if (ControllerCandidate(*channel.registry, endpoint, peer->netchan.qport))
            role = Controller(*channel.registry,*peer) ?
                CampaignRole::Organizer : CampaignRole::Unverified;
    }
    if (settings.capacity == 1 && role == CampaignRole::Guest) role = CampaignRole::Unverified;
    const auto entry = CampaignEntry(role,int(peer-svs.clients),hostClient,GetTickCount64(),peer->campaignVerifyUntil);
    if (role == CampaignRole::Organizer) ownerJoined = true;
    Cvar_SetValue("jar_campaignHost", hostClient);
    return entry;
}
bool JAR_HostExactPort() { return jar::host::workerSlot >= 0; }
bool JAR_HostSeatAvailable(const netadr_s* from, int qport) {
    using namespace jar::host;
    if (workerSlot < 0) return true;
    Lock state(10);
    if (!state) return false;
    PublishPlayers(state->worlds[workerSlot]);
    return HasPlace(*channel.registry, workerSlot, unsigned(from->ipi), qport, GetTickCount64());
}
bool JAR_HostMapAllowed(const char* name) {
    return !jar::host::settings.campaign || jar::host::Mission(name);
}
bool JAR_HostPeerAllowed(const netadr_s* from, int qport) {
    using namespace jar::host;
    if (!settings.campaign || settings.capacity > 1) return true;
    Lock state;
    return state && ControllerEndpoint(*channel.registry, *from, qport);
}
bool JAR_HostAdvertise() {
    using namespace jar::host;
    if (settings.campaign && settings.capacity == 1) return false;
    return workerSlot < 0 || (workerSlot == 0 && accepting);
}
bool JAR_HostRequest(const char* command) {
    return jar::host::workerSlot >= 0 && jar::host::Request(command);
}
void JAR_HostDepart(client_s* client) {
    if (jar::host::workerSlot >= 0) jar::host::Depart(client);
}
bool JAR_HostCommand(client_s* client) {
    return jar::host::workerSlot >= 0 && jar::host::Command(client);
}
#else
bool JAR_HostExactPort() { return false; }
bool JAR_HostSeatAvailable(const netadr_s*, int) { return true; }
bool JAR_HostMapAllowed(const char*) { return true; }
bool JAR_HostPeerAllowed(const netadr_s*, int) { return true; }
bool JAR_HostAdvertise() { return true; }
JAR_CampaignEntry JAR_HostEnterCampaign(client_s*) { return JAR_CampaignEntry::Admit; }
void JAR_HostCampaignCheckpoint(const char*) {}
bool JAR_HostRequest(const char*) { return false; }
void JAR_HostDepart(client_s*) {}
bool JAR_HostCommand(client_s*) { return false; }
#endif
