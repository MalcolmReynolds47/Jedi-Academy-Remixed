// SPDX-License-Identifier: GPL-2.0-only
// Volatile metadata for one verified sleep journal. Local to a running
// manager, never written to the journal or sent over the network.
#pragma once
#include "jar_capacity.h"

enum { JAR_SLEEP_BUILDERS = 8*32, JAR_SLEEP_EDITOR_BYTES = 512 };

typedef struct {
    unsigned generation, checksum, digest;
    int nodes, links;
} jarSleepJournal_t;

typedef struct {
    int builder, mountBuilder;
    unsigned creation, mountOrder;
} jarSleepClaim_t;

typedef struct {
    jarSleepJournal_t journal;
    int builders[JAR_SLEEP_BUILDERS];
    // Opaque, pointer-free per-builder records private to the game module.
    unsigned char editor[JAR_SLEEP_BUILDERS][JAR_SLEEP_EDITOR_BYTES];
    jarSleepClaim_t nodes[JAR_MP_ENTITY_SLOTS], links[JAR_MP_ATTACHMENT_LIMIT];
} jarSleepState_t;

static inline int JAR_SameSleepJournal(const jarSleepJournal_t* a, const jarSleepJournal_t* b) {
    return a->generation && a->generation == b->generation &&
        a->checksum == b->checksum && a->digest == b->digest &&
        a->nodes == b->nodes && a->links == b->links;
}
