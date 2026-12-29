// SPDX-License-Identifier: GPL-2.0-only
// Steering and takeoff checks for Kyle's scripted upper generator ascent.
#ifndef G_JAR_BAST_ASCENT_H
#define G_JAR_BAST_ASCENT_H

// The upper walk is level. A clear horizontal hull trace alone can span
// the entire core, so also require solid footing along each short leg.
static inline qboolean JAR_BastLane(gentity_t *actor, const vec3_t to, vec3_t dir)
{
	const float *from = actor->r.currentOrigin;
	vec3_t point, low;
	trace_t tr;
	trap->Trace(&tr, from, actor->r.mins, actor->r.maxs, to, actor->s.number,
		MASK_NPCSOLID | CONTENTS_BOTCLIP, qfalse, 0, 0);
	if (tr.startsolid || tr.allsolid || tr.fraction < 1) return qfalse;
	VectorSubtract(to, from, dir);
	const int steps = (int)ceilf(VectorLength(dir) / 32);
	for (int i = 1; i <= steps; ++i) {
		VectorMA(from, (float)i / steps, dir, point);
		VectorCopy(point, low);
		low[2] += actor->r.mins[2] - STEPSIZE;
		trap->Trace(&tr, point, NULL, NULL, low, actor->s.number, CONTENTS_SOLID, qfalse, 0, 0);
		if (tr.startsolid || tr.allsolid || tr.fraction >= 1 || tr.plane.normal[2] < .7f ||
			tr.entityNum != ENTITYNUM_WORLD) return qfalse;
	}
	return VectorNormalize(dir) > 0;
}

static inline qboolean JAR_BastRing(gentity_t *actor, const vec3_t mark, vec3_t dir)
{
	const float *p = actor->r.currentOrigin;
	vec3_t point = {mark[0], mark[1], p[2]};
	if (DistanceSquared(point, p) < 200*200 && JAR_BastLane(actor, point, dir)) return qtrue;

	// Aim a short arc ahead, with an inner and outer lane for passing
	// the party. Recompute from the current position after a reload.
	const float x = p[0]-512, y = p[1]-1024;
	const float dx = mark[0]-512, dy = mark[1]-1024;
	const float turn = atan2f(x*dy-y*dx, x*dx+y*dy);
	const float heading = atan2f(y, x);
	const float radii[] = {388, 416, 354};
	// A short step can clear a support when starting under the landing.
	const float arcs[] = {.30f, .10f};
	for (int j = 0; j < ARRAY_LEN(arcs); ++j) {
		const float angle = heading + Com_Clamp(-arcs[j], arcs[j], turn);
		const float c = cosf(angle), s = sinf(angle);
		for (int i = 0; i < ARRAY_LEN(radii); ++i) {
			point[0] = 512 + c*radii[i];
			point[1] = 1024 + s*radii[i];
			if (JAR_BastLane(actor, point, dir)) return qtrue;
		}
	}
	return qfalse;
}

// Measure the actual landing under the map tag. Sweep the NPC hull along
// the arc before committing. A player occupying the landing can move away.
static inline qboolean JAR_BastFlight(gentity_t *actor, const vec3_t mark, float apex, vec3_t velocity)
{
	const float *p = actor->r.currentOrigin;
	const float gravity = actor->client->ps.gravity;
	vec3_t from, to, landing;
	trace_t tr;
	if (gravity <= 0 || p[2] >= apex || mark[2] >= apex) return qfalse;
	VectorCopy(mark, from);
	VectorCopy(mark, to);
	from[2] += 12;
	to[2] -= 20;
	trap->Trace(&tr, from, actor->r.mins, actor->r.maxs, to, actor->s.number, MASK_NPCSOLID, qfalse, 0, 0);
	if (tr.startsolid || tr.allsolid || tr.fraction >= 1 || tr.plane.normal[2] < .7f ||
		tr.entityNum != ENTITYNUM_WORLD || tr.endpos[2] >= apex) return qfalse;
	VectorCopy(tr.endpos, landing);
	const float rise = sqrtf(2*(apex-p[2])/gravity);
	const float flight = rise + sqrtf(2*(apex-landing[2])/gravity);
	VectorSet(velocity, (landing[0]-p[0])/flight, (landing[1]-p[1])/flight, rise*gravity);
	VectorCopy(p, from);
	for (int i = 1; i <= 20; ++i) {
		const float t = flight*i/20;
		VectorMA(p, t, velocity, to);
		to[2] -= .5f*gravity*t*t;
		if (i == 20) to[2] = landing[2] + .25f;
		trap->Trace(&tr, from, actor->r.mins, actor->r.maxs, to, actor->s.number,
			MASK_NPCSOLID, qfalse, 0, 0);
		if (tr.startsolid || tr.allsolid || tr.fraction < 1) return qfalse;
		VectorCopy(to, from);
	}
	return qtrue;
}
#endif