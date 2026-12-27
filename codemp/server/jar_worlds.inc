// SPDX-License-Identifier: GPL-2.0-only
// Runs inside a managed worker. The manager owns processes. The workers
// publish player names and communicate with their own connected clients.
static_assert(MAX_SAY_TEXT == ChatBytes, "Chat message size");
Tick lastChat;
unsigned lastOffer;

struct Member {
    int world;
    char name[Names];
};

struct Peer {
    int connected, challenge;
    int requested, ticket, created, approved, builder;
    bool blocked;
    unsigned requestedRevision, createdRevision;
    Tick deadline, nextList, nextChange;
    bool refresh;
    int first, count;
    Member roster[Slots * Players];
};

Peer peers[Players];

Peer& ClientState(client_t* client) {
    Peer& peer = peers[client - svs.clients];
    if (client->lastConnectTime != peer.connected || client->challenge != peer.challenge) {
        peer = {};
        peer.connected = client->lastConnectTime;
        peer.challenge = client->challenge;
    }
    return peer;
}

bool Human(const client_t& client) {
    return client.state >= CS_CONNECTED && client.netchan.remoteAddress.type != NA_BOT;
}

// Do the heavy check in the new process, so opening a large BSP never blocks
// physics or snapshots on the world where the request was made.
bool Playable(const char* name) {
    if (!mapPicker::SafeName(name)) return false;
    fileHandle_t file = 0;
    const long size = FS_FOpenFileRead(va("maps/%s.bsp", name), &file, qtrue);
    if (!file) return false;
    dheader_t header = {};
    std::string entities;
    if (size >= long(sizeof(header)) && FS_Read(&header, sizeof(header), file) == sizeof(header)
            && mapPicker::ValidHeader(header, size)) {
        const auto& lump = header.lumps[LUMP_ENTITIES];
        if (lump.filelen > 0 && lump.filelen <= 4*1024*1024 &&
                FS_Seek(file, lump.fileofs, FS_SEEK_SET) >= 0) {
            entities.resize(lump.filelen);
            if (FS_Read(&entities[0], lump.filelen, file) != lump.filelen) entities.clear();
        }
    }
    FS_FCloseFile(file);
    return !entities.empty() && mapPicker::ReadEntities(entities, mapPicker::StartMode::MultiplayerFFA).playable;
}

// Authority comes from the attached local GUI process and its actual UDP
// endpoint. Never trust a display name, slot number or user-supplied flag.
bool ControllerAddress(const netadr_t& endpoint) {
    const byte loopback[4] = {127, 0, 0, 1};
    return endpoint.type == NA_IP && !std::memcmp(endpoint.ip, loopback, 4);
}

bool ControllerCandidate(const Registry& state, const netadr_t& endpoint, int clientPort) {
    return ControllerAddress(endpoint) && state.qport == clientPort && state.localPort == int(ntohs(endpoint.port));
}

bool ControllerEndpoint(const Registry& state, const netadr_t& endpoint, int clientPort) {
    if (!ControllerCandidate(state,endpoint,clientPort)) return false;
    Handle owner;
    if (!Observe(state.controller, owner)) return false;
    DWORD bytes = 0;
    if (GetExtendedUdpTable(nullptr, &bytes, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0)
            != ERROR_INSUFFICIENT_BUFFER || !bytes || bytes > 16*1024*1024) return false;
    std::vector<byte> buffer(bytes);
    if (GetExtendedUdpTable(buffer.data(), &bytes, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0)
            != NO_ERROR) return false;
    const auto* table = reinterpret_cast<const MIB_UDPTABLE_OWNER_PID*>(buffer.data());
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
        const MIB_UDPROW_OWNER_PID& row = table->table[i];
        if (row.dwOwningPid == state.controller.id && LOWORD(row.dwLocalPort) == endpoint.port &&
                (!row.dwLocalAddr || row.dwLocalAddr == unsigned(endpoint.ipi))) return true;
    }
    return false;
}

bool Controller(const Registry& state, const client_t& client) {
    return ControllerEndpoint(state, client.netchan.remoteAddress, client.netchan.qport);
}

// These requests have their own bounded control and roster queues. Chat
// stays under the engine's normal flood protection, including local chat.
bool Request(const char* command) {
    for (const char* supported : { "jar_world_list", "jar_world_create", "jar_world_join",
            "jar_world_arrived", "jar_world_cancel", "jar_world_stop", "jar_world_save_now", "jar_world_save_copy" })
        if (!Q_stricmp(command, supported)) return true;
    return false;
}

