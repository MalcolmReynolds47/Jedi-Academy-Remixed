// Paired, player-placed apertures. All placement, crossing and collision decisions are server-owned.
// GPL-2.0-only.
static gentity_t *PortalGunEndpoint(int n) {
    if (n < MAX_CLIENTS || n >= ENTITYNUM_WORLD || !g_entities[n].inuse ||
        !JAR_MP_PortalGunEndpoint(&g_entities[n].s)) return NULL;
    return &g_entities[n];
}

static void PortalGunLink(gentity_t *entry, const gentity_t *exit) {
    entry->s.otherEntityNum = exit ? exit->s.number : ENTITYNUM_NONE;
    if (exit) {
        VectorCopy(exit->r.currentOrigin, entry->s.origin2);
        VectorCopy(exit->r.currentAngles, entry->s.angles2);
        entry->r.svFlags |= SVF_PORTAL;
    } else {
        VectorClear(entry->s.origin2);
        VectorClear(entry->s.angles2);
        entry->r.svFlags &= ~SVF_PORTAL;
    }
}

static void PortalGunForget(int n) {
    gentity_t *entry = PortalGunEndpoint(n);
    if (!entry) return;
    gentity_t *peer = PortalGunEndpoint(entry->s.otherEntityNum);
    if (peer && peer->s.otherEntityNum == n) PortalGunLink(peer, NULL);
    const int slot = entry->s.bolt2 == JAR_MP_PORTALGUN_ORANGE;
    const int owner = objects[n].owner - 1;
    if (owner >= 0 && owner < MAX_CLIENTS && portalGunSlots[owner][slot] == n)
        portalGunSlots[owner][slot] = 0;
    entry->s.bolt2 = 0;
    if (portalGunCount > 0) --portalGunCount;
}

static qboolean PaintableWorldFace(const trace_t *hit) {
    return !hit->startsolid && !hit->allsolid && hit->fraction < 1 && hit->entityNum == ENTITYNUM_WORLD &&
        (hit->contents & (CONTENTS_SOLID | CONTENTS_TERRAIN)) &&
        !(hit->surfaceFlags & (SURF_SKY | SURF_NODRAW | SURF_NOIMPACT | SURF_NOMARKS)) &&
        VectorLengthSquared(hit->plane.normal) > .99f;
}

static float PortalGunExtent(const vec3_t axis, const vec3_t halves) {
    return fabsf(axis[0]) * halves[0] + fabsf(axis[1]) * halves[1] + fabsf(axis[2]) * halves[2];
}

static float PortalGunPanelExtent(const vec3_t axis, const vec3_t panel[3]) {
    return fabsf(DotProduct(axis, panel[1])) * JAR_MP_PORTALGUN_HALF_WIDTH +
        fabsf(DotProduct(axis, panel[2])) * JAR_MP_PORTALGUN_HALF_HEIGHT;
}

static qboolean PortalGunOverlaps(int ignore, const vec3_t center, const vec3_t axis[3],
                                   const vec3_t mins, const vec3_t maxs) {
    if (!portalGunCount) return qfalse;
    vec3_t low, high;
    VectorAdd(center, mins, low);
    VectorAdd(center, maxs, high);
    int hits[MAX_GENTITIES];
    const int count = trap->EntitiesInBox(low, high, hits, MAX_GENTITIES);
    for (int i = 0; i < count; ++i) {
        const gentity_t *other = PortalGunEndpoint(hits[i]);
        if (!other || hits[i] == ignore) continue;
        vec3_t basis[3], delta;
        AnglesToAxis(other->r.currentAngles, basis);
        VectorSubtract(other->r.currentOrigin, center, delta);
        if (DotProduct(axis[0], basis[0]) < .99f || fabsf(DotProduct(delta, axis[0])) > 2) continue;
        if (fabsf(DotProduct(delta, axis[1])) < JAR_MP_PORTALGUN_HALF_WIDTH + PortalGunPanelExtent(axis[1], basis) &&
            fabsf(DotProduct(delta, axis[2])) < JAR_MP_PORTALGUN_HALF_HEIGHT + PortalGunPanelExtent(axis[2], basis) &&
            fabsf(DotProduct(delta, basis[1])) < JAR_MP_PORTALGUN_HALF_WIDTH + PortalGunPanelExtent(basis[1], axis) &&
            fabsf(DotProduct(delta, basis[2])) < JAR_MP_PORTALGUN_HALF_HEIGHT + PortalGunPanelExtent(basis[2], axis))
            return qtrue;
    }
    return qfalse;
}

