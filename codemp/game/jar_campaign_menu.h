// SPDX-License-Identifier: GPL-2.0-only
#ifndef JAR_CAMPAIGN_MENU_H
#define JAR_CAMPAIGN_MENU_H

#include "jar_campaign_progression.h"
#include <limits.h>
#include <stdio.h>

// One short, numeric, per-client row. No server-provided paths, free text or
// console strings. Assign a new positive serial to each decision. A pending
// direct transition retains the *pre-exit* state until the host accepts.
typedef struct {
    jarCampaignProgress_t progress;
    int serial;
    int host;       // UI hint only. The server must derive authority itself.
    int pending;    // -1 for ordinary play, a selection or credits.
} jarCampaignMenu_t;

enum { JAR_CM_ROW_BYTES = 96 };

// Briefing maps and the opening sequence never use a randomized view,
// even between movies. Eligible maps still defer to per-frame camera guards.
static inline int JAR_CM_ViewMap(int map) {
    return JAR_CP_Map(map) && !(map >= JAR_CP_ACADEMY1 && map <= JAR_CP_ACADEMY6) &&
           map != JAR_CP_T1_INTER && map != JAR_CP_YAVIN1;
}

// Optional final word on jar_mission. Only direct travel masks player input.
enum { JAR_CM_DEPARTING = 1, JAR_CM_RETRY_PAUSED, JAR_CM_RETRY_WAITING };

// File operations require the organizer even when a guest leads the story.
// The two final states are exclusive of ordinary in-mission actions.
enum { JAR_CM_GEAR = 2, JAR_CM_SUBSTITUTE = 4, JAR_CM_RETRY_FINAL = 32,
       JAR_CM_WAIT_FINAL = JAR_CM_RETRY_FINAL | JAR_CM_SUBSTITUTE };

// Four bits per visible seat. Names come from the existing player records.
enum {
    JAR_CM_PRESENT = 1, JAR_CM_LEAD = 2, JAR_CM_OWNER = 4, JAR_CM_DOWN = 8,
    JAR_CM_SEATS = 4, JAR_CM_ROSTER_MAX = 65535
};

static inline int JAR_CM_Valid(const jarCampaignMenu_t *m) {
    jarCampaignProgress_t after;
    if (!m || m->serial <= 0 || (m->host != 0 && m->host != 1) || !JAR_CP_Validate(&m->progress)) return 0;
    if (m->pending == JAR_CP_INVALID) return 1;
    after = m->progress;
    return JAR_CP_Map(m->pending) && JAR_CP_Complete(&after) && !after.selecting &&
           !after.ending && after.current == m->pending;
}

// The previous map is still running while the party reads the results or
// equips for departure. Loading a saved result need not open a new scene.
static inline int JAR_CM_BetweenMissions(const jarCampaignProgress_t *p, int pending, int actions) {
    return p->selecting || p->ending || pending >= 0 || (actions & JAR_CM_GEAR);
}

static inline int JAR_CM_Choosing(const jarCampaignMenu_t *m) {
    return m && JAR_CM_BetweenMissions(&m->progress, m->pending, 0);
}

static inline int JAR_CM_CanChoose(const jarCampaignMenu_t *m, int serial, int id) {
    if (!JAR_CM_Valid(m) || !m->host || m->serial != serial || m->progress.ending) return 0;
    if (m->pending >= 0) return m->pending == id;
    return JAR_CP_Available(&m->progress, id);
}

static inline int JAR_CM_Format(char *out, int size, const jarCampaignMenu_t *m) {
    int count;
    const jarCampaignProgress_t *p;
    if (!out || size <= 0) return 0;
    out[0] = 0;
    if (!JAR_CM_Valid(m)) return 0;
    p = &m->progress;
    count = snprintf(out, size, "%d %d %u %u %d %d %d %d %d %d",
                     m->serial, p->current, (unsigned)(uint32_t)p->completed, (unsigned)(p->completed >> 32),
                     p->tier, p->side, p->ending, p->selecting, m->host, m->pending);
    if (count < 0 || count >= size) {
        out[0] = 0;
        return 0;
    }
    return 1;
}

static inline int JAR_CM_Parse(const char *text, jarCampaignMenu_t *out) {
    uint32_t v[10];
    jarCampaignMenu_t m;
    int i;
    if (!text || !out) return 0;
    for (i = 0; i < 10; ++i) {
        uint32_t value = 0;
        if (i == 9 && text[0] == '-' && text[1] == '1' && !text[2]) {
            v[9] = UINT32_MAX;
            break;
        }
        if (*text < '0' || *text > '9' || (*text == '0' && text[1] >= '0' && text[1] <= '9')) return 0;
        while (*text >= '0' && *text <= '9') {
            const uint32_t digit = (uint32_t)(*text++ - '0');
            if (value > (UINT32_MAX-digit)/10u) return 0;
            value = 10u * value + digit;
        }
        if (i != 2 && value > INT_MAX) return 0;
        v[i] = value;
        if (i == 9) {
            if (*text) return 0;
        } else if (*text++ != ' ') return 0;
    }
    m.serial = (int)v[0];
    m.progress.current = (int)v[1];
    m.progress.completed = v[2] | ((uint64_t)v[3] << 32);
    m.progress.tier = (int)v[4];
    m.progress.side = (int)v[5];
    m.progress.ending = (int)v[6];
    m.progress.selecting = (int)v[7];
    m.host = (int)v[8];
    m.pending = v[9] == UINT32_MAX ? JAR_CP_INVALID : (int)v[9];
    if (!JAR_CM_Valid(&m)) return 0;
    *out = m;
    return 1;
}

#endif
