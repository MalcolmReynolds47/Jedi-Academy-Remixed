// A real Toolgun target, sandbox owner/undo, broadphase query and save journal.
static void GelTestShot(int owner, qboolean speed, const vec3_t point, const vec3_t normal, int flags) {
    trace_t hit = {0};
    hit.fraction = .5f;
    hit.entityNum = ENTITYNUM_WORLD;
    hit.contents = CONTENTS_SOLID;
    hit.surfaceFlags = flags;
    hit.plane.dist = DotProduct(point, normal);
    VectorMA(point, .125f, normal, hit.endpos);
    VectorCopy(normal, hit.plane.normal);
    VectorCopy(normal, portalTestNormal);
    ToolTarget(&g_entities[owner], speed, &hit);
}

// Check the original mesh projection independently of the contact sampler.
static void GelEdgeSamples(const entityState_t *state) {
    vec3_t perpendicular, tangent, across;
    PerpendicularVector(perpendicular, state->origin2);
    RotatePointAroundVector(tangent, state->origin2, perpendicular, (float)(state->time % 360));
    CrossProduct(tangent, state->origin2, across);
    // Transparent notch, neighboring painted rim, and a covered texel corner beyond radius 96.
    const float pixels[][2] = {{164.5f,239.5f}, {112.5f,13.5f}, {82.125f,247.875f}};
    for (int i = 0; i < 3; ++i) {
        vec3_t contact;
        VectorMA(state->pos.trBase, (pixels[i][0] - 128) * .75f, tangent, contact);
        VectorMA(contact, (pixels[i][1] - 128) * .75f, across, contact);
        assert(JAR_MP_GelAt(0, contact, state->origin2) == (i ? state->bolt2 : 0));
    }
}


static void GelCases(void) {
    RigidFixture();
    imports.Trace = PortalTestTrace;
    portalTestEdge = portalTestOccupied = qfalse;
    const vec3_t up = {0, 0, 1}, floor = {256, 120, 64}, offset = {304, 120, 64};
    const vec3_t left = {-1, 0, 0}, wall = {500, 0, 200};
    players[0].tool = players[1].tool = JAR_MP_GEL_MODE;

    GelTestShot(0, qfalse, floor, up, SURF_NODRAW);
    assert(!gelCount && !gelSerial);
    // The brush ends at the aim point; all neighboring sample rays see empty
    // space. A valid central hit must let this narrow ledge receive partial paint.
    portalTestEdge = qtrue;
    GelTestShot(0, qfalse, floor, up, 0);
    portalTestEdge = qfalse;
    const int blue = Last(0);
    entityState_t *state = &g_entities[blue].s;
    assert(blue >= MAX_CLIENTS && JAR_MP_GelPatch(state) == JAR_MP_GEL_BOUNCE);
    assert(gelCount == 1 && VectorCompare(state->pos.trBase, floor) && VectorCompare(state->origin2, up));
    assert(state->time2 == level.time && state->time == 1 && state->otherEntityNum == 0);
    assert(JAR_MP_GelAt(31, floor, up) == JAR_MP_GEL_BOUNCE);
    GelEdgeSamples(state);
    assert(!JAR_MP_GelAt(1, (float[3]){256, 120, 66}, up));
    assert(!JAR_MP_GelAt(1, (float[3]){256, 217, 64}, up));
    assert(!JAR_MP_GelAt(1, floor, left));
    assert(!JAR_MP_GelAt(1, floor, (float[3]){0, 0, -1}));
    GelTestShot(1, qtrue, offset, up, 0);
    const int orange = Last(1);
    assert(gelCount == 2 && g_entities[orange].s.time > state->time && g_entities[orange].s.time2 == state->time2);
    assert(JAR_MP_GelAt(0, floor, up) == JAR_MP_GEL_SPEED);
    assert(JAR_MP_GelAt(1, (float[3]){180, 120, 64}, up) == JAR_MP_GEL_BOUNCE);
    // Permissions apply to the visible topmost layer at the contact.
    Command(0, "jar_allowTools", "0");
    assert(!JAR_MP_GelAt(0, floor, up));
    assert(JAR_MP_GelAt(0, (float[3]){180, 120, 64}, up) == JAR_MP_GEL_BOUNCE);
    Command(0, "jar_allowTools", "1");
    assert(JAR_MP_GelAt(0, floor, up) == JAR_MP_GEL_SPEED);
    playerTools.integer = 0;
    GelRefreshPermissions();
    assert(!JAR_MP_GelAt(0, floor, up) && JAR_MP_GelAt(1, floor, up) == JAR_MP_GEL_SPEED);
    Undo(&g_entities[1], qfalse);
    assert(gelCount == 1 && JAR_MP_GelAt(0, floor, up) == JAR_MP_GEL_BOUNCE);
    assert(!JAR_MP_GelAt(1, floor, up));
    GelTestShot(0, qtrue, wall, left, 0);
    assert(JAR_MP_GelAt(0, wall, left) == JAR_MP_GEL_SPEED && !JAR_MP_GelAt(0, wall, up));
    GelEdgeSamples(&g_entities[Last(0)].s);

    static jarWorld_t saved;
    assert(WorldCapture(&saved) && !saved.copy.count);
    cleanupDisconnect.integer = 0;
    JAR_MP_Disconnect(0);
    assert(gelCount == 2 && state->otherEntityNum == ENTITYNUM_WORLD && !JAR_MP_GelAt(0, floor, up));
    playerTools.integer = 1;
    GelRefreshPermissions();
    assert(JAR_MP_GelAt(1, floor, up) == JAR_MP_GEL_BOUNCE);
    assert(WorldClear() && !gelCount && !JAR_MP_GelAt(1, floor, up));
    imports.Trace = RigidTrace;
    puts("MP gel: placement, painted contour, overpaint, client consent, undo, retention and world journal passed.");
}