static void PortalGunPlace(gentity_t *p, qboolean orange, const trace_t *hit) {
    if (!PaintableWorldFace(hit)) { Tell(p, "Aim the Portal Gun at a solid map surface."); return; }
    vec3_t angles, axis[3], center, mins, maxs;
    vectoangles(hit->plane.normal, angles);
    if (fabsf(hit->plane.normal[2]) > .99999f)
        angles[YAW] = p->client->ps.viewangles[YAW] + (hit->plane.normal[2] > 0 ? 180.f : 0.f);
    AnglesToAxis(angles, axis);
    VectorMA(hit->endpos, 1, axis[0], center);
    for (int a = 0; a < 3; ++a) {
        maxs[a] = fabsf(axis[0][a]) * 2 + fabsf(axis[1][a]) * JAR_MP_PORTALGUN_HALF_WIDTH +
                  fabsf(axis[2][a]) * JAR_MP_PORTALGUN_HALF_HEIGHT;
        mins[a] = -maxs[a];
    }
    // Sample the perimeter and interior so a shot on a sliver or over an edge cannot admit a player.
    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) {
        if (!x && !y) continue;
        vec3_t sample, from, to;
        VectorMA(hit->endpos, .5f*x*JAR_MP_PORTALGUN_HALF_WIDTH, axis[1], sample);
        VectorMA(sample, .5f*y*JAR_MP_PORTALGUN_HALF_HEIGHT, axis[2], sample);
        VectorMA(sample, 3, axis[0], from);
        VectorMA(sample, -3, axis[0], to);
        trace_t check;
        trap->Trace(&check, from, NULL, NULL, to, p->s.number, MASK_PLAYERSOLID, qfalse, 0, 0);
        if (!PaintableWorldFace(&check) || DotProduct(check.plane.normal, axis[0]) < .995f ||
            DistanceSquared(check.endpos, sample) > 1.f) {
            Tell(p, "The full portal needs a flat, unobstructed surface."); return;
        }
    }
    int *slots = portalGunSlots[p->s.number];
    gentity_t *entry = PortalGunEndpoint(slots[orange]);
    if (PortalGunOverlaps(entry ? entry->s.number : ENTITYNUM_NONE, center, axis, mins, maxs)) {
        Tell(p, "Another portal occupies that surface."); return;
    }
    if (!entry) {
        if (!Room() || !(entry = G_TrySpawn())) { Tell(p, "No space available for a portal."); return; }
        Track(entry, p->s.number, -1);
        entry->classname = "jar_portalgun_endpoint";
        entry->s.eType = ET_GENERAL;
        entry->s.generic1 = 250;
        entry->s.bolt2 = orange ? JAR_MP_PORTALGUN_ORANGE : JAR_MP_PORTALGUN_BLUE;
        entry->r.contents = 0;
        slots[orange] = entry->s.number;
        ++portalGunCount;
        spawnStatsDirty = qtrue;
    }
    G_SetOrigin(entry, center);
    VectorCopy(angles, entry->r.currentAngles);
    VectorCopy(angles, entry->s.angles);
    VectorCopy(angles, entry->s.apos.trBase);
    entry->s.apos.trType = TR_STATIONARY;
    VectorCopy(mins, entry->r.mins);
    VectorCopy(maxs, entry->r.maxs);
    gentity_t *peer = PortalGunEndpoint(slots[!orange]);
    PortalGunLink(entry, peer);
    if (peer) PortalGunLink(peer, entry);
    trap->LinkEntity((sharedEntity_t*)entry);
}

