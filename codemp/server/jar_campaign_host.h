// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "jar_host.h"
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

enum class CampaignRole { Guest, Organizer, Unverified };

// Never import a guest character while the local controller check is
// inconclusive. A previous occupant's seat is not proof of ownership.
inline JAR_CampaignEntry CampaignEntry(CampaignRole role, int seat, int& owner, Tick now, Tick& until) {
    if (role == CampaignRole::Organizer) owner = seat;
    else if (owner == seat) owner = -1;
    if (role != CampaignRole::Unverified) {
        until = 0;
        return JAR_CampaignEntry::Admit;
    }
    if (!until) until = now + 2000;
    if (now < until) return JAR_CampaignEntry::Retry;
    until = 0;
    return JAR_CampaignEntry::Refuse;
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

// The manager keeps the original launch settings. Only the worker's
// private copy may switch to a verified checkpoint on replacement.
struct CampaignRestore {
    char stamp[26], priorAuto[26];
    bool uncertain;
};

// One writer. Publish the returned bank with a single interlocked store.
// An interrupted copy leaves the previously selected bank intact.
inline long StageCheckpoint(CampaignCheckpoints& saved, const char* text) {
    const long next = saved.active == 1 ? 2 : 1;
    auto& dest = saved.bank[next-1];
    const size_t bytes = text ? std::strlen(text) : 0;
    if (bytes && bytes < sizeof(dest)) std::memcpy(dest,text,bytes+1);
    else dest[0] = 0; // Refuse a partial record instead of replaying New.
    return next;
}

inline bool CampaignStamp(const char* stamp) {
    constexpr auto hex = "0123456789abcdef";
    return std::strlen(stamp) == 25 && std::strspn(stamp,hex) == 16 && stamp[16] == ':' &&
        std::strncmp(stamp,"0000000000000000",16) && std::strspn(stamp+17,hex) == 8;
}

inline bool RestoreCampaign(const CampaignCheckpoints& saved, Settings& settings,
                            char (&map)[MapBytes], CampaignRestore& resume) {
    if (!settings.campaign || !CampaignRules(settings)) return false;
    resume = {};
    if (!saved.active) return settings.load || !std::strcmp(map,"yavin1");
    if (saved.active != 1 && saved.active != 2) return false;
    char data[sizeof(saved.bank[0])];
    std::memcpy(data,saved.bank[saved.active-1],sizeof(data));
    if (!std::memchr(data,0,sizeof(data))) return false;
    // Party, slot, map, generation seal, prior autosave and retry status.
    char* field[6] = {data};
    for (int i=1; i<6; ++i) {
        char* end = std::strchr(field[i-1],' ');
        if (!end) return false;
        *end = 0;
        field[i] = end+1;
    }
    if (!*settings.party || settings.party[PartyBytes-1] || std::strcmp(field[0],settings.party) ||
        !Digit(field[1],9) || !Mission(field[2]) || !CampaignStamp(field[3]) ||
        (std::strcmp(field[4],"-") && std::strcmp(field[4],"none") && !CampaignStamp(field[4])) ||
        !Digit(field[5],1)) return false;

    std::memcpy(map,field[2],std::strlen(field[2])+1);
    std::memcpy(resume.stamp,field[3],sizeof(resume.stamp));
    if (std::strcmp(field[4],"-")) std::memcpy(resume.priorAuto,field[4],std::strlen(field[4])+1);
    resume.uncertain = *field[5] == '1';
    settings.load = true;
    settings.slot = *field[1]-'0';
    settings.random = {}; // the selected journal supplies all applied rules
    return true;
}

struct SaveIndex {
    char map[MapBytes];
    int completed, players;
    char rules[JAR_CR_SLOT_BYTES];
};

}} // namespace jar::host