bool Budget(const client_t& client, int cost = 1) {
    return client.reliableSequence - client.reliableAcknowledge + cost <= MAX_RELIABLE_COMMANDS / 2;
}

void Error(client_t* client, const char* reason) {
    if (Budget(*client)) SV_SendServerCommand(client, "jar_world_error \"%s\"", reason);
}

template<size_t N>
void Clean(char (&dest)[N], const char* source) {
    size_t count = 0;
    while (*source && count + 1 < N) {
        const unsigned char c = *source++;
        if (c < 32 || c == 127) continue;
        dest[count++] = c == '"' || c == '\\' ? '\'' : char(c);
    }
    dest[count] = '\0';
}

void Broadcast(const char* text) {
    for (int i = 0; i < sv_maxclients->integer; ++i) {
        client_t* other = &svs.clients[i];
        if (other->state == CS_ACTIVE && Human(*other) && Budget(*other))
            SV_SendServerCommand(other, "chat \"%s\" -1", text);
    }
}

void Chat(Registry& state, const client_t& client, bool local) {
    char name[Names], message[ChatBytes], text[ChatBytes];
    Clean(name, client.name);
    Clean(message, Cmd_Args());
    if (!*message) return;
    if (local) Com_sprintf(text, sizeof(text), "^5[Here]^7 %s^7: ^2%s", name, message);
    else Com_sprintf(text, sizeof(text), "^5[%s #%i]^7 %s^7: ^2%s", map, workerSlot+1, name, message);
    if (local) Broadcast(text);
    else {
        Q_strncpyz(state.chat[state.chatSequence % ChatSlots], text, ChatBytes);
        ++state.chatSequence;
    }
}

void Create(Registry& state, client_t* client, Tick now) {
    const char* name = Cmd_Argv(1);
    if (Cmd_Argc() != 2 || !mapPicker::SafeName(name) ||
            FS_ReadFile(va("maps/%s.bsp", name), nullptr) < int(sizeof(dheader_t))) {
        Error(client, "Choose an installed Sandbox map.");
        return;
    }
    for (int slot = 1; slot < Slots; ++slot) {
        Worker& next = state.worlds[slot];
        // An invalid map or occupied port should not consume a slot
        // forever. Never recycle a world that reached readiness.
        if (next.phase != Unused && !(next.phase == Failed && next.announce && !next.process.id)) continue;
        const int port = state.settings.port + slot;
        if (port > 65535) {
            Error(client, "Choose a lower base port to add more worlds.");
            return;
        }
        const unsigned revision = next.revision + 1;
        next = {};
        next.revision = revision;
        next.port = port;
        next.capacity = state.settings.capacity;
        next.announce = true;
        Q_strncpyz(next.map, name, sizeof(next.map));
        Start(next, now);
        Peer& peer = ClientState(client);
        peer.refresh = true;
        peer.created = slot+1;
        peer.createdRevision = revision;
        Com_Printf("JA:R preparing world %i on UDP %i (%s).\n", slot+1, port, name);
        return;
    }
    Error(client, "All eight world slots are in use.");
}

void Join(Registry& state, client_t* client, Peer& peer, Tick now) {
    const int target = Number(Cmd_Argv(1), Slots);
    const int ticket = Number(Cmd_Argv(2), 65535);
    if (Cmd_Argc() != 3 || !target || !ticket || target == workerSlot+1 ||
            state.worlds[target-1].phase == Unused) {
        Error(client, "Select another world.");
        return;
    }
    Worker& next = state.worlds[target-1];
    if ((next.phase == Failed || next.phase == Sleeping) && !next.process.id) Start(next, now);
    peer.approved = 0;
    peer.requested = target;
    peer.ticket = ticket;
    peer.requestedRevision = next.revision;
    peer.deadline = now + BootTimeout + SaveTimeout;
}

