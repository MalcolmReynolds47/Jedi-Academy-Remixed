// ICARUS owns each limb until its independent hold ends. Ordinary NPC
// movement, idle selection and weapon code can still run between shots.
static qboolean JAR_ScenePerformer(const gentity_t *ent)
{
	return ent->NPC && ent->client && ent->client->NPC_class != CLASS_VEHICLE &&
		JAR_CampaignActor(ent) ? qtrue : qfalse;
}

static qboolean JAR_SceneAnimatedPart(const gentity_t *ent, qboolean legs)
{
	if (JAR_ScenePerformer(ent))
		return qtrue;
	// Zonju's opening and ending each use a separate, animated vehicle
	// model. Its root runs in parallel with the rider's motion. Leave
	// driveable vehicles, their steering and their riders alone.
	return legs && ent->NPC && ent->client && ent->client->NPC_class == CLASS_VEHICLE &&
		VALIDSTRING(ent->NPC_type) && !Q_stricmp(ent->NPC_type, "swoop_cin") &&
		JAR_CampaignActor(ent) ? qtrue : qfalse;
}

static void JAR_SceneAnimate(gentity_t *ent, qboolean legs, int anim, int duration)
{
	jarSceneActor_t *actor;
	jarScenePose_t *pose;
	const playerState_t *ps;
	if (!JAR_SceneAnimatedPart(ent, legs))
		return;
	actor = &jarActor[ent->s.number];
	pose = legs ? &actor->legs : &actor->torso;
	ps = &ent->client->ps;
	if (anim >= 0) {
		// A new SET_ANIM restarts even if the previous clip was identical.
		pose->flip = pose->clip == anim + 1 ? !pose->flip : (legs ? ps->legsFlip : ps->torsoFlip);
		pose->start = level.time;
		pose->clip = anim + 1;
	} else if (!pose->clip && duration) {
		pose->clip = 1 + (legs ? ps->legsAnim : ps->torsoAnim);
		pose->flip = legs ? ps->legsFlip : ps->torsoFlip;
		pose->start = level.time;
	}
	if (!duration || pose->clip < 1 || pose->clip > MAX_TOTALANIMATIONS) {
		memset(pose, 0, sizeof(*pose));
		return;
	}
	// A hold extends the pose without restarting its playback.
	pose->duration = duration < 0 ? 0 : (int)Com_Clamp(1, 3600000,
		(float)(level.time - pose->start) + duration);
}

// Map-only points normally have no snapshot. Publish their coordinates
// only while the camera needs them. Several actors can share a point and
// the last one to look away releases it, regardless of entity order.
enum { MARK_UNUSED, MARK_VISIBLE, MARK_EXPIRE };
static byte jarSceneMarks[ENTITYNUM_MAX_NORMAL];

qboolean JAR_SceneTemporaryPoint(int n)
{
	return n >= 0 && n < ENTITYNUM_MAX_NORMAL && jarSceneMarks[n] ? qtrue : qfalse;
}

static void JAR_SceneShowMark(int n)
{
	gentity_t *point = &g_entities[n];
	if (!JAR_SceneActive())
		return;
	if (!jarSceneMarks[n]) {
		if (point->r.linked || point->r.contents || point->r.svFlags || point->client ||
			point->s.eType != ET_GENERAL || point->s.modelindex || !point->classname ||
			(Q_stricmp(point->classname, "info_notnull") && Q_stricmp(point->classname, "target_position")))
			return;
		point->r.svFlags |= SVF_BROADCAST;
		trap->LinkEntity((sharedEntity_t *)point);
	}
	jarSceneMarks[n] = MARK_VISIBLE;
}

static void JAR_SceneRetireMarks(qboolean all)
{
	int n;
	for (n = 0; n < level.num_entities; ++n) {
		if (!jarSceneMarks[n])
			continue;
		if (!all && jarSceneMarks[n] == MARK_VISIBLE) {
			jarSceneMarks[n] = MARK_EXPIRE;
			continue;
		}
		jarSceneMarks[n] = MARK_UNUSED;
		g_entities[n].r.svFlags &= ~SVF_BROADCAST;
		trap->UnlinkEntity((sharedEntity_t *)&g_entities[n]);
	}
}

static void JAR_SceneGaze(gentity_t *ent, int target)
{
	jarSceneActor_t *a;
	if (!JAR_ScenePerformer(ent))
		return;
	a = &jarActor[ent->s.number];
	a->gaze = target >= 0 && target < ENTITYNUM_WORLD && target != ent->s.number ? target + 1 : 0;
	a->gazeEpoch = a->gaze ? JAR_MP_EntityEpoch(target) : 0;
	if (!a->gaze && !(ent->client->ps.eFlags2 & EF2_HELD_BY_MONSTER))
		ent->client->ps.hasLookTarget = ent->s.hasLookTarget = qfalse;
}

