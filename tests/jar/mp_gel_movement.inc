// Exercise the native swept movement entry, including the ordinary step retry.
static entityState_t testPaint;
static float gelCeiling;
static int GelFixtureAt(int clientNum, const vec3_t point, const vec3_t normal) {
	return JAR_MP_GelAllows(&testPaint, clientNum) && JAR_MP_GelCovers(&testPaint, point, normal) ?
		JAR_MP_GelPatch(&testPaint) : 0;
}
static void GelPlane(trace_t* tr, float from, float to, int axis, float sign) {
	if (to < 0 && to < from) {
		const float fraction = fmaxf(0, from / (from - to));
		if (fraction < tr->fraction) {
			tr->fraction = fraction;
			tr->entityNum = ENTITYNUM_WORLD;
			VectorClear(tr->plane.normal);
			tr->plane.normal[axis] = sign;
		}
	}
}
static void GelRoomTrace(trace_t* tr, const vec3_t start, const vec3_t mins,
                         const vec3_t maxs, const vec3_t end, int pass, int mask) {
	vec3_t delta;
	memset(tr, 0, sizeof(*tr));
	tr->fraction = 1;
	tr->entityNum = ENTITYNUM_NONE;
	GelPlane(tr, start[2] + mins[2], end[2] + mins[2], 2, 1);
	GelPlane(tr, 100 - start[0] - maxs[0], 100 - end[0] - maxs[0], 0, -1);
	GelPlane(tr, gelCeiling - start[2] - maxs[2], gelCeiling - end[2] - maxs[2], 2, -1);
	VectorSubtract(end, start, delta);
	VectorMA(start, tr->fraction, delta, tr->endpos);
}
static void GelRoom(int mode) {
	Reset(VH_SPEEDER);
	ps.clientNum = 0;
	ent.s.eType = ET_PLAYER;
	ent.s.NPC_class = CLASS_NONE;
	ent.m_pVehicle = NULL;
	ps.pm_type = PM_NORMAL;
	move.trace = GelRoomTrace;
	move.gelAt = GelFixtureAt;
	VectorSet(move.mins,-15,-15,-24);
	VectorSet(move.maxs,15,15,32);
	memset(&testPaint,0,sizeof(testPaint));
	testPaint.generic1=250;
	testPaint.bolt2=mode;
	testPaint.trickedentindex=1;
	VectorSet(testPaint.origin2,0,0,1);
	gelCeiling=10000;
}
static void GelMovementCases(void) {
	const int rates[] = {20,40,125};
	for (int i=0;i<3;++i) {
		GelRoom(JAR_MP_GEL_BOUNCE);
		pml.frametime = 1.f/rates[i];
		VectorSet(ps.origin,0,0,26);
		VectorSet(ps.velocity,0,100,-500);
		ps.pm_time = 20;
		PM_StepSlideMove(qtrue);
		assert(pml.gelBounced && ps.groundEntityNum == ENTITYNUM_NONE);
		assert(ps.velocity[2] > 395 && ps.velocity[2] < 465 && ps.velocity[1] == 100);
		assert(ps.origin[2] > 24 && fabsf(ps.origin[1] - 100*pml.frametime)<.001f);

		GelRoom(JAR_MP_GEL_SPEED);
		pml.frametime = 1.f/rates[i];
		VectorSet(ps.origin,0,0,26);
		VectorSet(ps.velocity,0,100,-500);
		PM_StepSlideMove(qtrue);
		assert(!pml.gelBounced && ps.velocity[2] < 2);
	}

	GelRoom(JAR_MP_GEL_BOUNCE);
	VectorSet(testPaint.origin2,-1,0,0);
	VectorSet(testPaint.pos.trBase,100,0,50);
	VectorSet(ps.origin,75,0,50);
	VectorSet(ps.velocity,400,50,100);
	pml.frametime=.05f;
	PM_StepSlideMove(qfalse);
	assert(pml.gelBounced && ps.origin[0] < 85 && ps.velocity[0] == -360);
	assert(ps.velocity[1] == 50 && ps.velocity[2] == 100);

	GelRoom(JAR_MP_GEL_BOUNCE);
	VectorSet(ps.origin,0,0,25);
	VectorSet(ps.velocity,30,0,-100);
	pml.frametime=.05f;
	gelCeiling=62;
	PM_StepSlideMove(qtrue);
	assert(pml.gelBounced && ps.origin[2] <= gelCeiling-move.maxs[2]+.001f);
	assert(ps.velocity[2] < 5 && ps.velocity[0] == 30);

	GelRoom(JAR_MP_GEL_SPEED);
	pml.walking=qtrue;
	trace_t* ground=&pml.groundTrace;
	ground->entityNum=ENTITYNUM_WORLD;
	VectorSet(ground->plane.normal,0,0,1);
	VectorSet(ground->endpos,0,0,24);
	float speed=250,accel=10;
	PM_GelGroundSpeed(&speed,&accel);
	assert(speed==500 && accel==12.5f);
	speed=0;accel=10;
	PM_GelGroundSpeed(&speed,&accel);
	assert(speed==0 && accel==10);
	speed=250;
	ground->endpos[1]=97;
	PM_GelGroundSpeed(&speed,&accel);
	assert(speed==250 && accel==10);
	ground->endpos[1]=0;
	ground->entityNum=7;
	PM_GelGroundSpeed(&speed,&accel);
	assert(speed==250);
	ground->entityNum=ENTITYNUM_WORLD;
	ps.pm_type=PM_SPECTATOR;
	PM_GelGroundSpeed(&speed,&accel);
	assert(speed==250);
	ps.pm_type=PM_NORMAL;
	move.waterlevel=1;
	PM_GelGroundSpeed(&speed,&accel);
	assert(speed==250);
}
