// Native entity allocation with a reserve for critical engine/game work.
// GPL-2.0-only. Optional callers must handle NULL; world/none are never allocated.
static void G_RecordEntitySlot(int slot, qboolean available) {
    if (slot < MAX_CLIENTS || slot >= ENTITYNUM_MAX_NORMAL) return;
    uint32_t *word = &level.freedEntitySlots[slot / 32];
    const uint32_t bit = 1u << (slot % 32);
    if (available && !(*word & bit)) {
        *word |= bit;
        ++level.freedEntityCount;
    } else if (!available && (*word & bit)) {
        *word &= ~bit;
        --level.freedEntityCount;
    }
}

qboolean G_HasFreeEntitySlots(int needed) {
    // The unissued tail and the released slots below it do not overlap.
    const int available = ENTITYNUM_MAX_NORMAL - level.num_entities + level.freedEntityCount;
    return needed >= 0 && needed <= available ? qtrue : qfalse;
}

static gentity_t *G_AllocateEntity(int limit) {
    const int end = level.num_entities < limit ? level.num_entities : limit;
    int firstCooling = -1;
    if (level.freedEntityCount) {
        for (int base = (MAX_CLIENTS / 32) * 32; base < end; base += 32) {
            uint32_t bits = level.freedEntitySlots[base / 32];
            for (int n = base; bits && n < end; ++n, bits >>= 1) {
                if (!(bits & 1u)) continue;
                gentity_t *e = &g_entities[n];
                if (e->freetime > level.startTime + 2000 && level.time - e->freetime < 1000) {
                    if (firstCooling < 0) firstCooling = n;
                    continue;
                }
                G_InitGentity(e);
                return e;
            }
        }
    }

    // Prefer growing the pool over reusing a recently freed network identity.
    if (level.num_entities < limit) {
        gentity_t *e = &g_entities[level.num_entities++];
        trap->LocateGameData((sharedEntity_t *)level.gentities, level.num_entities, sizeof(gentity_t),
                             &level.clients[0].ps, sizeof(level.clients[0]));
        G_InitGentity(e);
        return e;
    }
    if (firstCooling >= 0) {
        gentity_t *e = &g_entities[firstCooling];
        G_InitGentity(e);
        return e;
    }
    return NULL;
}

gentity_t *G_TrySpawn(void) { return G_AllocateEntity(ENTITYNUM_MAX_NORMAL - JAR_MP_ENTITY_RESERVE); }

gentity_t *G_Spawn(void) {
    gentity_t *e = G_AllocateEntity(ENTITYNUM_MAX_NORMAL);
    if (!e) trap->Error(ERR_DROP, "JA:R: critical entity capacity exhausted (%d slots)", ENTITYNUM_MAX_NORMAL);
    return e;
}