// A half-turn about portal-local up maps incoming normal and lateral velocity
// to the opposite aperture. The transform is length-preserving even on a ceiling.
static void PortalGunVector(const vec3_t vector, const vec3_t from[3], const vec3_t to[3], vec3_t result) {
    VectorScale(to[0], -DotProduct(vector, from[0]), result);
    VectorMA(result, -DotProduct(vector, from[1]), to[1], result);
    VectorMA(result, DotProduct(vector, from[2]), to[2], result);
}

static qboolean PortalGunCanTravel(gentity_t *actor) {
    return portalGunCount >= 2 && sandbox.integer && Alive(actor) && !actor->client->noclip &&
        !actor->client->ps.emplacedIndex && actor->client->ps.pm_type == PM_NORMAL && !JAR_MP_ActorControlled(actor);
}

static gentity_t *PortalGunExitFor(int player, const gentity_t *entry) {
    if (!entry) return NULL;
    const int n = entry->s.number;
    if (portalGunLastExit[player] == n && level.time < portalGunExitUntil[player]) return NULL;
    if (objects[n].owner != player + 1 && (!playerTools.integer || players[player].noTools ||
        level.time < players[player].noGrabUntil)) return NULL;
    gentity_t *exit = PortalGunEndpoint(entry->s.otherEntityNum);
    return exit && exit->s.otherEntityNum == n ? exit : NULL;
}

static void PortalGunHull(const vec3_t mins, const vec3_t maxs, vec3_t half, vec3_t offset) {
    for (int i = 0; i < 3; ++i) {
        half[i] = (maxs[i] - mins[i]) * .5f;
        offset[i] = (maxs[i] + mins[i]) * .5f;
    }
}

static qboolean PortalGunFits(const vec3_t axis[3], const vec3_t half, float lateral, float vertical) {
    return fabsf(lateral) + PortalGunExtent(axis[1], half) <= JAR_MP_PORTALGUN_HALF_WIDTH &&
           fabsf(vertical) + PortalGunExtent(axis[2], half) <= JAR_MP_PORTALGUN_HALF_HEIGHT;
}

// The opening sits one unit in front of the BSP face. Account for the native
// trace stopping slightly short of that face when testing the hull's support.
static qboolean PortalGunAtFace(const vec3_t local, const vec3_t normal, const vec3_t half) {
    const float gap = DotProduct(local, normal) - PortalGunExtent(normal, half);
    return gap >= -2.f && gap <= .2f;
}

static int JAR_MP_PortalGunImpactEndpoint(int player, const trace_t *hit, const vec3_t mins, const vec3_t maxs) {
    if (player < 0 || player >= MAX_CLIENTS || !PaintableWorldFace(hit)) return 0;
    vec3_t half, offset, center, contact;
    PortalGunHull(mins, maxs, half, offset);
    VectorAdd(hit->endpos, offset, center);
    VectorMA(center, -PortalGunExtent(hit->plane.normal, half), hit->plane.normal, contact);
    int hits[MAX_GENTITIES];
    const int count = trap->EntitiesInBox(contact, contact, hits, MAX_GENTITIES);
    for (int i = 0; i < count; ++i) {
        const gentity_t *entry = PortalGunEndpoint(hits[i]);
        const gentity_t *exit = PortalGunExitFor(player, entry);
        if (!exit) continue;
        vec3_t a[3], b[3], local;
        AnglesToAxis(entry->r.currentAngles, a);
        VectorSubtract(center, entry->r.currentOrigin, local);
        if (DotProduct(a[0], hit->plane.normal) < .995f || !PortalGunAtFace(local, a[0], half)) continue;
        const float lateral = DotProduct(local, a[1]), vertical = DotProduct(local, a[2]);
        if (!PortalGunFits(a, half, lateral, vertical)) continue;
        AnglesToAxis(exit->r.currentAngles, b);
        if (PortalGunFits(b, half, lateral, vertical)) return entry->s.number;
    }
    return 0;
}

