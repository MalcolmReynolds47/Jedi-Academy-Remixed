// Surface paint uses persistent entity snapshots. Clip its mesh once per pose
// with the native mark projector so the texture ends at ledges and doorways.
#include "../qcommon/jar_mp_gel_mark.h"
enum { GEL_MESH_POINTS = JAR_MP_GEL_MARK_POINTS, GEL_MESH_FRAGMENTS = 128 };

typedef struct {
    qboolean valid;
    int lastSeen, order, kind, fragments;
    vec3_t center, normal;
    markFragment_t *pieces;
    polyVert_t *vertices;
} gelMesh_t;

static gelMesh_t gelMeshes[MAX_GENTITIES];
static int gelSnapshotTime, gelPatchCount;
static int gelPatchIndices[MAX_ENTITIES_IN_SNAPSHOT], gelPatchNumbers[MAX_ENTITIES_IN_SNAPSHOT];
static qhandle_t gelCoatingShader, gelDropShader;

static void GelReleaseMesh(gelMesh_t *mesh) {
    free(mesh->pieces);
    mesh->pieces = NULL;
    mesh->vertices = NULL;
    mesh->fragments = 0;
    mesh->valid = qfalse;
}

static void GelReset(void) {
    for (int i = 0; i < gelPatchCount; ++i) GelReleaseMesh(&gelMeshes[gelPatchNumbers[i]]);
    gelSnapshotTime = -1;
    gelPatchCount = 0;
    gelCoatingShader = gelDropShader = 0;
}

static int GelPaintOrder(const void *left, const void *right) {
    const entityState_t *a = &cg.snap->entities[*(const int*)left];
    const entityState_t *b = &cg.snap->entities[*(const int*)right];
    if (JAR_MP_GelNewer(a, b)) return 1;
    return JAR_MP_GelNewer(b, a) ? -1 : 0;
}

static const byte *GelColor(int kind) {
    static const byte bounce[] = {60, 155, 255, 250}, speed[] = {255, 133, 38, 250};
    return kind == JAR_MP_GEL_BOUNCE ? bounce : speed;
}

static void GelBasis(const entityState_t *state, vec3_t tangent, vec3_t across) {
    vec3_t base;
    PerpendicularVector(base, state->origin2);
    RotatePointAroundVector(tangent, state->origin2, base, (float)(state->time % 360));
    CrossProduct(tangent, state->origin2, across);
}

static void GelBuildMesh(const entityState_t *state, gelMesh_t *mesh) {
    vec3_t tangent, across, corners[4], projection, points[GEL_MESH_POINTS];
    markFragment_t pieces[GEL_MESH_FRAGMENTS];
    static const int x[] = {-1,1,1,-1}, y[] = {-1,-1,1,1};
    GelBasis(state, tangent, across);
    GelReleaseMesh(mesh);
    mesh->valid = qtrue;
    mesh->order = state->time;
    mesh->kind = state->bolt2;
    VectorCopy(state->pos.trBase, mesh->center);
    VectorCopy(state->origin2, mesh->normal);
    for (int i = 0; i < 4; ++i) {
        VectorMA(mesh->center, x[i] * JAR_MP_GEL_RADIUS, tangent, corners[i]);
        VectorMA(corners[i], y[i] * JAR_MP_GEL_RADIUS, across, corners[i]);
    }
    VectorScale(mesh->normal, -2.f, projection);
    mesh->fragments = trap->R_MarkFragments(4, (const vec3_t*)corners, projection,
        JAR_MP_GEL_MARK_REQUEST, points[0], GEL_MESH_FRAGMENTS, pieces);
    if (!mesh->fragments) return;
    int pointCount = 0;
    for (int i = 0; i < mesh->fragments; ++i) {
        const int end = pieces[i].firstPoint + pieces[i].numPoints;
        if (end > pointCount) pointCount = end;
    }
    mesh->pieces = malloc(mesh->fragments * sizeof(*pieces) + pointCount * sizeof(*mesh->vertices));
    if (!mesh->pieces) {
        mesh->fragments = 0;
        mesh->valid = qfalse;
        return;
    }
    memcpy(mesh->pieces, pieces, mesh->fragments * sizeof(*pieces));
    mesh->vertices = (polyVert_t*)(mesh->pieces + mesh->fragments);
    for (int i = 0; i < mesh->fragments; ++i) {
        markFragment_t *piece = &mesh->pieces[i];
        for (int j = 0; j < piece->numPoints; ++j) {
            const int k = piece->firstPoint + j;
            vec3_t delta;
            VectorSubtract(points[k], mesh->center, delta);
            // The renderer also projects onto parallel surfaces within its
            // decal depth. Only the actual coated collision plane affects play.
            if (fabsf(DotProduct(delta, mesh->normal)) > .5f) {
                piece->numPoints = 0;
                break;
            }
            polyVert_t *v = &mesh->vertices[k];
            VectorCopy(points[k], v->xyz);
            v->st[0] = .5f + DotProduct(delta, tangent) / (2 * JAR_MP_GEL_RADIUS);
            v->st[1] = .5f + DotProduct(delta, across) / (2 * JAR_MP_GEL_RADIUS);
            memcpy(v->modulate, GelColor(mesh->kind), sizeof(v->modulate));
        }
    }
}

