// Native model-specific surface replication. GPL-2.0-only.
static const char *NPC_SurfaceName(const gentity_t *ent, int index)
{
	if (ent->client && ent->client->NPC_class == CLASS_GALAKMECH)
		return JAR_GalakSurfaceName(index);
	if (index == 12 && ent->client && ent->client->NPC_class == CLASS_ASSASSIN_DROID)
		return "force_shield_off";
	return bgToggleableSurfaces[index];
}

// A checkpoint restores the network masks onto a freshly spawned model.
// Collision traces and AI decisions must see the same surfaces as clients.
void NPC_RestoreSurfaces(gentity_t *ent)
{
	if (!ent->ghoul2 || !(ent->s.surfacesOff | ent->s.surfacesOn))
		return;
	for (int i = 0; i < BG_NUM_TOGGLEABLE_SURFACES; ++i)
	{
		const char *name = NPC_SurfaceName(ent, i);
		if (!name) break;
		if (ent->s.surfacesOff & (1u << i))
			trap->G2API_SetSurfaceOnOff(ent->ghoul2, name, TURN_OFF);
		else if (ent->s.surfacesOn & (1u << i))
			trap->G2API_SetSurfaceOnOff(ent->ghoul2, name, TURN_ON);
	}
}

void NPC_SetSurfaceOnOff(gentity_t *ent, const char *surfaceName, int surfaceFlags)
{
	int i = 0;
	const char *surface;
	qboolean foundIt = qfalse;

	while (i < BG_NUM_TOGGLEABLE_SURFACES && (surface = NPC_SurfaceName(ent, i)) != NULL)
	{
		if (!Q_stricmp(surfaceName, surface))
		{ //got it
			foundIt = qtrue;
			break;
		}
		i++;
	}

	if (!foundIt)
	{
		Com_Printf("WARNING: Tried to toggle NPC surface that isn't in toggleable surface list (%s)\n", surfaceName);
		return;
	}

	if (surfaceFlags == TURN_ON)
	{ //Make sure the entitystate values reflect this surface as on now.
		ent->s.surfacesOn |= (1 << i);
		ent->s.surfacesOff &= ~(1 << i);
	}
	else
	{ //Otherwise make sure they're off.
		ent->s.surfacesOn &= ~(1 << i);
		ent->s.surfacesOff |= (1 << i);
	}

	if (!ent->ghoul2)
	{
		return;
	}

	trap->G2API_SetSurfaceOnOff(ent->ghoul2, surfaceName, surfaceFlags);
}