void JAR_MP_PreparePortalGunMove(gentity_t *actor, pmove_t *movement) {
    movement->portalAtImpact = PortalGunCanTravel(actor) ? JAR_MP_PortalGunImpactEndpoint : NULL;
}

static qboolean PortalGunSweptContact(gentity_t *actor, const vec3_t normal, const vec3_t local,
                                      const vec3_t delta, const vec3_t preMoveVelocity, const vec3_t half,
                                      vec3_t cross) {
    const float before = DotProduct(local, normal) - PortalGunExtent(normal, half);
    const float approach = DotProduct(delta, normal);
    if (before < -2 || before + approach > .2f || approach > .01f) return qfalse;
    if (approach >= -.001f && DotProduct(preMoveVelocity, normal) >= -1 &&
        !(normal[2] > .7f && actor->client->ps.groundEntityNum == ENTITYNUM_WORLD)) {
        // A flush wall can completely clip the first step from rest.
        const usercmd_t *cmd = &actor->client->pers.cmd;
        vec3_t yaw = {0, actor->client->ps.viewangles[YAW], 0}, forward, right;
        AngleVectors(yaw, forward, right, NULL);
        const float into = cmd->forwardmove * DotProduct(forward, normal) +
            cmd->rightmove * DotProduct(right, normal) + cmd->upmove * normal[2];
        if (into >= -1) return qfalse;
    }
    const float fraction = approach < -.001f ? fmaxf(0, fminf(1, -before/approach)) : 0;
    VectorMA(local, fraction, delta, cross);
    return qtrue;
}

