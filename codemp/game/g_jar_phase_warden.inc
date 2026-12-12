// Gaze-sensitive multiplayer hunter. Included by NPC.c after the ground movement helpers.
static qboolean NPC_RunPhaseWarden(void)
{
	gentity_t *warden = NPCS.NPC;
	gNPC_t *info = NPCS.NPCInfo;
	if (!warden->NPC_type || Q_stricmp(warden->NPC_type, "jar_phase_warden"))
		return qfalse;

	vec3_t chest;
	VectorCopy(warden->r.currentOrigin, chest);
	chest[2] += warden->client->ps.viewheight * 0.6f;
	gentity_t *quarry = NULL;
	float nearest = 2048.0f;
	qboolean watched = qfalse;
	for (int i = 0; i < level.maxclients; ++i)
	{
		gentity_t *player = &g_entities[i];
		if (!player->client || !NPC_ValidEnemy(player) || player->client->pers.connected != CON_CONNECTED ||
		    (player->client->ps.pm_flags & PMF_FOLLOW))
			continue;

		vec3_t eye, direction, forward;
		VectorCopy(player->client->ps.origin, eye);
		eye[2] += player->client->ps.viewheight;
		VectorSubtract(chest, eye, direction);
		float distance = VectorNormalize(direction);
		if (distance > 2048.0f)
			continue;

		AngleVectors(player->client->ps.viewangles, forward, NULL, NULL);
		qboolean inView = DotProduct(direction, forward) >= 0.81915f; // 35 degrees.
		if (!inView && distance >= nearest)
			continue;
		trace_t sight;
		trap->Trace(&sight, eye, NULL, NULL, chest, i, MASK_OPAQUE, qfalse, 0, 0);
		if (sight.startsolid || (sight.fraction < 1.0f && sight.entityNum != warden->s.number))
			continue;
		if (inView)
		{
			watched = qtrue;
			break;
		}
		quarry = player;
		nearest = distance;
	}

	if (watched)
	{
		if (!info->phaseLockUntil)
			G_Sound(warden, CHAN_BODY, G_SoundIndex("sound/movers/doors/forcefield_on.wav"));
		info->phaseLockUntil = level.time + 300;
	}
	if (info->phaseLockUntil > level.time)
	{
		// Leave falling, knockback and Physgun interactions to native movement.
		// Pulse briefly on observation. Preserve the native damage feedback timer.
		if ((level.time % 900) < 110 && NPCS.client->ps.powerups[PW_SHIELDHIT] < level.time + 100)
			NPCS.client->ps.powerups[PW_SHIELDHIT] = level.time + 100;
		info->attackHoldTime = 0;
		return qtrue;
	}
	if (info->phaseLockUntil)
	{
		info->phaseLockUntil = 0;
		G_Sound(warden, CHAN_BODY, G_SoundIndex("sound/movers/doors/forcefield_off.wav"));
	}
	if (!quarry)
		return qtrue;

	NPC_FaceEntity(quarry, qtrue);
	if (nearest <= 50.0f && !(info->scriptFlags & SCF_DONT_FIRE))
		NPCS.ucmd.buttons |= BUTTON_ATTACK;

	vec3_t heading;
	VectorSubtract(quarry->r.currentOrigin, warden->r.currentOrigin, heading);
	float height = fabsf(heading[2]);
	heading[2] = 0;
	if (!VectorNormalize(heading) || NPCS.client->ps.groundEntityNum == ENTITYNUM_NONE)
		return qtrue;

	// Close to actual punching range. Long-range avoidance steers away from
	// the victim's hull, so using it for the last step can make every punch miss.
	if (nearest < 96.0f && height < 18.0f)
		NPC_TacticalWalk(heading);
	else
		NPC_TacticalMove(heading, qtrue);
	return qtrue;
}
