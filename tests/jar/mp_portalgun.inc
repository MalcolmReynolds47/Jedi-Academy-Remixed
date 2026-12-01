// Synthetic planar BSP faces. Use the normal sandbox placement, linking, movement and undo code.
static vec3_t portalTestNormal;
static qboolean portalTestEdge, portalTestOccupied, portalTestBlockOffCenter;
static const vec3_t portalTestMins = {-15, -15, -24}, portalTestMaxs = {15, 15, 32};

static void PortalTestTrace(trace_t *t, const vec3_t start, const vec3_t mins, const vec3_t maxs,
                            const vec3_t end, int pass, int mask, int capsule, int flags, int lod) {
    memset(t, 0, sizeof(*t));
    t->fraction = 1;
    t->entityNum = ENTITYNUM_NONE;
    VectorCopy(end, t->endpos);
    if (mins) {
        assert(maxs && mask == MASK_PLAYERSOLID);
        t->startsolid = portalTestOccupied || (portalTestBlockOffCenter && fabsf(end[1]) > 5);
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
    const vec3_t start = {70, 0, height}, before = {320, 40, 0};
    playerState_t *ps = &clients[player].ps;
    VectorSet(ps->origin, 85, 0, height);
    VectorSet(ps->velocity, 0, 40, 0); // Pmove hits the wall and clips the X component.
    VectorClear(ps->viewangles);
    return JAR_MP_PortalGunCrossing(&g_entities[player], start, before, portalTestMins, portalTestMaxs,
                                    ps->eFlags & EF_TELEPORT_BIT, NULL);
}

// Pmove's box trace reports the actor origin at contact, not the surface point.
static trace_t PortalTestBoxHit(const vec3_t origin, const vec3_t normal) {
    trace_t hit = {0};
    hit.fraction = .5f;
    hit.entityNum = ENTITYNUM_WORLD;
    hit.contents = CONTENTS_SOLID;
    VectorCopy(origin, hit.endpos);
    VectorCopy(normal, hit.plane.normal);
    for (int i = 0; i < 3; ++i)
        hit.plane.dist += normal[i] * (origin[i] + (normal[i] > 0 ? portalTestMins[i] : portalTestMaxs[i]));
    return hit;
}

static jarPortalImpact_t PortalTestContact(int player, const trace_t *hit, const vec3_t velocity, const vec3_t maxs) {
    jarPortalImpact_t contact = {0};
    pmove_t move = {0};
    JAR_MP_PreparePortalGunMove(&g_entities[player], &move);
    if (move.portalAtImpact) contact.endpoint = move.portalAtImpact(player, hit, portalTestMins, maxs);
    VectorCopy(hit->endpos, contact.origin);
    VectorCopy(portalTestMins, contact.mins);
    VectorCopy(maxs, contact.maxs);
    VectorCopy(velocity, contact.velocity);
    return contact;
}

static qboolean PortalTestApplyContact(int player, const vec3_t start, const vec3_t before,
                                       const vec3_t end, const vec3_t clipped, const jarPortalImpact_t *contact) {
    playerState_t *ps = &clients[player].ps;
    VectorCopy(end, ps->origin);
    VectorCopy(clipped, ps->velocity);
    const int teleportBit = ps->eFlags & EF_TELEPORT_BIT;
    if (JAR_MP_PortalGunCrossing(&g_entities[player], start, before, portalTestMins, portalTestMaxs,
                                 teleportBit, contact)) {
        assert((ps->eFlags & EF_TELEPORT_BIT) != teleportBit);
        return qtrue;
    }
    assert(VectorCompare(end, ps->origin) && VectorCompare(clipped, ps->velocity));
    assert((ps->eFlags & EF_TELEPORT_BIT) == teleportBit);
    return qfalse;
}

static void PortalGunContactCases(void) {
    const vec3_t wall = {100, 0, 64}, floor = {400, 0, 0}, ceiling = {400, 0, 256};
    const vec3_t left = {-1, 0, 0}, up = {0, 0, 1}, down = {0, 0, -1};
    RigidFixture();
    imports.Trace = PortalTestTrace;
    portalTestOccupied = portalTestEdge = qfalse;
    PortalTestPlace(0, qfalse, wall, left, 0);
    PortalTestPlace(0, qtrue, floor, up, 0);
    const int blue = portalGunSlots[0][0], orange = portalGunSlots[0][1];
    const vec3_t wallStart = {84.5f, 0, 60}, wallTouch = {85, 0, 60};
    const vec3_t wallEnd = {84.999f, 0, 60}, wallClipped = {-.0625f, 20, 0};
    trace_t hit = PortalTestBoxHit(wallTouch, left);
    const vec3_t wallImpact = {62.5f, 20, 0};
    jarPortalImpact_t contact = PortalTestContact(0, &hit, wallImpact, portalTestMaxs);
    assert(contact.endpoint == blue);
    clients[0].noclip = qtrue;
    assert(!PortalTestContact(0, &hit, wallImpact, portalTestMaxs).endpoint);
    clients[0].noclip = qfalse;
    // The same contact speed can follow acceleration from rest or braking
    // during the command. The exit must use the actual incoming normal.
    const vec3_t wallBefore[] = {{0, 20, 0}, {140, 20, 0}};
    for (int i = 0; i < 2; ++i) {
        assert(PortalTestApplyContact(0, wallStart, wallBefore[i], wallEnd, wallClipped, &contact));
        const float *out = clients[0].ps.velocity;
        assert(fabsf(out[2] - 62.5f) < .01f && fabsf(hypotf(out[0], out[1]) - 20.f) < .01f);
    }
    hit.entityNum = 1;
    assert(!PortalTestContact(0, &hit, wallImpact, portalTestMaxs).endpoint);
    hit = PortalTestBoxHit(wallTouch, up);
    assert(!PortalTestContact(0, &hit, wallImpact, portalTestMaxs).endpoint);
    contact.endpoint = orange; // An unrelated endpoint must not supply this wall's speed.
    assert(PortalTestApplyContact(0, wallStart, wallBefore[1], wallEnd, wallClipped, &contact));
    assert(fabsf(clients[0].ps.velocity[2] - 140.f) < .01f);

    // The aperture is one unit in front of the BSP. This unimpeded command
    // crosses it at X=84 and stops short of the physical wall contact at X=85.
    const vec3_t beforeFace = {83.5f, 0, 60}, pastFace = {84.25f, 0, 60};
    assert(PortalTestApplyContact(0, beforeFace, wallBefore[1], pastFace, wallImpact, NULL));
    assert(fabsf(clients[0].ps.velocity[2] - 62.5f) < .01f);

    // The actual hit would exit into a solid at |Y|=10. The straight line
    // between frame endpoints suggests a different, clear exit at Y=0.
    const vec3_t offsetTouch = {85, 10, 60};
    hit = PortalTestBoxHit(offsetTouch, left);
    contact = PortalTestContact(0, &hit, wallImpact, portalTestMaxs);
    assert(contact.endpoint == blue);
    portalTestBlockOffCenter = qtrue;
    assert(!PortalTestApplyContact(0, wallStart, wallBefore[1], wallEnd, wallClipped, &contact));
    assert(PortalTestApplyContact(0, wallStart, wallBefore[1], wallEnd, wallClipped, NULL));
    portalTestBlockOffCenter = qfalse;

    // The final pose returned by a step retry is below the ceiling. Only the
    // intermediate contact can supply the crossing point and incoming speed.
    VectorClear(clients[0].ps.viewangles);
    PortalTestPlace(0, qtrue, ceiling, down, 0);
    level.time += 200;
    const vec3_t ceilingStart = {408, 9, 205}, ceilingTouch = {408, 9, 224};
    const vec3_t backedAway = {403, 2, 219}, ceilingBefore = {0, 0, 220};
    const vec3_t ceilingImpact = {0, 0, 192}, ceilingClipped = {0, 0, -20};
    hit = PortalTestBoxHit(ceilingTouch, down);
    playerTools.integer = 1;
    contact = PortalTestContact(1, &hit, ceilingImpact, portalTestMaxs);
    assert(contact.endpoint == orange);
    assert(!PortalTestApplyContact(1, ceilingStart, ceilingBefore, backedAway, ceilingClipped, NULL));
    playerTools.integer = 0;
    assert(!PortalTestContact(1, &hit, ceilingImpact, portalTestMaxs).endpoint);
    assert(!PortalTestApplyContact(1, ceilingStart, ceilingBefore, backedAway, ceilingClipped, &contact));
    playerTools.integer = 1;
    portalTestOccupied = qtrue;
    assert(!PortalTestApplyContact(1, ceilingStart, ceilingBefore, backedAway, ceilingClipped, &contact));
    portalTestOccupied = qfalse;
    assert(PortalTestApplyContact(1, ceilingStart, ceilingBefore, backedAway, ceilingClipped, &contact));
    const playerState_t *ps = &clients[1].ps;
    assert(fabsf(ps->origin[0] - 83) < .01f && fabsf(ps->origin[1] - 9) < .01f && fabsf(ps->origin[2] - 68) < .01f);
    assert(fabsf(ps->velocity[0] + 192) < .01f);

    // At Y=18 the hull clips the entry frame. At X=430 it fits the ceiling
    // aperture but its taller vertical extent cannot fit the wall exit.
    const vec3_t offCenter[] = {{400, 18, 224}, {430, 0, 224}};
    for (int i = 0; i < 2; ++i) {
        hit = PortalTestBoxHit(offCenter[i], down);
        contact = PortalTestContact(1, &hit, ceilingImpact, portalTestMaxs);
        assert(!contact.endpoint);
        assert(!PortalTestApplyContact(1, ceilingStart, ceilingBefore, backedAway, ceilingClipped, &contact));
    }

    // A crouched body at X=430 fits both openings at impact. Standing before
    // the command completes requires checking the larger exit hull again.
    const vec3_t crouchMaxs = {15, 15, 16}, crouchTouch = {430, 0, 240};
    hit = PortalTestBoxHit(crouchTouch, down);
    hit.plane.dist = -ceiling[2];
    contact = PortalTestContact(1, &hit, ceilingImpact, crouchMaxs);
    assert(contact.endpoint == orange);
    const vec3_t standStart = {412, 0, 220}, standEnd = {416, 0, 224};
    assert(!PortalTestApplyContact(1, standStart, ceilingBefore, standEnd, ceilingClipped, &contact));
    assert(PortalTestApplyContact(1, standStart, ceilingBefore, standEnd, ceilingClipped, NULL));

    // Replacing a portal can preserve its entity number. A contact from its
    // old face must not teleport an actor from empty space.
    hit = PortalTestBoxHit(ceilingTouch, down);
    contact = PortalTestContact(1, &hit, ceilingImpact, portalTestMaxs);
    assert(contact.endpoint == orange);
    PortalTestPlace(0, qtrue, floor, up, 0);
    assert(portalGunSlots[0][1] == orange);
    assert(!PortalTestApplyContact(1, ceilingStart, ceilingBefore, backedAway, ceilingClipped, &contact));
    imports.Trace = RigidTrace;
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
    PortalGunContactCases();
    puts("MP Portal Gun: wall, floor, ceiling, occupancy, ownership, momentum, camera, saves and undo passed.");
}
