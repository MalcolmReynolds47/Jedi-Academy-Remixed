// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "jar_host_state.h"
#include <cstdio>
#include <cstring>

namespace jar { namespace host {

constexpr int PartyBytes = 17;

// Only a new hosted party can supply a seed. A load always uses its journal.
inline bool CampaignRules(const Settings& settings) {
    return JAR_CR_Valid(&settings.random) && (!settings.random.flags ||
        (settings.campaign && !settings.load && settings.capacity > 1 && !settings.slot));
}

enum class CampaignSeat { Open, Departing, Full };

// A disconnect removes the player from the roster immediately. Their
// network slot stays occupied until final packet delivery completes.
inline CampaignSeat CampaignAdmission(const Worker& world) {
    if (world.population >= world.capacity) return CampaignSeat::Full;
    return world.occupants >= world.capacity ? CampaignSeat::Departing : CampaignSeat::Open;
}

// Keep in sync with docs/JAR-campaign-audit.csv. Campaign map commands
// never accept paths, arbitrary custom BSPs or script-provided arguments.
inline bool Mission(const char* token) {
    static const char* const names[] = {
        "academy1", "academy2", "academy3", "academy4", "academy5", "academy6",
        "hoth2", "hoth3", "kor1", "kor2",
        "t1_danger", "t1_fatal", "t1_inter", "t1_rail", "t1_sour", "t1_surprise",
        "t2_dpred", "t2_rancor", "t2_rogue", "t2_trip", "t2_wedge",
        "t3_bounty", "t3_byss", "t3_hevil", "t3_rift", "t3_stamp",
        "taspir1", "taspir2", "vjun1", "vjun2", "vjun3", "yavin1", "yavin1b", "yavin2"
    };
    static_assert(sizeof(names) / sizeof(*names) == 34, "Retail campaign mission count");
    if (!token) return false;
    for (const char* name : names)
        if (!std::strcmp(token, name)) return true;
    return false;
}

inline bool Party(const char* token, char (&normalized)[PartyBytes]) {
    if (!token || !*token) return false;
    size_t n = 0;
    for (; token[n]; ++n) {
        if (n >= sizeof(normalized)-1) return false;
        char c = token[n];
        if ('A' <= c && c <= 'Z') c += 'a' - 'A';
        if ((c < 'a' || c > 'z') && (c < '0' || c > '9') && c != '-' && c != '_') return false;
        normalized[n] = c;
    }
    normalized[n] = 0;
    return true;
}

inline bool Digit(const char* text, int limit) {
    return text && *text >= '0' && *text <= '0' + limit && !text[1];
}

inline bool CampaignHome(const char* base, const char* party, char (&home)[PathBytes]) {
    char normalized[PartyBytes];
    if (!base || !*base || !Party(party, normalized)) return false;
    const int length = std::snprintf(home, sizeof(home), "%s/campaign/party-%s", base, normalized);
    // Leave room for the mod directory, save names, and revision suffixes.
    return length > 0 && length + 90 < int(sizeof(home));
}

struct SaveIndex {
    char map[MapBytes];
    int completed, players;
    jarCampaignRandom_t random;
};

}} // namespace jar::host
