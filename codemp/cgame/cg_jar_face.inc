// Accent only a living humanoid face; inactive routes clear owned accents.
// Use the same five talking poses as single-player. The mixer returns
// -1 during silence inside a line and 0 once the channel has stopped.
static int CG_JARFacePose(clientInfo_t *ci, int volume)
{
	if (volume) {
		ci->facial_aux = cg.time + flrand(2000, 7000);
		return volume > 0 && volume <= 4 ? FACE_TALK0 + volume : FACE_TALK0;
	}
	if (ci->facial_aux < 0) {
		if (-ci->facial_aux >= cg.time)
			return ci->facialExpression;
		ci->facial_aux = cg.time + flrand(7000, 10000);
	} else if (ci->facial_aux < cg.time) {
		ci->facialExpression = FACE_ALERT + Q_irand(0, 2);
		ci->facial_aux = -(cg.time + 2000);
		return ci->facialExpression;
	}
	return -1;
}

// Single-player's speech gesture responds to a rise of more than two
// levels. Integrate once per rendered frame, even with multiple views.
static void CG_JARVoiceMotion(const centity_t *cent, clientInfo_t *ci, vec3_t look)
{
	int axis;
	if (ci->headBobTime != cg.time) {
		int volume = trap->S_GetVoiceVolume(cent->currentState.number);
		int change = volume - ci->lastVoiceVolume;
		float step = Com_Clamp(0, 1, cg.frametime / 150.0f);
		ci->headBobTime = cg.time;
		ci->lastVoiceVolume = volume;
		if (!volume) {
			VectorClear(ci->targetHeadBob);
			if (VectorLengthSquared(ci->headBobAngles) < 1.0f)
				VectorClear(ci->headBobAngles);
		} else if (change > 2) {
			for (axis = 0; axis < 3; ++axis) {
				ci->targetHeadBob[axis] = Com_Clamp(-7, 7, ci->targetHeadBob[axis] +
					Q_flrand(-(float)change, (float)change));
			}
		}
		for (axis = 0; axis < 3; ++axis)
			ci->headBobAngles[axis] += (ci->targetHeadBob[axis] - ci->headBobAngles[axis]) * step;
	}
	if (ci->lastVoiceVolume || VectorLengthSquared(ci->headBobAngles) > 0) {
		ci->lookTime = cg.time + 1000;
		VectorAdd(look, ci->headBobAngles, look);
	}
}

// A seated actor's feet and eyes can be on different sides of a step.
// Use the animated head on each end when available, including in closeups.
static qboolean CG_JARLookPoint(centity_t *cent, vec3_t out, vec3_t facing)
{
	const entityState_t *state = &cent->currentState;
	clientInfo_t *ci = state->eType == ET_NPC ? cent->npcClient :
		(state->eType == ET_PLAYER && state->number < MAX_CLIENTS ? &cgs.clientinfo[state->number] : NULL);
	mdxaBone_t head;
	vec3_t angles = {0, cent->lerpAngles[YAW], 0};
	// The spine already turns from the animated root toward the view.
	// Sampling the eyes in view space adds this turn a second time
	// when a cast member runs while watching another actor.
	if (state->eType == ET_NPC && cent->localAnimIndex <= 1 && CG_JARSceneFilming() &&
		fabsf(AngleDelta(cent->turAngles[YAW], cent->lerpAngles[YAW])) <= 60.01f)
		angles[YAW] = cent->turAngles[YAW];
	// Non-humanoid models may have the eyes as their first (zero) bolt.
	const qboolean attached = ci && (ci->bolt_eyes > 0 ||
		(cent->localAnimIndex > 1 && ci->bolt_eyes == 0 && ci->ghoul2Model == cent->ghoul2));
	const int bolt = !ci ? -1 : (attached ? ci->bolt_eyes : ci->bolt_head);
	if (bolt >= 0 && cent->ghoul2 &&
		trap->G2API_GetBoltMatrix(cent->ghoul2, 0, bolt, &head, angles, cent->lerpOrigin,
			cg.time, cgs.gameModels, cent->modelScale)) {
		BG_GiveMeVectorFromMatrix(&head, ORIGIN, out);
		if (facing && attached) {
			vec3_t forward;
			// Both MP renderers rotate a normal bolt matrix after
			// reconstruction. SP's negative Y is MP's positive X.
			// The rancor uses its own positive X, which becomes positive Y.
			BG_GiveMeVectorFromMatrix(&head, state->NPC_class == CLASS_RANCOR ? POSITIVE_Y : POSITIVE_X, forward);
			vectoangles(forward, facing);
		}
		return attached;
	}
	VectorCopy(cent->lerpOrigin, out);
	if (ci)
		out[2] += DEFAULT_VIEWHEIGHT;
	return qfalse;
}

static void CG_JARLookAt(centity_t *cent, centity_t *target, vec3_t look)
{
	vec3_t eyes, goal, facing;
	qboolean source = CG_JARLookPoint(cent, eyes, facing);
	CG_JARLookPoint(target, goal, NULL);
	VectorSubtract(goal, eyes, look);
	vectoangles(look, look);
	if (source && CG_JARSceneFilming()) {
		// A scripted pose may already turn the head. Single-player
		// measures the remaining turn from the eyes. The shared MP
		// neck solver will subtract body angles from this input.
		AnglesSubtract(look, facing, look);
		VectorAdd(look, cent->lerpAngles, look);
	}
}

// Match the debug playback cadence. The projected vertical position is
// relative to the center, with the screen edges at -1 and 1.
static void CG_JARSceneSample(centity_t *cent)
{
	const entityState_t *actor = &cent->currentState;
	if (cg_debugAnim.integer != -2 || actor->eType != ET_NPC || !CG_JARSceneFilming() ||
		cg.time / 250 == (cg.time - cg.frametime) / 250 || cg.refdef.fov_y <= 0)
		return;
	vec3_t eyes, delta, facing = {0};
	const qboolean attached = CG_JARLookPoint(cent, eyes, facing);
	VectorSubtract(eyes, cg.refdef.vieworg, delta);
	const float depth = DotProduct(delta, cg.refdef.viewaxis[0]);
	const float top = depth * tanf(cg.refdef.fov_y * M_PI / 360.0f);
	const float height = top > 0 ? DotProduct(delta, cg.refdef.viewaxis[2]) / top : -2;
	trap->Print("JA:R eyes %d %d %d %d %.2f %.2f %.2f %.2f %.2f %.2f %.3f\n",
		cg.time, actor->number, attached, actor->hasLookTarget ? actor->lookTarget : -1,
		eyes[0], eyes[1], eyes[2], AngleNormalize180(facing[PITCH]), AngleNormalize180(facing[YAW]),
		cg.refdef.fov_y, height);
}

static void CG_JAR_ApplyFace(centity_t*cent){
 trap->JAR_ApplyFace(cent->ghoul2,cent->currentState.number,cg.time,jar_facePreset.integer,jar_faceSensitivity.value,
  !cent->noFace&&cent->localAnimIndex<=1&&!cent->isRagging&&!(cent->currentState.eFlags&(EF_DEAD|EF_RAG)));
}
