// Synthetic planar BSP faces. Use the normal sandbox placement, linking, movement and undo code.
static vec3_t portalTestNormal;
static qboolean portalTestEdge, portalTestOccupied;

static void PortalTestTrace(trace_t *t, const vec3_t start, const vec3_t mins, const vec3_t maxs,
                            const vec3_t end, int pass, int mask, int capsule, int flags, int lod) {
    memset(t, 0, sizeof(*t));
    t->fraction = 1;
    t->entityNum = ENTITYNUM_NONE;
    VectorCopy(end, t->endpos);
    if (mins) {
        assert(maxs && mask == MASK_PLAYERSOLID);
        t->startsolid = portalTestOccupied;
    } else if (!portalTestEdge) {
        t->fraction = .5f;
        t->entityNum = ENTITYNUM_WORLD;
        t->contents = CONTENTS_SOLID;
        VectorCopy(portalTestNormal, t->plane.normal);
        for (int i = 0; i < 3; ++i) t->endpos[i] = .5f * (start[i] + end[i]);
    }
}

static void PortalTestPlace(int owner, qboolean orange, const vec3_t surface, const vec3_t normal, int flags) {
    trace_t hit = {0};
    hit.fraction = .5f;
    hit.entityNum = ENTITYNUM_WORLD;
    hit.contents = CONTENTS_SOLID;
    hit.surfaceFlags = flags;
    VectorCopy(surface, hit.endpos);
    VectorCopy(normal, hit.plane.normal);
    VectorCopy(normal, portalTestNormal);
    PortalGunPlace(&g_entities[owner], orange, &hit);
}

static qboolean PortalTestWalkIntoWall(int player, float height) {
    const vec3_t mins = {-15, -15, -24}, maxs = {15, 15, 32};
    const vec3_t start = {70, 0, height}, before = {320, 40, 0};
    playerState_t *ps = &clients[player].ps;
    VectorSet(ps->origin, 85, 0, height);
    VectorSet(ps->velocity, 0, 40, 0); // Pmove hits the wall and clips the X component.
    VectorClear(ps->viewangles);
    return JAR_MP_PortalGunCrossing(&g_entities[player], start, before, mins, maxs, ps->eFlags & EF_TELEPORT_BIT);
}

static void PortalGunCases(void) {
    const vec3_t wall = {100, 0, 64}, floor = {400, 0, 0}, ceiling = {400, 0, 256};
    const vec3_t left = {-1, 0, 0}, up = {0, 0, 1}, down = {0, 0, -1};
    RigidFixture();
    imports.Trace = PortalTestTrace;
    portalTestOccupied = portalTestEdge = qfalse;
    const int kills = teleportKillBoxes;

    PortalTestPlace(0, qfalse, wall, left, SURF_SKY);
    assert(!portalGunCount && !portalGunSlots[0][0]);
    PortalTestPlace(0, qfalse, wall, left, 0);
    const int blue = portalGunSlots[0][0];
    assert(blue >= MAX_CLIENTS && portalGunCount == 1 && g_entities[blue].s.otherEntityNum == ENTITYNUM_NONE);
    assert(!PortalTestWalkIntoWall(0, 60));
    PortalTestPlace(1, qfalse, wall, left, 0);
    assert(!portalGunSlots[1][0]);
    PortalTestPlace(0, qtrue, floor, up, 0);
    const int orange = portalGunSlots[0][1];
    assert(orange != blue && portalGunCount == 2 && g_entities[blue].s.otherEntityNum == orange);
    assert((g_entities[orange].r.svFlags & SVF_PORTAL) && VectorCompare(g_entities[orange].s.origin2, g_entities[blue].r.currentOrigin));
    static jarWorld_t saved;
    assert(WorldCapture(&saved) && !saved.copy.count);

    portalTestOccupied = qtrue;
    assert(!PortalTestWalkIntoWall(0, 60));
    assert(clients[0].ps.origin[0] == 85 && !clients[0].ps.eFlags);
    portalTestOccupied = qfalse;
    assert(!PortalTestWalkIntoWall(0, 100));
    playerTools.integer = 0;
    assert(!PortalTestWalkIntoWall(1, 60));
    assert(PortalTestWalkIntoWall(0, 60));
    playerState_t *ps = &clients[0].ps;
    assert(fabsf(ps->origin[0] - 400) < .01f && fabsf(ps->origin[2] - 26) < .01f);
    assert(fabsf(ps->velocity[2] - 320) < .01f && fabsf(VectorLength(ps->velocity) - hypotf(320, 40)) < .01f);
    vec3_t facing;
    AngleVectors(ps->viewangles, facing, NULL, NULL);
    assert(facing[2] > .9999f && ps->groundEntityNum == ENTITYNUM_NONE && (ps->eFlags & EF_TELEPORT_BIT));

    portalTestEdge = qtrue;
    PortalTestPlace(0, qtrue, ceiling, down, 0);
    assert(g_entities[orange].r.currentOrigin[2] < 2); // The last good shot survives a rejected replacement.
    portalTestEdge = qfalse;
    PortalTestPlace(0, qtrue, ceiling, down, 0);
    assert(portalGunSlots[0][1] == orange && portalGunCount == 2);
    playerTools.integer = 1;
    assert(PortalTestWalkIntoWall(1, 60));
    ps = &clients[1].ps;
    assert(fabsf(ps->origin[2] - 222) < .01f && fabsf(ps->velocity[2] + 320) < .01f);
    AngleVectors(ps->viewangles, facing, NULL, NULL);
    assert(facing[2] < -.9999f && teleportKillBoxes == kills);

    Undo(&g_entities[0], qfalse);
    assert(!g_entities[orange].inuse && portalGunCount == 1 && !portalGunSlots[0][1]);
    assert(g_entities[blue].s.otherEntityNum == ENTITYNUM_NONE && !(g_entities[blue].r.svFlags & SVF_PORTAL));
    assert(!PortalTestWalkIntoWall(0, 60));
    Undo(&g_entities[0], qfalse);
    assert(!portalGunCount && !portalGunSlots[0][0]);
    imports.Trace = RigidTrace;
    puts("MP Portal Gun: wall, floor, ceiling, occupancy, ownership, momentum, camera, saves and undo passed.");
}
