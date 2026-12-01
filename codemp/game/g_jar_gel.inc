// Stationary, map-session paint. Underlying layers survive repainting and undo.
// GPL-2.0-only.
static unsigned GelGuestMask(void) {
    unsigned mask = 0;
    if (sandbox.integer && playerTools.integer) {
        for (int c = 0; c < MAX_CLIENTS; ++c)
            if (!players[c].noTools && level.time >= players[c].noGrabUntil) mask |= 1u << c;
    }
    return mask;
}

static void GelPublishPermissions(gentity_t *patch, unsigned mask) {
    const int owner = objects[patch->s.number].owner - 1;
    patch->s.otherEntityNum = owner >= 0 && owner < MAX_CLIENTS ? owner : ENTITYNUM_WORLD;
    if (sandbox.integer && patch->s.otherEntityNum != ENTITYNUM_WORLD) mask |= 1u << owner;
    patch->s.trickedentindex = mask & 0xffffu;
    patch->s.trickedentindex2 = mask >> 16;
}

static void GelRefreshPermissions(void) {
    if (!gelCount) return;
    const unsigned mask = GelGuestMask();
    for (int n = MAX_CLIENTS; n < level.num_entities; ++n) {
        gentity_t *patch = &g_entities[n];
        if (patch->inuse && JAR_MP_GelPatch(&patch->s)) GelPublishPermissions(patch, mask);
    }
}

static void GelPlace(gentity_t *player, qboolean speed, const trace_t *hit) {
    if (!PaintableWorldFace(hit)) { Tell(player, "Aim the Gel Painter at a solid map surface."); return; }
    vec3_t normal, center;
    VectorCopy(hit->plane.normal, normal);
    const float length = VectorNormalize(normal);
    // The collision trace stops a fraction short of its BSP face.
    VectorMA(hit->endpos, hit->plane.dist / length - DotProduct(hit->endpos, normal), normal, center);
    // At edges the renderer clips paint to the BSP. Pmove queries only actual
    // collision contacts, so unsupported parts of this coating cannot propel anyone.
    if (!Room() || gelSerial == INT_MAX) { Tell(player, "No space available for another gel patch."); return; }
    gentity_t *patch = G_TrySpawn();
    if (!patch) { Tell(player, "No space available for another gel patch."); return; }
    Track(patch, player->s.number, -1);
    patch->classname = "jar_gel_patch";
    patch->s.eType = ET_GENERAL;
    patch->s.generic1 = 250;
    patch->s.bolt2 = speed ? JAR_MP_GEL_SPEED : JAR_MP_GEL_BOUNCE;
    patch->s.time = ++gelSerial;
    patch->s.time2 = level.time;
    G_SetOrigin(patch, center);
    VectorCopy(normal, patch->s.origin2);
    patch->r.contents = 0;
    const float radius = JAR_MP_GEL_RADIUS * sqrtf(JAR_MP_GEL_OUTER_SQUARED);
    for (int i = 0; i < 3; ++i) {
        // Axis-aligned support of a disc in the paint plane, plus contact slop.
        patch->r.maxs[i] = radius * sqrtf(fmaxf(0, 1 - normal[i] * normal[i])) + 1;
        patch->r.mins[i] = -patch->r.maxs[i];
    }
    GelPublishPermissions(patch, GelGuestMask());
    trap->LinkEntity((sharedEntity_t *)patch);
    ++gelCount;
    spawnStatsDirty = qtrue;
}

int JAR_MP_GelAt(int clientNum, const vec3_t contact, const vec3_t normal) {
    if (!gelCount || !sandbox.integer || clientNum < 0 || clientNum >= MAX_CLIENTS) return 0;
    int found[MAX_GENTITIES];
    const entityState_t *best = NULL;
    const int count = trap->EntitiesInBox(contact, contact, found, MAX_GENTITIES);
    for (int i = 0; i < count; ++i) {
        const entityState_t *patch = &g_entities[found[i]].s;
        if (JAR_MP_GelNewer(patch, best) && JAR_MP_GelCovers(patch, contact, normal)) best = patch;
    }
    return JAR_MP_GelAllows(best, clientNum) ? best->bolt2 : 0;
}
