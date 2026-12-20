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
			// Derive the gesture locally without consuming gameplay RNG.
			unsigned seed = (unsigned)(cg.time / 50) ^ ((unsigned)cent->currentState.number << 16);
			for (axis = 0; axis < 3; ++axis) {
				seed = seed * 1664525u + 1013904223u;
				ci->targetHeadBob[axis] = Com_Clamp(-7, 7, ci->targetHeadBob[axis] +
					((seed >> 16) / 32767.5f - 1.0f) * change);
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
static void CG_JARLookPoint(centity_t *cent, vec3_t out)
{
	const entityState_t *state = &cent->currentState;
	clientInfo_t *ci = state->eType == ET_NPC ? cent->npcClient :
		(state->eType == ET_PLAYER && state->number < MAX_CLIENTS ? &cgs.clientinfo[state->number] : NULL);
	mdxaBone_t head;
	vec3_t angles = {0, cent->lerpAngles[YAW], 0};
	if (ci && ci->bolt_head >= 0 && cent->ghoul2 && cent->localAnimIndex <= 1 &&
		trap->G2API_GetBoltMatrix(cent->ghoul2, 0, ci->bolt_head, &head, angles, cent->lerpOrigin,
			cg.time, cgs.gameModels, cent->modelScale)) {
		BG_GiveMeVectorFromMatrix(&head, ORIGIN, out);
		return;
	}
	VectorCopy(cent->lerpOrigin, out);
	if (ci)
		out[2] += DEFAULT_VIEWHEIGHT;
}

static void CG_JAR_ApplyFace(centity_t*cent){
 trap->JAR_ApplyFace(cent->ghoul2,cent->currentState.number,cg.time,jar_facePreset.integer,jar_faceSensitivity.value,
  !cent->noFace&&cent->localAnimIndex<=1&&!cent->isRagging&&!(cent->currentState.eFlags&(EF_DEAD|EF_RAG)));
}
