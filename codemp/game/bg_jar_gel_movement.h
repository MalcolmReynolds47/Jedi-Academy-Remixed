// Player movement used by both multiplayer prediction and server simulation.
#pragma once
#include "jar_mp_gel.h"

static inline int PM_GelAtTrace(const trace_t* trace) {
	if (!pm->gelAt || pm->ps->pm_type != PM_NORMAL || pm->ps->clientNum >= MAX_CLIENTS ||
	    pm->ps->m_iVehicleNum || pm->ps->emplacedIndex || trace->entityNum != ENTITYNUM_WORLD ||
	    trace->fraction >= 1 || trace->allsolid || trace->startsolid)
		return 0;
	// endpos is the origin of the swept player hull. Query the point on
	// its supporting face (or edge on a slope) that actually touched paint.
	vec3_t contact;
	for (int i = 0; i < 3; ++i) {
		const float n = trace->plane.normal[i];
		const float offset = n > .0001f ? pm->mins[i] : n < -.0001f ? pm->maxs[i] :
			.5f * (pm->mins[i] + pm->maxs[i]);
		contact[i] = trace->endpos[i] + offset;
	}
	return pm->gelAt(pm->ps->clientNum, contact, trace->plane.normal);
}

static inline qboolean PM_GelRebound(const trace_t* trace, vec3_t velocity) {
	const float incoming = -DotProduct(velocity, trace->plane.normal);
	if (incoming < 65.f || PM_GelAtTrace(trace) != JAR_MP_GEL_BOUNCE)
		return qfalse;
	// Replace only velocity into the surface. Running along a painted wall
	// or sliding sideways into a floor keeps that tangential momentum.
	const float outgoing = fmaxf(360.f, .9f * incoming);
	VectorMA(velocity, incoming + outgoing, trace->plane.normal, velocity);
	pml.gelBounced = qtrue;
	if (trace->plane.normal[2] >= MIN_WALK_NORMAL) {
		pm->ps->groundEntityNum = ENTITYNUM_NONE;
		pml.groundPlane = qfalse;
		pml.walking = qfalse;
	}
	return qtrue;
}

static inline void PM_GelGroundSpeed(float* wishspeed, float* accelerate) {
	if (*wishspeed > 0 && !pm->waterlevel && pml.groundTrace.plane.normal[2] >= MIN_WALK_NORMAL &&
	    PM_GelAtTrace(&pml.groundTrace) == JAR_MP_GEL_SPEED) {
		*wishspeed *= 2.f;
		*accelerate *= 1.25f;
	}
}
