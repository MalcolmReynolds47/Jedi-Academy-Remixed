// Multiplayer gel patch wire format and contact rules. GPL-2.0-only.
#pragma once
#include "jar_mp_gel_mask.h"

enum {
    JAR_MP_GEL_MODE = 14,
    JAR_MP_GEL_BOUNCE = 72,
    JAR_MP_GEL_SPEED = 73
};
#define JAR_MP_GEL_RADIUS 96.0f

static inline int JAR_MP_GelPatch(const entityState_t *state) {
    if (!state || state->eType != ET_GENERAL || state->generic1 != 250 || state->pos.trType != TR_STATIONARY)
        return 0;
    return state->bolt2 == JAR_MP_GEL_BOUNCE || state->bolt2 == JAR_MP_GEL_SPEED ? state->bolt2 : 0;
}

// Stationary paint rotates by its placement serial. Rendering and both
// movement paths use the same unflipped texture axes.
typedef struct { vec3_t normal, tangent, across; } jarMPGelBasis_t;

static inline const jarMPGelBasis_t *JAR_MP_GelBasis(const entityState_t *state) {
    static jarMPGelBasis_t cache[360];
    int turn = state->time % 360;
    if (turn < 0) turn += 360;
    jarMPGelBasis_t *basis = &cache[turn];
    if (!VectorCompare(state->origin2, basis->normal)) {
        vec3_t base;
        VectorCopy(state->origin2, basis->normal);
        PerpendicularVector(base, basis->normal);
        RotatePointAroundVector(basis->tangent, basis->normal, base, (float)turn);
        CrossProduct(basis->tangent, basis->normal, basis->across);
    }
    return basis;
}

static inline void JAR_MP_GelUV(const vec3_t offset, const jarMPGelBasis_t *basis, float st[2]) {
    st[0] = .5f + DotProduct(offset, basis->tangent) / (2 * JAR_MP_GEL_RADIUS);
    st[1] = .5f + DotProduct(offset, basis->across) / (2 * JAR_MP_GEL_RADIUS);
}

static inline int JAR_MP_GelCovers(const entityState_t *state, const vec3_t contact, const vec3_t normal) {
    if (!JAR_MP_GelPatch(state) || DotProduct(normal, state->origin2) < .995f) return qfalse;
    vec3_t offset;
    VectorSubtract(contact, state->pos.trBase, offset);
    const float depth = DotProduct(offset, state->origin2);
    // BSP trace endpoints are nudged slightly out of collision. Parallel floors
    // and the other side of a thin wall must still be distinct paint surfaces.
    if (!(fabsf(depth) <= .5f)) return qfalse;
    const float radialSquared = VectorLengthSquared(offset) - depth * depth;
    const float scale = JAR_MP_GEL_RADIUS * JAR_MP_GEL_RADIUS;
    if (radialSquared < JAR_MP_GEL_INNER_SQUARED * scale) return qtrue;
    if (radialSquared > JAR_MP_GEL_OUTER_SQUARED * scale) return qfalse;

    float st[2];
    JAR_MP_GelUV(offset, JAR_MP_GelBasis(state), st);
    if (!(st[0] >= 0 && st[0] <= 1 && st[1] >= 0 && st[1] <= 1)) return qfalse;
    const int x = st[0] == 1 ? JAR_MP_GEL_WIDTH - 1 : (int)(st[0] * JAR_MP_GEL_WIDTH);
    const int y = st[1] == 1 ? JAR_MP_GEL_HEIGHT - 1 : (int)(st[1] * JAR_MP_GEL_HEIGHT);
    for (unsigned i = jarGelRows[y]; i < jarGelRows[y + 1]; ++i)
        if (x >= jarGelSpans[i][0] && x <= jarGelSpans[i][1]) return qtrue;
    return qfalse;
}

static inline int JAR_MP_GelNewer(const entityState_t *candidate, const entityState_t *best) {
    return !best || candidate->time > best->time ||
        (candidate->time == best->time && candidate->number > best->number);
}

static inline int JAR_MP_GelAllows(const entityState_t *state, int clientNum) {
    if (!state || clientNum < 0 || clientNum >= MAX_CLIENTS) return qfalse;
    const unsigned mask = clientNum < 16 ? state->trickedentindex : state->trickedentindex2;
    return (mask & (1u << (clientNum & 15))) != 0;
}
