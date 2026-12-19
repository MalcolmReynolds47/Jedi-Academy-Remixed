// SPDX-License-Identifier: GPL-2.0-only
#include "client/client.h"
#include "client/cl_jar_travel.h"
#include "server/jar_host_state.h"
#include "sys/sys_public.h"
#include "ui/jar_map_bsp.h"
#include <cstdio>

namespace {
using namespace jar::host;

// Survives CL_Disconnect and cgame recreation. Only an explicit client-side
// Join action can start a transfer. A server offer never moves the player.
enum Step { Idle, Requested, Approved, Connecting, Returning };

struct Trip {
    Step step;
    bool refused;
    unsigned started;
    int originId, targetId, base, ticket;
    char receipt[SessionBytes];
    char session[SessionBytes], oldMap[MapBytes], newMap[MapBytes];
    netadr_t origin, target;
} trip;

unsigned Now() { return unsigned(Sys_Milliseconds()); }

void Report(const char* message) {
    Cvar_Set("ui_jarTravelStatus", message);
    Cvar_SetValue("ui_jarTravelPending", trip.step == Idle ? 0 : trip.targetId);
    if (*message) Com_Printf("JA:R travel: %s\n", message);
}

void Finish(const char* message) {
    trip = {};
    Report(message);
}

const char* Info() {
    int offset = cl.gameState.stringOffsets[CS_SERVERINFO];
    return offset > 0 && offset < cl.gameState.dataCount ? cl.gameState.stringData + offset : "";
}

int PortOf(const netadr_t& address) {
    return static_cast<unsigned short>(BigShort(address.port));
}

bool Expected(int id, const netadr_t& endpoint, const char* map) {
    if (clc.demoplaying || !NET_CompareAdr(&clc.serverAddress, &endpoint)) return false;
    const char* info = Info();
    return !std::strcmp(Info_ValueForKey(info, "jar_worldSession"), trip.session) &&
        Number(Info_ValueForKey(info, "jar_worldId"), Slots) == id &&
        Number(Info_ValueForKey(info, "jar_worldBasePort"), 65535) == trip.base &&
        !Q_stricmp(Info_ValueForKey(info, "mapname"), map);
}

void Decline(const char* message) {
    if ((trip.step == Requested || trip.step == Approved) && cls.state == CA_ACTIVE &&
            Expected(trip.originId, trip.origin, trip.oldMap))
        CL_AddReliableCommand(va("jar_world_cancel %i", trip.ticket), qfalse);
    Finish(message);
}

#include "client/cl_jar_worlds.inc"

void Join() {
    Cvar_Set("ui_jarWorldOffer","");
    Cvar_Set("ui_jarWorldError","");
    if (trip.step == Connecting || trip.step == Returning) return;
    if (trip.step != Idle) Decline("");
    if (Cmd_Argc() != 2 || cls.state != CA_ACTIVE || clc.demoplaying ||
            clc.serverAddress.type != NA_IP || com_sv_running->integer) {
        Finish("Join a managed server first.");
        return;
    }

    trip = {};
    const char* info = Info();
    trip.base = Number(Info_ValueForKey(info, "jar_worldBasePort"), 65535);
    trip.originId = Number(Info_ValueForKey(info, "jar_worldId"), Slots);
    trip.targetId = Number(Cmd_Argv(1), Slots);
    const char* session = Info_ValueForKey(info, "jar_worldSession");
    if (!trip.targetId || trip.originId == trip.targetId || !Session(session) ||
            !CanTravel(trip.base, trip.originId, PortOf(clc.serverAddress))) {
        Finish("Select a different world on this server.");
        return;
    }
    Q_strncpyz(trip.session, session, sizeof(trip.session));
    Q_strncpyz(trip.oldMap, Info_ValueForKey(info, "mapname"), sizeof(trip.oldMap));
    if (!jar::mapPicker::SafeName(trip.oldMap)) { Finish("Invalid current map."); return; }
    trip.origin = clc.serverAddress;
    unsigned short request = 0;
    Com_RandomBytes(reinterpret_cast<byte*>(&request), sizeof(request));
    trip.ticket = request ? request : 1;
    trip.started = Now();
    trip.step = Requested;
    CL_AddReliableCommand(va("jar_world_join %i %i", trip.targetId, trip.ticket), qfalse);
    Report("Waiting for the world to be ready...");
}

void Stay() {
    Cvar_Set("ui_jarWorldOffer","");
    Cvar_Set("ui_jarWorldError","");
    if (trip.step == Requested || trip.step == Approved) Decline("Staying in this world.");
}

void Change(Step step) {
    trip.step = step;
    trip.refused = false;
    trip.started = Now();
    const netadr_t& endpoint = step == Connecting ? trip.target : trip.origin;
    Report(step == Connecting ? "Joining the new world..." : "Transfer failed. Returning to the previous world...");
    // Convert the existing numeric address locally. Never execute text or
    // follow a host name received from a server command.
    char line[64];
    std::snprintf(line, sizeof(line), "connect %s", NET_AdrToString(&endpoint));
    Cmd_ExecuteString(line);
}
} // namespace

