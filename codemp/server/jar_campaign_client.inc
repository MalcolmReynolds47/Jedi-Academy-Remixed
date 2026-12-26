// SPDX-License-Identifier: GPL-2.0-only
// Graphical controller only. Never search mounted archives or another
// profile for the party's saves. All paths except the party token are fixed.
bool CampaignProfile(Settings& out, const char* token, char (&home)[PathBytes]) {
    const char* profile = Cvar_VariableString("fs_homepath");
    const char* base = Cvar_VariableString("fs_basepath");
    const char* game = Cvar_VariableString("fs_game");
    if (!Party(token, out.party) || !CampaignHome(profile, out.party, home) ||
            !*base || std::strlen(base) >= sizeof(out.base) || Q_stricmp(game, "JediAcademyRemixedMP"))
        return false;
    Q_strncpyz(out.game, game, sizeof(out.game));
    Q_strncpyz(out.home, profile, sizeof(out.home));
    Q_strncpyz(out.base, base, sizeof(out.base));
    return true;
}

// Preserve the replace warning when an index is unreadable. Only inspect
// file attributes here, never checkpoint contents or player records.
bool CampaignOccupied(const char* home, const char* game, int slot) {
    if (slot < 0 || slot > 9) return false;
    for (const char* suffix : {".txt", "-a-commit.dat", "-b-commit.dat", "-a.dat", "-b.dat"}) {
        const char* path = FS_BuildOSPath(home, game, va("campaign/slot-%i%s", slot, suffix));
        if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) return true;
        const DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) return true;
    }
    return false;
}

void CampaignIndex() {
    unsigned occupied = 0;
    Settings party = {};
    char home[PathBytes];
    const bool valid = Cmd_Argc() == 2 && CampaignProfile(party, Cmd_Argv(1), home);
    for (int i = 0; i <= 9; ++i) {
        SaveIndex save = {};
        char value[96] = {};
        if (valid && ReadCampaignIndex(home, party, i, save)) {
            const auto& r = save.random;
            if (r.flags)
                std::snprintf(value, sizeof(value), "%s %i %i %d:%d:%d", save.map, save.completed, save.players,
                              r.flags, r.seed, r.mode);
            else
                std::snprintf(value, sizeof(value), "%s %i %i", save.map, save.completed, save.players);
        }
        if (valid && (*value || CampaignOccupied(home, party.game, i))) occupied |= 1u << i;
        Cvar_Set(va("ui_jarCampaignSlot%i", i), value);
    }
    Cvar_Set("ui_jarCampaignOccupied", va("%u", occupied));
}

void StartCampaign() {
    if (!Available()) return;
    const int port = Number(Cmd_Argv(2), 65535);
    const int players = Number(Cmd_Argv(3), 4);
    if (Cmd_Argc() < 6 || Cmd_Argc() > 8 || !port || !players ||
            !Digit(Cmd_Argv(5), 1) || (Cmd_Argc() >= 7 && !Digit(Cmd_Argv(6), 9))) {
        Status("Use a valid UDP port, 1-4 players, New or Load and slot 0-9.");
        return;
    }
    const std::string map = Cmd_Argv(1);
    if (!Mission(map.c_str()) || FS_ReadFile(va("maps/%s.bsp", map.c_str()), nullptr) < int(sizeof(dheader_t))) {
        Status("Choose an installed retail campaign mission.");
        return;
    }

    Settings settings = {};
    char home[PathBytes];
    if (!CampaignProfile(settings, Cmd_Argv(4), home)) {
        Status("Use a party name with 1-16 letters, digits, underscores or hyphens.");
        return;
    }
    settings.campaign = true;
    settings.port = port;
    // Older launch commands supply 2 or 3 for a hosted game. Only the
    // private solo flag matters now. The server counts active players.
    settings.capacity = players == 1 ? 1 : 4;
    settings.load = *Cmd_Argv(5) == '1';
    if (!settings.load && map != "yavin1") {
        Status("Start a new campaign on Yavin 4 or load an existing party.");
        return;
    }
    settings.slot = Cmd_Argc() >= 7 ? *Cmd_Argv(6) - '0' : 0;
    if (Cmd_Argc() == 8 && (!JAR_CR_Decode(Cmd_Argv(7),&settings.random) ||
            !settings.random.flags || !CampaignRules(settings))) {
        Status("Choose valid randomizer settings for a new hosted campaign.");
        return;
    }
    Q_strncpyz(settings.hostname, "JA:R Co-op Campaign", sizeof(settings.hostname));
    if (settings.load) {
        SaveIndex index = {};
        if (!ReadCampaignIndex(home, settings, settings.slot, index) || map != index.map) {
            Status("That save slot is empty or has changed. Refresh the campaign saves.");
            return;
        }
    }
    StartManager(map, settings);
}