qboolean JAR_MP_PortalGunCrossing(gentity_t *actor, const vec3_t start, const vec3_t preMoveVelocity,
                                   const vec3_t mins, const vec3_t maxs, int previousTeleportBit,
                                   const jarPortalImpact_t *impact) {
    if (!PortalGunCanTravel(actor)) return qfalse;
    playerState_t *ps = &actor->client->ps;
    if ((ps->eFlags & EF_TELEPORT_BIT) != previousTeleportBit) return qfalse;
    vec3_t half, offset, startCenter, endCenter, delta, low, high;
    PortalGunHull(mins, maxs, half, offset);
    for (int a = 0; a < 3; ++a) {
        startCenter[a] = start[a] + offset[a];
        endCenter[a] = ps->origin[a] + offset[a];
        low[a] = fminf(startCenter[a], endCenter[a]) - half[a] - 3;
        high[a] = fmaxf(startCenter[a], endCenter[a]) + half[a] + 3;
    }
    VectorSubtract(endCenter, startCenter, delta);
    if (VectorLengthSquared(delta) > 1024.f * 1024.f) return qfalse;
    // A genuine contact takes precedence over the chord between the command's
    // endpoints. Native step-slide can move the hull away again after impact.
    int hits[MAX_GENTITIES + 1];
    const int recorded = impact && impact->endpoint && DistanceSquared(start, impact->origin) <= 1024.f * 1024.f;
    if (recorded) hits[0] = impact->endpoint;
    const int count = recorded + trap->EntitiesInBox(low, high, hits + recorded, MAX_GENTITIES);
    const int player = actor->s.number;
    for (int i = 0; i < count; ++i) {
        gentity_t *entry = PortalGunEndpoint(hits[i]);
        gentity_t *exit = PortalGunExitFor(player, entry);
        if (!exit) continue;
        vec3_t a[3], b[3], cross, velocity;
        AnglesToAxis(entry->r.currentAngles, a);
        AnglesToAxis(exit->r.currentAngles, b);
        if (i < recorded) {
            vec3_t impactHalf, impactOffset, center;
            PortalGunHull(impact->mins, impact->maxs, impactHalf, impactOffset);
            VectorAdd(impact->origin, impactOffset, center);
            VectorSubtract(center, entry->r.currentOrigin, cross);
            if (!PortalGunAtFace(cross, a[0], impactHalf) || DotProduct(impact->velocity, a[0]) >= 0) continue;
            const float x = DotProduct(cross, a[1]), y = DotProduct(cross, a[2]);
            if (!PortalGunFits(a, impactHalf, x, y) || !PortalGunFits(b, impactHalf, x, y)) continue;
            VectorCopy(impact->velocity, velocity);
        } else {
            vec3_t local;
            VectorSubtract(startCenter, entry->r.currentOrigin, local);
            if (!PortalGunSweptContact(actor, a[0], local, delta, preMoveVelocity, half, cross)) continue;
            // The player can reach the opening before hitting the BSP behind it.
            // Keep any inward speed still present, including braking this tick.
            VectorCopy(ps->velocity, velocity);
            const float clipped = DotProduct(velocity, a[0]), incoming = DotProduct(preMoveVelocity, a[0]);
            if (clipped >= -.001f && incoming < clipped) VectorMA(velocity, incoming - clipped, a[0], velocity);
        }
        const float lateral = DotProduct(cross, a[1]), vertical = DotProduct(cross, a[2]);
        if (!PortalGunFits(a, half, lateral, vertical) || !PortalGunFits(b, half, lateral, vertical)) {
            if (i < recorded) return qfalse;
            continue;
        }
        vec3_t arrival;
        VectorMA(exit->r.currentOrigin, -lateral, b[1], arrival);
        VectorMA(arrival, vertical, b[2], arrival);
        VectorMA(arrival, PortalGunExtent(b[0], half) + 1.f, b[0], arrival);
        VectorSubtract(arrival, offset, arrival);
        trace_t clear;
        trap->Trace(&clear, arrival, mins, maxs, arrival, player, MASK_PLAYERSOLID, qfalse, 0, 0);
        if (clear.startsolid || clear.allsolid || clear.fraction < 1) {
            if (player >= 0 && player < MAX_CLIENTS && level.time >= players[player].portalNotice){
                players[player].portalNotice = level.time + 1200;
                Tell(actor,"Portal exit blocked. Clear the opening or move the other portal.");
            }
            // The actual exit point is blocked. An end-of-command estimate
            // at a different offset must not let the player pass the blocker.
            if (i < recorded) return qfalse;
            continue;
        }
        vec3_t forward, mapped, facing;
        PortalGunVector(velocity, a, b, ps->velocity);
        AngleVectors(ps->viewangles, forward, NULL, NULL);
        PortalGunVector(forward, a, b, mapped);
        vectoangles(mapped, facing);
        if (fabsf(mapped[2]) > .99999f) {
            vec3_t right;
            AngleVectors(ps->viewangles, NULL, right, NULL);
            PortalGunVector(right, a, b, mapped);
            facing[YAW] = atan2f(mapped[0], -mapped[1]) * 180.f / M_PI;
        }
        // Jedi Academy keeps the player's capsule and horizon upright under world gravity.
        facing[ROLL] = 0;
        if (players[player].held != ENTITYNUM_NONE) Drop(player, qfalse);
        SetClientViewAngle(actor, facing);
        if (ps->fd.forceJumpZStart)
            ps->fd.forceJumpZStart += arrival[2] - (i < recorded ? impact->origin[2] : ps->origin[2]);
        VectorCopy(arrival, ps->origin);
        ps->groundEntityNum = ENTITYNUM_NONE;
        ps->eFlags ^= EF_TELEPORT_BIT;
        ps->pm_flags &= ~PMF_TIME_LAND;
        portalGunLastExit[player] = exit->s.number;
        portalGunExitUntil[player] = level.time + 120;
        return qtrue;
    }
    return qfalse;
}