// Only an approved move out of the origin is a travel disconnect.
// The one-use value never enters userinfo, a save, a cvar or the roster.
const char* CL_JAR_DisconnectCommand() {
    if (trip.step != Connecting || !Expected(trip.originId, trip.origin, trip.oldMap))
        return "disconnect";
    return va("disconnect %s", trip.receipt);
}

void CL_JAR_TravelInit() {
    DirectoryReset();
    Cvar_Get("ui_jarTravelStatus", "", CVAR_TEMP);
    Cvar_Get("ui_jarTravelPending", "0", CVAR_TEMP);
    Cmd_AddCommand("jar_world_join", Join, "Travel to a numbered world on this server");
    Cmd_AddCommand("jar_world_stay", Stay, "Cancel a pending world transfer");
}

void CL_JAR_TravelCancel() {
    if (trip.step != Idle) Decline("");
}

void CL_JAR_TravelConnect(const char* address) {
    DirectoryReset();
    if (trip.step == Idle) return;
    if (CL_JAR_TravelRestricted()) {
        const netadr_t& expected = trip.step == Connecting ? trip.target : trip.origin;
        if (!std::strcmp(address, NET_AdrToString(&expected))) return;
    }
    CL_JAR_TravelCancel();
}

bool CL_JAR_TravelRestricted() {
    return trip.step == Connecting || trip.step == Returning;
}

bool CL_JAR_TravelGameState() {
    if (trip.step == Connecting) return Expected(trip.targetId, trip.target, trip.newMap);
    if (trip.step == Returning) return Expected(trip.originId, trip.origin, trip.oldMap);
    return true;
}

bool CL_JAR_TravelCommand(const char* command) {
    if (!std::strcmp(command, "jar_world_error") && trip.step == Requested)
        Decline("The transfer was declined. You are still here.");
    if (std::strcmp(command, "jar_world_travel")) return WorldMessage(command);
    if (trip.step != Requested || cls.state != CA_ACTIVE || Cmd_Argc() != 5 ||
            Number(Cmd_Argv(1), Slots) != trip.targetId || Number(Cmd_Argv(4), 65535) != trip.ticket ||
            !Expected(trip.originId, trip.origin, trip.oldMap)) return true;
    const int port = Number(Cmd_Argv(3), 65535);
    const char* map = Cmd_Argv(2);
    if (!CanTravel(trip.base, trip.targetId, port) || !jar::mapPicker::SafeName(map)) {
        Decline("Invalid destination. You are still here.");
        return true;
    }
    if (FS_ReadFile(va("maps/%s.bsp", map), nullptr) < int(sizeof(dheader_t))) {
        Decline("Install the destination map first. You are still here.");
        return true;
    }
    byte bytes[16];
    if (!Sys_RandomBytes(bytes, sizeof(bytes))) {
        Decline("Could not prepare travel. You are still here.");
        return true;
    }
    for (unsigned i = 0; i < sizeof(bytes); ++i)
        std::snprintf(trip.receipt + 2*i, 3, "%02x", unsigned(bytes[i]));
    trip.target = trip.origin;
    trip.target.port = BigShort(static_cast<short>(port));
    Q_strncpyz(trip.newMap, map, sizeof(trip.newMap));
    trip.step = Approved;
    return true;
}

void CL_JAR_TravelReply(const char* message) {
    // Inspect only definitive refusals from the selected endpoint before
    // localization. A temporary "reconnect too soon" can still succeed.
    if (trip.step != Connecting || cls.state != CA_CHALLENGING || !clc.connectPacketCount ||
            !NET_CompareAdr(&clc.serverAddress, &trip.target)) return;
    if (!std::strcmp(message, "@@@INVALID_ESCAPE_TO_MAIN\n") ||
            !std::strcmp(message, "@@@SERVER_IS_FULL\n") ||
            !std::strcmp(message, "You are banned from this server.\n"))
        trip.refused = true;
}

void CL_JAR_TravelFrame() {
    if (trip.step == Idle) return;
    const unsigned elapsed = Now() - trip.started;
    if (trip.step == Requested || trip.step == Approved) {
        if (cls.state != CA_ACTIVE || !Expected(trip.originId, trip.origin, trip.oldMap)) {
            CL_JAR_TravelCancel();
            return;
        }
        if (elapsed > BootTimeout + SaveTimeout + 5000) {
            Decline("The world was not ready in time. You are still here.");
            return;
        }
        // Leave server-command parsing before starting a fresh connection.
        if (trip.step == Approved) Change(Connecting);
        return;
    }
    if (cls.state == CA_ACTIVE && CL_JAR_TravelGameState()) {
        if (trip.step == Connecting)
            CL_AddReliableCommand(va("jar_world_arrived %i %i %s", trip.originId, trip.ticket, trip.receipt), qfalse);
        else
            CL_AddReliableCommand(va("jar_world_cancel %i %s", trip.ticket, trip.receipt), qfalse);
        Finish(trip.step == Connecting ? "Joined the new world." : "Returned to the previous world.");
        return;
    }
    const unsigned timeout = cls.state >= CA_LOADING ? 60000 : 12000;
    if (!trip.refused && cls.state != CA_DISCONNECTED && elapsed < timeout) return;
    if (trip.step == Connecting) Change(Returning);
    else {
        Finish("Both worlds are unavailable. Reconnect from the main menu.");
        if (cls.state != CA_DISCONNECTED) CL_Disconnect(qtrue);
    }
}
