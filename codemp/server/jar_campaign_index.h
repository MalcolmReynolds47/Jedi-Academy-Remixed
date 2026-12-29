// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "jar_campaign_host.h"
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace jar { namespace host {
namespace {
namespace campaignIndex {

// Use the same generation, metadata and world validation as the worker.
// Only the approved party directory is consulted. No mounted files,
// writes or player records are exposed through the menu.
using fileHandle_t = std::FILE*;
enum Mode { FS_READ, FS_WRITE };
struct LocalFiles {
    const char* home;
    const char* game;
    int FS_Open(const char* name, fileHandle_t* handle, Mode mode) const {
        *handle = nullptr;
        if (mode != FS_READ) return -1;
        char path[PathBytes + MapBytes + 64];
        const int n = std::snprintf(path, sizeof(path), "%s/%s/%s", home, game, name);
        if (n <= 0 || n >= int(sizeof(path))) return -1;
        auto* f = std::fopen(path, "rb");
        if (!f) return -1;
        const long size = std::fseek(f, 0, SEEK_END) ? -1 : std::ftell(f);
        if (size < 0 || size > INT_MAX || std::fseek(f, 0, SEEK_SET)) {
            std::fclose(f);
            return -1;
        }
        *handle = f;
        return int(size);
    }
    int FS_Read(void* data, int len, fileHandle_t f) const {
        return int(std::fread(data, 1, len, f));
    }
    int FS_Write(const void*, int, fileHandle_t) const { return 0; }
    void FS_Close(fileHandle_t f) const { std::fclose(f); }
};

static thread_local const LocalFiles* trap;
#include "../game/g_jar_campaign_save.inc"

} // namespace campaignIndex

bool ReadCampaignIndex(const char* home, const Settings& settings, int slot, SaveIndex& result) {
    using namespace campaignIndex;
    jarCampaignSave_t save = {};
    const LocalFiles files = {home, settings.game};
    campaignIndex::trap = &files;
    const bool loaded = JAR_CS_Read(settings.party, slot, &save, nullptr, 0) != 0;
    campaignIndex::trap = nullptr;
    if (!loaded || (save.worldBytes && !JAR_CS_PartySupported(save.worldVersion))) return false;
    const char* map = JAR_CP_MapName(save.progress.current);
    if (!Mission(map)) return false;
    std::memcpy(result.map, map, std::strlen(map)+1);
    result.completed = JAR_CP_Count(&save.progress);
    result.players = save.players;
    JAR_CS_SlotRules(&save,result.rules);
    return true;
}

} // namespace
}} // namespace jar::host
