// The native mover encounters the real wall, floor or ceiling before clipping
// its velocity. Aperture eligibility itself belongs to the server game tests.
static int portalImpactQueries;
static qboolean portalRaisedOnly;

static int PortalImpactAt(int clientNum, const trace_t *trace, const vec3_t mins, const vec3_t maxs) {
	assert(clientNum == ps.clientNum && trace->entityNum == ENTITYNUM_WORLD);
	assert(VectorCompare(mins, move.mins) && VectorCompare(maxs, move.maxs));
	++portalImpactQueries;
	if (portalRaisedOnly && trace->endpos[2] < 39) return 0;
	return trace->plane.normal[0] < -.9f ? 101 : 102;
}

static void PortalImpactRoom(float seconds) {
	GelRoom(JAR_MP_GEL_BOUNCE);
	move.gelAt = NULL;
	move.portalAtImpact = PortalImpactAt;
	move.stepSlideFix = qtrue;
	ps.gravity = 800;
	pml.frametime = seconds;
	portalImpactQueries = 0;
	portalRaisedOnly = qfalse;
}

static qboolean portalRejectStep;
static void PortalStepTrace(trace_t *tr, const vec3_t start, const vec3_t mins, const vec3_t maxs,
                            const vec3_t end, int pass, int mask) {
	GelRoomTrace(tr, start, mins, maxs, end, pass, mask);
	// The downward return from the raised route meets a six-unit step, or
	// is completely blocked. The initial low slide never saw this aperture.
	if (start[0] > 84.9f && start[2] > 39 && end[2] < 30) {
		tr->allsolid = portalRejectStep;
		tr->fraction = (30 - start[2]) / (end[2] - start[2]);
		tr->entityNum = ENTITYNUM_WORLD;
		VectorSet(tr->plane.normal, 0, 0, 1);
		VectorCopy(end, tr->endpos);
		tr->endpos[2] = 30;
	}
}

static void PortalImpactCases(void) {
	PortalImpactRoom(.025f);
	VectorSet(ps.origin, 84.5f, 0, 24);
	VectorSet(ps.velocity, 62.5f, 40, 0);
	PM_StepSlideMove(qfalse);
	const jarPortalImpact_t wall = move.portalImpact;
	assert(wall.endpoint == 101 && portalImpactQueries == 1);
	assert(fabsf(wall.origin[0] - 85) < .01f && fabsf(wall.origin[2] - 24) < .01f);
	assert(wall.velocity[0] == 62.5f && wall.velocity[1] == 40 && fabsf(ps.velocity[0]) < 1);
	assert(VectorCompare(wall.mins, move.mins) && VectorCompare(wall.maxs, move.maxs));
	// A following movement substep of the command cannot replace its first contact.
	VectorSet(ps.origin, 0, 0, 25); VectorSet(ps.velocity, 0, 0, -250);
	PM_SlideMove(qtrue);
	assert(move.portalImpact.endpoint == wall.endpoint && VectorCompare(move.portalImpact.origin, wall.origin));

	PortalImpactRoom(.066f);
	VectorSet(ps.origin, 0, 0, 25); VectorClear(ps.velocity);
	PM_StepSlideMove(qtrue);
	assert(move.portalImpact.endpoint == 102 && fabsf(move.portalImpact.origin[2] - 24) < .001f);
	assert(fabsf(move.portalImpact.velocity[2] + 30.303f) < .01f && fabsf(ps.velocity[2]) < 1);

	PortalImpactRoom(.017f);
	gelCeiling = 128;
	VectorSet(ps.origin, 0, 0, 94.44f); VectorSet(ps.velocity, 0, 0, 304);
	PM_StepSlideMove(qtrue);
	assert(move.portalImpact.endpoint == 102 && fabsf(move.portalImpact.origin[2] - 96) < .001f);
	assert(move.portalImpact.velocity[2] > 295 && ps.origin[2] < 95);

	for (int route = 0; route < 3; ++route) {
		PortalImpactRoom(.025f);
		portalRaisedOnly = qtrue;
		portalRejectStep = route == 1;
		move.trace = route == 2 ? GelRoomTrace : PortalStepTrace;
		VectorSet(ps.origin, 84.5f, 0, 24); VectorSet(ps.velocity, 62.5f, 0, 0);
		PM_StepSlideMove(qfalse);
		assert(portalImpactQueries >= 2);
		assert(move.portalImpact.endpoint == (route == 0 ? 101 : 0));
		assert(fabsf(ps.origin[2] - (route == 0 ? 30 : 24)) < .01f);
	}

	PortalImpactRoom(.025f);
	move.gelAt = GelFixtureAt;
	VectorSet(ps.origin, 0, 0, 25); VectorSet(ps.velocity, 0, 0, -250);
	PM_StepSlideMove(qtrue);
	assert(pml.gelBounced && !portalImpactQueries && !move.portalImpact.endpoint);
}
