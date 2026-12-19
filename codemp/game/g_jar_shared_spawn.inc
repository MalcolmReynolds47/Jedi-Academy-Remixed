// Shared Sandbox and co-op starts. GPL-2.0-only.
// A stock SP map often has a single start. Never use another player or
// NPC as a disposable blocker when the next member of the party arrives.
static qboolean JAR_StartSpace(const gentity_t *player, const vec3_t at)
{
	trace_t occupied;
	trap->Trace(&occupied,at,playerMins,playerMaxs,at,player->s.number,
	            MASK_PLAYERSOLID,qfalse,0,0);
	if (occupied.startsolid || occupied.allsolid) return qfalse;
	// Ghosted/temporarily non-solid players still own their standing space.
	for (int i=0; i<level.maxclients; ++i) {
		const gentity_t *other = &g_entities[i];
		if (other == player || !other->inuse || !other->client ||
		    other->client->pers.connected != CON_CONNECTED ||
		    other->client->sess.sessionTeam == TEAM_SPECTATOR || other->health <= 0) continue;
		const float *origin = other->client->ps.origin;
		if (fabsf(origin[0]-at[0]) < 32 && fabsf(origin[1]-at[1]) < 32 &&
		    fabsf(origin[2]-at[2]) < playerMaxs[2]-playerMins[2]) return qfalse;
	}
	return !(trap->PointContents(at,player->s.number) & (CONTENTS_LAVA|CONTENTS_SLIME|CONTENTS_SOLID));
}

static qboolean JAR_SharedStart(gentity_t *player, vec3_t origin, float yaw)
{
	if (JAR_StartSpace(player,origin)) return qtrue;
	// Check a small ring next to the authored start first. Accept a floor
	// only on this side of any solid wall, with room for a standing player.
	for (int ring=1; ring<=8; ++ring) {
		for (int i=0; i<8*ring; ++i) {
			float angle = DEG2RAD(yaw+90+i*45.0f/ring);
			vec3_t top, bottom;
			trace_t tr;
			VectorCopy(origin,top);
			top[0] += cosf(angle)*48*ring;
			top[1] += sinf(angle)*48*ring;
			top[2] += STEPSIZE;
			trap->Trace(&tr,origin,NULL,NULL,top,player->s.number,
			            MASK_PLAYERSOLID & ~CONTENTS_BODY,qfalse,0,0);
			if (tr.startsolid || tr.fraction < 1) continue;
			VectorCopy(top,bottom);
			bottom[2] -= 112;
			trap->Trace(&tr,top,playerMins,playerMaxs,bottom,player->s.number,
			            MASK_PLAYERSOLID,qfalse,0,0);
			if (tr.startsolid || tr.allsolid || tr.fraction >= 1 || tr.plane.normal[2] < .7f ||
			    (tr.entityNum < ENTITYNUM_WORLD && g_entities[tr.entityNum].client)) continue;
			tr.endpos[2] += .25f;
			if (!JAR_StartSpace(player,tr.endpos)) continue;
			VectorCopy(tr.endpos,origin);
			return qtrue;
		}
	}
	return qfalse;
}