void Travel(Registry& state, client_t* client, Peer& peer, Tick now) {
    if (!peer.requested || !Budget(*client)) return;
    Worker& destination = state.worlds[peer.requested-1];
    if (destination.revision != peer.requestedRevision) {
        Error(client, "That world changed. Select the new map to join.");
        peer.requested = 0;
        return;
    }
    if (destination.phase == Sleeping) Start(destination, now);
    if (destination.phase == Failed || now >= peer.deadline) {
        Error(client, destination.error == Port ? "That world's UDP port is busy." :
              destination.error == Restore ? "The saved world could not be restored." :
              "That world could not start. You are still here.");
    } else if (destination.phase != Ready) return;
    else if (!Reserve(state, workerSlot, peer.requested-1, unsigned(client->netchan.remoteAddress.ipi),
            client->netchan.qport, peer.ticket, now))
        Error(client, "That world is full or holding a place for another traveler.");
    else {
        peer.approved = peer.requested;
        SV_SendServerCommand(client, "jar_world_travel %i %s %i %i",
            peer.requested, destination.map, destination.port, peer.ticket);
    }
    peer.requested = 0;
}

// Only the worker issues these numeric events through the server-console
// API. No client-provided text, builder number or object ID is forwarded.
int away[Slots * Players];
Tick nextReap;

void BuilderEvent(const char* action, int slot, int builder, bool blocked) {
    char line[96];
    Com_sprintf(line, sizeof(line), "jar_world_builder %s %d %d %d", action, slot, builder, blocked ? 1 : 0);
    Cmd_TokenizeString(line);
    GVM_ConsoleCommand();
}

void PublishPlayers(Worker& world);

void Depart(client_t* client) {
    if (Cmd_Argc() != 2 || !Session(Cmd_Argv(1)) || !Human(*client)) return;
    Peer& peer = ClientState(client);
    if (!peer.approved) return;
    Lock guard(50);
    if (!guard || guard->shutdown) return;
    Registry& state = *channel.registry;
    for (auto& trip : state.worlds[workerSlot].departed) {
        if (!Accepted(trip, unsigned(client->netchan.remoteAddress.ipi), client->netchan.qport,
                      peer.approved, peer.ticket, GetTickCount64()) || trip.builder) continue;
        for (int& saved : away) {
            if (saved) continue;
            if (!peer.builder && state.lastBuilder == INT_MAX) return;
            saved = trip.builder = peer.builder ? peer.builder : ++state.lastBuilder;
            trip.blocked = peer.blocked;
            Q_strncpyz(trip.receipt, Cmd_Argv(1), sizeof(trip.receipt));
            peer.approved = 0;
            BuilderEvent("leave", int(client - svs.clients), saved, trip.blocked);
            return;
        }
    }
}

void Complete(Registry& state, client_t& client, Peer& peer, Transfer& trip, const char* receipt) {
    if (trip.builder) {
        if (peer.builder || !Receipt(trip, receipt)) return;
        peer.builder = trip.builder;
        peer.blocked = trip.blocked;
        for (int& saved : away)
            if (saved == trip.builder) saved = 0;
        // Publish the new occupant before clearing the reservation. Other
        // workers must never see this player as having left the server.
        PublishPlayers(state.worlds[workerSlot]);
        BuilderEvent("return", int(&client - svs.clients), trip.builder, trip.blocked);
    }
    trip = {};
}

void Cancel(Registry& state, client_t& client, Peer& peer, Tick now) {
    const int ticket = Number(Cmd_Argv(1), 65535);
    if (!ticket || (Cmd_Argc() != 2 && Cmd_Argc() != 3)) return;
    if (peer.ticket == ticket) peer.requested = peer.approved = 0;
    for (auto& reservation : state.worlds[workerSlot].departed)
        if (Accepted(reservation, unsigned(client.netchan.remoteAddress.ipi),
                client.netchan.qport, reservation.id, ticket, now)) {
            Complete(state, client, peer, reservation, Cmd_Argv(2));
            break;
        }
}

void Arrived(Registry& state, client_t& client, Peer& peer, Tick now) {
    const int origin = Number(Cmd_Argv(1), Slots);
    const int ticket = Number(Cmd_Argv(2), 65535);
    if (!origin || !ticket || (Cmd_Argc() != 3 && Cmd_Argc() != 4)) return;
    for (auto& reservation : state.worlds[origin-1].departed)
        if (Accepted(reservation, unsigned(client.netchan.remoteAddress.ipi),
                client.netchan.qport, workerSlot+1, ticket, now)) {
            Complete(state, client, peer, reservation, Cmd_Argv(3));
            break;
        }
}

