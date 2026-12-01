// Multiplayer gel patch wire format and contact rules. GPL-2.0-only.
#pragma once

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

static inline int JAR_MP_GelCovers(const entityState_t *state, const vec3_t contact, const vec3_t normal) {
    if (!JAR_MP_GelPatch(state) || DotProduct(normal, state->origin2) < .995f) return qfalse;
    vec3_t offset;
    VectorSubtract(contact, state->pos.trBase, offset);
    const float depth = DotProduct(offset, state->origin2);
    // BSP trace endpoints are nudged slightly out of collision. Parallel floors
    // and the other side of a thin wall must still be distinct paint surfaces.
    return fabsf(depth) <= .5f &&
        VectorLengthSquared(offset) - depth * depth <= JAR_MP_GEL_RADIUS * JAR_MP_GEL_RADIUS;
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
