// SPDX-License-Identifier: GPL-2.0-only
// Both players and NPCs own tracked sounds. Their slots can be recycled for
// unrelated entities as soon as the previous sound is stopped.
static gentity_t *G_DetachSoundTracker( gentity_t *owner, int channel ) {
	int slot;
	gentity_t *tracker;

	if ( !owner || !owner->client || channel <= TRACK_CHANNEL_NONE || channel >= NUM_TRACK_CHANNELS ) {
		return NULL;
	}

	slot = owner->client->ps.fd.killSoundEntIndex[channel - TRACK_CHANNEL_NONE];
	owner->client->ps.fd.killSoundEntIndex[channel - TRACK_CHANNEL_NONE] = 0;
	if ( slot < MAX_CLIENTS || slot >= level.num_entities || slot == owner->s.number ) {
		return NULL;
	}

	tracker = &g_entities[slot];
	if ( !tracker->inuse || !(tracker->s.eFlags & EF_SOUNDTRACKER) ||
		tracker->s.trickedentindex != owner->s.number || tracker->s.saberEntityNum != channel ) {
		return NULL;
	}
	return tracker;
}

// A missing tracker is represented by zero. Muting that entity directly
// would stop the first player's voice and looping audio.
void G_MuteTrackedSound( gentity_t *owner, int channel ) {
	gentity_t *tracker = G_DetachSoundTracker(owner, channel);
	if ( tracker ) {
		G_MuteSound(tracker->s.number, CHAN_VOICE);
	}
}

static void G_FreeOwnedSounds( gentity_t *ed ) {
	for ( int i = TRACK_CHANNEL_1; i < NUM_TRACK_CHANNELS; i++ ) {
		gentity_t *tracker = G_DetachSoundTracker(ed, i);
		if ( tracker ) {
			G_FreeEntity(tracker);
		}
	}
}

static void G_UnlinkSoundTracker( gentity_t *ed ) {
	const int owner = ed->s.trickedentindex;
	const int channel = ed->s.saberEntityNum;
	if ( owner >= 0 && owner < level.num_entities && g_entities[owner].inuse && g_entities[owner].client &&
		channel > TRACK_CHANNEL_NONE && channel < NUM_TRACK_CHANNELS ) {
		int *slot = &g_entities[owner].client->ps.fd.killSoundEntIndex[channel - TRACK_CHANNEL_NONE];
		if ( *slot == ed->s.number ) {
			*slot = 0;
		}
	}
}