bool Command(client_t* client) {
    const char* command = Cmd_Argv(0);
    // Consent follows the player, unlike map-local tool settings. The
    // game still applies the command and its own server policy normally.
    if (!std::strcmp(command, "jar_allowTools") && Human(*client)) {
        if (!std::strcmp(Cmd_Argv(1), "0")) ClientState(client).blocked = true;
        if (!std::strcmp(Cmd_Argv(1), "1")) ClientState(client).blocked = false;
        return false;
    }
    const bool global = !Q_stricmp(command, "say");
    const bool local = !Q_stricmp(command, "say_team") || !Q_stricmp(command, "jar_world_local");
    if (settings.campaign) {
        // Campaign has one continuous world. Keep its native chat and
        // campaign commands, with no Sandbox travel, editing or saves.
        if (!Request(command)) return false;
        Error(client, "Server Worlds is available in Sandbox.");
        return true;
    }
    if (!global && !local && !Request(command)) return false;
    if (!accepting || !Human(*client) || client->state != CS_ACTIVE) return true;
    Lock guard(10);
    if (!guard || guard->shutdown) return true;
    Registry& state = *channel.registry;
    Tick now = GetTickCount64();
    Peer& peer = ClientState(client);
    if (global || local) Chat(state, *client, local);
    else if (!Q_stricmp(command, "jar_world_arrived")) Arrived(state, *client, peer, now);
    else if (!Q_stricmp(command, "jar_world_cancel")) Cancel(state, *client, peer, now);
    else if (!Q_stricmp(command, "jar_world_list")) {
        if (now >= peer.nextList) {
            peer.refresh = true;
            peer.nextList = now + 300;
        }
    } else if (now >= peer.nextChange) {
        peer.nextChange = now + 150;
        if (!Q_stricmp(command, "jar_world_join")) Join(state, client, peer, now);
        else if (!Controller(state, *client)) Error(client, "Only the server owner can do that.");
        else if (!Q_stricmp(command, "jar_world_create")) Create(state, client, now);
        else if (!Q_stricmp(command, "jar_world_stop")) state.shutdown = true;
        else if (!Q_stricmp(command, "jar_world_save_now")) Cbuf_AddText("jar_world_save_now\n");
        else if (!Q_stricmp(command, "jar_world_save_copy")) Cbuf_AddText("jar_world_save_copy\n");
    } else Error(client, "Wait a moment and try again.");
    return true;
}

void Roster(const Registry& state, client_t* client, Peer& peer) {
    if (peer.refresh && peer.first == peer.count && Budget(*client, Slots+2)) {
        int worlds = 0;
        for (const Worker& world : state.worlds)
            if (world.phase != Unused) ++worlds;
        const bool admin = Controller(state, *client);
        SV_SendServerCommand(client, "jar_world_list %i %i %i", workerSlot+1, admin ? 1 : 0, worlds);
        // A newly attached host can have different local preferences. Only
        // the active worker knows whether its Save buttons apply.
        if (admin) SV_SendServerCommand(client, "jar_world_saving %i %i", workerSlot+1,
            JAR_MP_AutosaveSeconds(Cvar_VariableIntegerValue("jar_worldAutoSave")) > 0 ? 1 : 0);
        peer.refresh = false;
        peer.first = peer.count = 0;
        for (int i = 0; i < Slots; ++i) {
            const Worker& world = state.worlds[i];
            if (world.phase == Unused) continue;
            SV_SendServerCommand(client, "jar_world_info %i %s %i %s %i %i",
                i+1, world.map, world.port, Label(world.phase), world.population, world.capacity);
            for (int n = 0; n < world.population && n < Players; ++n) {
                Member& member = peer.roster[peer.count++];
                member.world = i+1;
                Q_strncpyz(member.name, world.names[n], Names);
            }
        }
    }
    // Even eight full worlds cannot overflow a slow client's reliable
    // command window. Names follow the compact list in bounded batches.
    for (int count = 0; count < 10 && peer.first < peer.count && Budget(*client); ++count) {
        const Member& member = peer.roster[peer.first++];
        SV_SendServerCommand(client, "jar_world_player %i \"%s\"", member.world, member.name);
    }
}

void PublishPlayers(Worker& world) {
    world.population = world.occupants = 0;
    for (int i = 0; i < sv_maxclients->integer; ++i) {
        client_t& client = svs.clients[i];
        if (client.state >= CS_CONNECTED) ++world.occupants;
        if (Human(client)) {
            world.online[world.population] = { unsigned(client.netchan.remoteAddress.ipi), client.netchan.qport, ClientState(&client).builder };
            Clean(world.names[world.population++], client.name);
        }
    }
}

