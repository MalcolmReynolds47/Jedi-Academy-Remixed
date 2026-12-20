// The motion bone follows the upper body in single-player. Synchronize
// both parts to the same server clock, even after a PVS change or restore.
static int CG_JARPoseStamp(const entityState_t *state, qboolean upper)
{
	int stamp = upper ? state->apos.trDuration : state->apos.trTime;
	return state->eType == ET_NPC && state->apos.trType == TR_INTERPOLATE && stamp < 0 ? stamp : 0;
}

static void CG_JARPlayPose(centity_t *cent, clientInfo_t *ci, lerpFrame_t *lf, qboolean upper)
{
	const animation_t *clip = lf->animation;
	const int n = cent->currentState.number;
	int flags, elapsed, first, end, blend;
	float frame, speed;
	const char *bone = upper && !cent->noLumbar ? "lower_lumbar" : "model_root";
	qboolean applied;
	if (!clip->numFrames || !clip->frameLerp || (upper && cent->noLumbar))
		return;
	elapsed = JAR_POSE_ELAPSED(cg.time, lf->sceneStamp);
	if (elapsed > 0x40000000)
		elapsed = 0; // The snapshot has arrived just ahead of the render clock.
	flags = clip->loopFrames == -1 ? BONE_ANIM_OVERRIDE_FREEZE : BONE_ANIM_OVERRIDE_LOOP;
	speed = 50.0f / clip->frameLerp;
	first = clip->firstFrame;
	end = first + clip->numFrames;
	blend = speed > 0 && elapsed < 100 ? 100 - elapsed : 0;
	if (blend)
		flags |= BONE_ANIM_BLEND;
	frame = (float)elapsed / abs(clip->frameLerp);
	if (clip->loopFrames != -1)
		frame = fmodf(frame, (float)clip->numFrames);
	else
		frame = Com_Clamp(0, clip->numFrames - 1, frame);
	if (speed < 0) {
		int tmp = first;
		first = end;
		end = tmp;
		frame = first - frame;
	} else {
		frame += first;
	}
	applied = trap->G2API_SetBoneAnim(cent->ghoul2, 0, bone, first, end, flags, speed, cg.time, frame, blend);
	if (upper && cent->localAnimIndex <= 1)
		trap->G2API_SetBoneAnim(cent->ghoul2, 0, "Motion", first, end, flags, speed, cg.time, frame, blend);
	lf->frame = (int)frame;
	if (upper) {
		ci->torsoAnim = lf->animationNumber;
		lf->animationTorsoSpeed = 1.0f;
	} else {
		ci->legsAnim = lf->animationNumber;
		lf->animationSpeed = 1.0f;
	}
	if (cg_debugAnim.integer < 0 || (cg_debugAnim.integer && cg_debugAnim.integer == n))
		trap->Print("JA:R pose %d %d %s %d %.2f %d %d\n", cg.time, n, bone, lf->animationNumber,
			frame, elapsed, applied);
}
