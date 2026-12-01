static int gelProjections, gelDraws, gelDroplets;
static int gelDrawColors[8];

static int GelClipCapture(int count, const vec3_t *corners, const vec3_t projection,
                          int capacity, vec3_t output, int fragments, markFragment_t *pieces) {
    assert(JAR_MP_DecodeGelMark(count, &capacity) && capacity >= 8 && fragments >= 2 && projection[2] < 0);
    vec3_t edge0, edge1, face;
    VectorSubtract(corners[1], corners[0], edge0);
    VectorSubtract(corners[2], corners[1], edge1);
    CrossProduct(edge0, edge1, face);
    assert(DotProduct(face, projection) > 0);
    ++gelProjections;
    for (int i = 0; i < 4; ++i) {
        VectorCopy(corners[i], output + 3*i);
        VectorCopy(corners[i], output + 3*(i+4));
        output[3*(i+4)+2] += 4.f; // A nearby parallel face must not also get painted.
    }
    pieces[0].firstPoint = 0;
    pieces[1].firstPoint = 4;
    pieces[0].numPoints = pieces[1].numPoints = 4;
    return 2;
}

static void GelPolyCapture(qhandle_t shader, int count, const polyVert_t *v, int polys) {
    assert(shader && count == 4 && polys == 1 && gelDraws < 8);
    for (int i = 0; i < count; ++i)
        assert(v[i].xyz[2] == 0 && v[i].st[0] >= -.001f && v[i].st[0] <= 1.001f);
    gelDrawColors[gelDraws++] = v[0].modulate[0] > v[0].modulate[2] ? JAR_MP_GEL_SPEED : JAR_MP_GEL_BOUNCE;
}

static void GelDropCapture(const refEntity_t *drop) {
    assert(drop->reType == RT_SPRITE && drop->radius > 0 && drop->origin[2] > 0 && drop->shaderRGBA[3]);
    ++gelDroplets;
}

static void GelDrawCases(void) {
    static snapshot_t paint;
    snapshot_t *previous = cg.snap;
    const int oldTime = cg.time;
    cgameImport_t oldImports = imports;
    imports.R_MarkFragments = GelClipCapture;
    imports.R_AddPolysToScene = GelPolyCapture;
    imports.R_AddRefEntityToScene = GelDropCapture;
    imports.R_RegisterShader = Shader;
    cg.snap = &paint;
    cg.time = paint.serverTime = 1500;
    paint.numEntities = 2;
    for (int i = 0; i < 2; ++i) {
        entityState_t *patch = &paint.entities[i];
        patch->number = MAX_CLIENTS+128*i;
        patch->eType = ET_GENERAL;
        patch->generic1 = 250;
        patch->pos.trType = TR_STATIONARY;
        patch->bolt2 = i ? JAR_MP_GEL_BOUNCE : JAR_MP_GEL_SPEED;
        patch->time = 10-i;
        patch->time2 = i ? 100 : 1420;
        VectorSet(patch->origin2, 0, 0, 1);
    }
    GelReset();
    CG_JAR_GelFrame();
    assert(gelProjections == 2 && gelDraws == 2 && gelDroplets == 7);
    assert(gelDrawColors[0] == JAR_MP_GEL_BOUNCE && gelDrawColors[1] == JAR_MP_GEL_SPEED);
    cg.time += 300;
    CG_JAR_GelFrame();
    assert(gelProjections == 2 && gelDraws == 4 && gelDroplets == 7);
    paint.entities[0] = paint.entities[1];
    ++paint.serverTime;
    paint.numEntities = 1;
    CG_JAR_GelFrame();
    assert(gelProjections == 2 && gelDraws == 5 && gelDrawColors[4] == JAR_MP_GEL_BOUNCE);
    assert(!gelMeshes[MAX_CLIENTS].pieces && gelMeshes[MAX_CLIENTS+128].pieces);
    GelReset();
    assert(!gelMeshes[MAX_CLIENTS+128].pieces);
    cg.snap = previous;
    cg.time = oldTime;
    imports = oldImports;
}
