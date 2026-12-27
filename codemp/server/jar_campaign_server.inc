// SPDX-License-Identifier: GPL-2.0-only
// Open the party in one worker at a time, independent of the port. The
// supervising process and worker both hold the gate through game shutdown.
Handle partyGate;
Handle soloOwner;
Tick vacantSince, nextOwnerCheck, nextEntryCheck;
bool ownerJoined;
int hostClient = -1;

bool PartyGate(const Settings& config, bool create) {
    if (!config.campaign) return true;
    char token[PartyBytes];
    if (config.party[PartyBytes-1] || !Party(config.party, token)) return false;
    const std::wstring key = L"Local\\JAR.Campaign." + std::wstring(token, token + std::strlen(token));
    if (create) {
        partyGate.reset(CreateMutexW(nullptr, FALSE, key.c_str()));
        return partyGate.get() && GetLastError() != ERROR_ALREADY_EXISTS;
    }
    partyGate.reset(OpenMutexW(SYNCHRONIZE, FALSE, key.c_str()));
    return partyGate.get() != nullptr;
}

// A fast map restart queues the new server ID for primed clients. Their
// old-ID commands can be ignored until ClientBegin delivers that update.
void RetryCampaignEntry(Tick now) {
    if (now < nextEntryCheck) return;
    nextEntryCheck = now + 50;
    for (int i = 0; i < sv_maxclients->integer; ++i) {
        client_t& client = svs.clients[i];
        if (client.campaignVerifyUntil && client.state == CS_PRIMED)
            SV_ClientEnterWorld(&client, &client.lastUsercmd);
    }
}

void CampaignPlayers(Registry& state, Tick now) {
    Worker& world = state.worlds[0];
    world.population = world.occupants = 0;
    bool found = false;
    for (int i = 0; i < sv_maxclients->integer; ++i) {
        client_t& client = svs.clients[i];
        if (client.state != CS_FREE) ++world.occupants;
        if (!Human(client)) continue;
        ++world.population;
        if (now >= nextOwnerCheck && !client.campaignVerifyUntil && Controller(state, client)) {
            hostClient = i;
            found = true;
            ownerJoined = true;
        }
    }
    if (now >= nextOwnerCheck) {
        if (!found) hostClient = -1;
        Cvar_SetValue("jar_campaignHost", hostClient);
        nextOwnerCheck = now + 250;
    }
    if (settings.capacity != 1) return;
    if (world.population) vacantSince = 0;
    else if (!vacantSince) vacantSince = now;
    else if (now - vacantSince >= (ownerJoined ? 3000 : BootTimeout)) state.shutdown = true;
}