bool ResumeBuilders() {
    jarSleepState_t& saved = channel.saved(workerSlot);
    const int result = GVM_SleepBuilders(saved, true);
    if (!result) return false;
    if (result < 0) {
        // A verified fallback revision may have different node ordering.
        // Never apply stale owner or Undo metadata to another revision.
        Com_Printf("JA:R sleep revision changed. Restored as server-owned.\n");
    } else {
        // Service immediately retires builders who quit during sleep.
        std::memcpy(away, saved.builders, sizeof(away));
    }
    std::memset(&saved, 0, sizeof(saved));
    return true;
}

void Service(Registry& state, Tick now) {
    Worker& world = state.worlds[workerSlot];
    PublishPlayers(world);
    world.inbound = world.population ? 0 : LastInbound(state, workerSlot, now);
    if (now >= nextReap) {
        nextReap = now + 1000;
        for (int& saved : away) {
            if (!saved || BuilderPresent(state, saved, now)) continue;
            // Intentional disconnect in another world or expired transfer.
            // Run potentially expensive cleanup outside the registry lock.
            Cbuf_AddText(va("jar_world_builder forget 0 %d 0\n", saved));
            saved = 0;
        }
    }

    // Save-new-copy changes this world's active journal. Preserve its
    // suffix and restore policy through a later restart of this worker.
    const char* suffix = Cvar_VariableString("jar_worldSuffix");
    if (JAR_MP_WorldSuffix(suffix)) {
        Q_strncpyz(world.suffix, suffix, sizeof(world.suffix));
        world.restore = Cvar_VariableIntegerValue("jar_worldAutoLoad") != 0;
        world.autosave = JAR_MP_AutosaveSeconds(Cvar_VariableIntegerValue("jar_worldAutoSave"));
        world.saveSettings = true;
    }

    // The entry world stays online for discovery and fresh connections.
    // Closing a secondary is a two-phase operation. Block new admissions,
    // wait for the game to verify the save, then allow a normal shutdown.
    if (world.phase == Saving) {
        int result = Cvar_VariableIntegerValue("jar_worldHibernateStatus");
        if (result == 1 && !world.population && GVM_SleepBuilders(channel.saved(workerSlot), false) != 1)
            result = -1;
        if (Hibernate(world, now, result)) {
            Com_Printf("JA:R world %i saved and sleeping.\n", workerSlot+1);
            quitting = true;
            Cbuf_AddText("quit\n");
        } else if (world.phase == Ready) {
            accepting = true;
            Com_Printf("JA:R world %i kept online because the save was not confirmed.\n", workerSlot+1);
        }
        return;
    }
    if (workerSlot && CanSleep(world, now, settings.idleSeconds)) {
        accepting = false;
        world.phase = Saving;
        world.changed = now;
        Cvar_Set("jar_worldHibernateStatus", "0");
        Cbuf_AddText("jar_world_hibernate\n");
        return;
    }
    for (int i = 0; i < sv_maxclients->integer; ++i) {
        client_t* client = &svs.clients[i];
        if (client->state != CS_ACTIVE || !Human(*client)) continue;
        if (state.latestOffer != lastOffer) {
            for (int n = 0; n < Slots; ++n) {
                const Worker& next = state.worlds[n];
                if (n != workerSlot && next.phase == Ready && next.offer > lastOffer && Budget(*client))
                    SV_SendServerCommand(client, "jar_world_offer %i %s %i", n+1, next.map, next.port);
            }
        }
        Peer& peer = ClientState(client);
        if (peer.created && Budget(*client)) {
            const Worker& created = state.worlds[peer.created-1];
            if (created.revision != peer.createdRevision || created.phase != Starting) {
                if (created.phase == Failed && created.revision == peer.createdRevision)
                    Error(client, created.error == Port ? "That world's UDP port is busy." :
                          created.error == Map ? "The map has no playable Sandbox start." :
                          "Could not start the new world.");
                peer.created = 0;
                peer.refresh = true;
            }
        }
        Travel(state, client, peer, now);
        Roster(state, client, peer);
    }
    lastOffer = state.latestOffer;
    if (state.chatSequence - lastChat > ChatSlots) lastChat = state.chatSequence - ChatSlots;
    for (int count = 0; count < 8 && lastChat < state.chatSequence; ++count, ++lastChat)
        Broadcast(state.chat[lastChat % ChatSlots]);
}