static void GelSplash(const entityState_t *state, int age) {
    vec3_t tangent, across;
    GelBasis(state, tangent, across);
    const float t = age / 260.f;
    for (int i = 0; i < 7; ++i) {
        refEntity_t drop = {0};
        const float angle = 2.f * M_PI * i / 7;
        const float spread = (35 + (13*i % 21)) * t;
        VectorMA(state->pos.trBase, cosf(angle)*spread, tangent, drop.origin);
        VectorMA(drop.origin, sinf(angle)*spread, across, drop.origin);
        VectorMA(drop.origin, 2 + (38 + i % 4 * 8)*4*t*(1-t), state->origin2, drop.origin);
        drop.reType = RT_SPRITE;
        drop.customShader = gelDropShader;
        drop.radius = (3 + i % 3) * (1 - .6f*t);
        memcpy(drop.shaderRGBA, GelColor(state->bolt2), sizeof(drop.shaderRGBA));
        drop.shaderRGBA[3] = (byte)(255*(1-t));
        trap->R_AddRefEntityToScene(&drop);
    }
}

void CG_JAR_GelFrame(void) {
    if (!cg.snap) return;
    if (cg.snap->serverTime != gelSnapshotTime) {
        const int oldCount = gelPatchCount;
        gelPatchCount = 0;
        for (int i = 0; i < cg.snap->numEntities; ++i) {
            const entityState_t *state = &cg.snap->entities[i];
            if (JAR_MP_GelPatch(state)) {
                gelPatchIndices[gelPatchCount++] = i;
                gelMeshes[state->number].lastSeen = cg.snap->serverTime;
            }
        }
        for (int i = 0; i < oldCount; ++i) {
            gelMesh_t *mesh = &gelMeshes[gelPatchNumbers[i]];
            if (mesh->lastSeen != cg.snap->serverTime) GelReleaseMesh(mesh);
        }
        for (int i = 0; i < gelPatchCount; ++i)
            gelPatchNumbers[i] = cg.snap->entities[gelPatchIndices[i]].number;
        if (gelPatchCount > 1)
            qsort(gelPatchIndices, gelPatchCount, sizeof(gelPatchIndices[0]), GelPaintOrder);
        gelSnapshotTime = cg.snap->serverTime;
    }
    if (!gelPatchCount) return;
    if (!gelCoatingShader) gelCoatingShader = trap->R_RegisterShader("gfx/jar/gel_coating");
    if (!gelDropShader) gelDropShader = trap->R_RegisterShader("gfx/jar/gel_drop");
    for (int i = 0; i < gelPatchCount; ++i) {
        const entityState_t *state = &cg.snap->entities[gelPatchIndices[i]];
        gelMesh_t *mesh = &gelMeshes[state->number];
        if (!mesh->valid || mesh->order != state->time ||
            mesh->kind != state->bolt2 || !VectorCompare(mesh->center, state->pos.trBase) ||
            !VectorCompare(mesh->normal, state->origin2))
            GelBuildMesh(state, mesh);
        for (int f = 0; f < mesh->fragments; ++f) {
            const markFragment_t *piece = &mesh->pieces[f];
            if (piece->numPoints >= 3)
                trap->R_AddPolysToScene(gelCoatingShader, piece->numPoints,
                                       &mesh->vertices[piece->firstPoint], 1);
        }
        const int age = cg.time - state->time2;
        if (age >= 0 && age < 260) GelSplash(state, age);
    }
}