static void JAR_SceneLimb(gentity_t *ent, jarScenePose_t *pose, qboolean legs, qboolean stop, qboolean finishBoth)
{
	playerState_t *ps = &ent->client->ps;
	int *stamp = legs ? &ent->s.apos.trTime : &ent->s.apos.trDuration;
	int left;
	qboolean expired;
	if (ent->s.apos.trType == TR_INTERPOLATE && *stamp < 0)
		*stamp = 0;
	if (!pose->clip)
		return;
	left = pose->duration - (level.time - pose->start);
	expired = pose->duration && left <= 0 ? qtrue : qfalse;
	if (!stop && (!expired || finishBoth)) {
		if (ent->s.apos.trType == TR_INTERPOLATE)
			*stamp = JAR_POSE_TIME(pose->start);
		if (legs) {
			ent->s.legsAnim = pose->clip - 1;
			ent->s.legsFlip = pose->flip;
		} else {
			ent->s.torsoAnim = pose->clip - 1;
			ent->s.torsoFlip = pose->flip;
		}
	}
	// SP leaves a non-solid cinematic actor placed inside the set on
	// the last frame. There is no ground pose to resume in that case.
	// Release the script timers now, retaining only the playback state.
	const int fixed = SFB_CINEMATIC | SFB_NOTSOLID | SFB_STARTINSOLID;
	if (expired && finishBoth && (ent->spawnflags & fixed) == fixed &&
		!(ent->r.contents & CONTENTS_BODY) && !ent->enemy && !ent->NPC->goalEntity &&
		ps->weapon == WP_NONE && !ps->m_iVehicleNum && VectorLengthSquared(ps->velocity) < 0.25f) {
		if (legs) {
			ps->legsAnim = ent->s.legsAnim;
			ps->legsTimer = 0;
		} else {
			ps->torsoAnim = ent->s.torsoAnim;
			ps->torsoTimer = 0;
		}
		return;
	}
	if (stop || expired) {
		if (legs && ps->legsAnim == pose->clip - 1)
			ps->legsTimer = 0;
		if (!legs && ps->torsoAnim == pose->clip - 1)
			ps->torsoTimer = 0;
		memset(pose, 0, sizeof(*pose));
		return;
	}
	if (legs) {
		ps->legsAnim = ent->s.legsAnim;
		ps->legsFlip = pose->flip;
		ps->legsTimer = pose->duration ? left : -1;
	} else {
		ps->torsoAnim = ent->s.torsoAnim;
		ps->torsoFlip = pose->flip;
		ps->torsoTimer = pose->duration ? left : -1;
	}
}

static void JAR_ScenePoseFrame(gentity_t *ent, jarSceneActor_t *actor)
{
	playerState_t *ps = &ent->client->ps;
	qboolean stop, finishBoth;
	int target;
	if (!actor->legs.clip && !actor->torso.clip && !actor->gaze &&
		ent->s.apos.trTime >= 0 && ent->s.apos.trDuration >= 0)
		return;
	stop = ent->health <= 0 || (ps->eFlags & (EF_DEAD | EF_RAG)) ||
		(ps->eFlags2 & EF2_HELD_BY_MONSTER) || (!JAR_SceneActive() && ent->enemy &&
		ent->NPC->behaviorState != BS_CINEMATIC) ? qtrue : qfalse;
	// PMove can resume a standing leg pose one tick before ICARUS issues
	// the next gesture. Keep the outgoing full-body pose in this snapshot
	// while letting both timers expire and the task complete normally.
	finishBoth = !stop && actor->legs.clip && actor->legs.clip == actor->torso.clip &&
		actor->legs.start == actor->torso.start && actor->legs.duration == actor->torso.duration &&
		JAR_SceneActive() ? qtrue : qfalse;
	JAR_SceneLimb(ent, &actor->legs, qtrue, stop, finishBoth);
	JAR_SceneLimb(ent, &actor->torso, qfalse, stop, finishBoth);
	if (!actor->gaze)
		return;
	target = actor->gaze - 1;
	if (stop || target >= level.num_entities || !g_entities[target].inuse ||
		actor->gazeEpoch != JAR_MP_EntityEpoch(target)) {
		JAR_SceneGaze(ent, -1);
		return;
	}
	JAR_SceneShowMark(target);
	ps->hasLookTarget = ent->s.hasLookTarget = qtrue;
	ps->lookTarget = ent->s.lookTarget = target;
}
