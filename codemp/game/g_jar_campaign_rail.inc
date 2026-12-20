// Campaign scenery uses independent trajectories. It must never push the train,
// players or debris through a hull, or reserve a solid during prediction.
#define JAR_RAIL_COLUMNS 128
typedef struct {
	const char *name;
	int axis, side, sign, columns, start, next, period, attempts;
	float cell, along, across, distance, velocity;
	qboolean locked;
	int busy[JAR_RAIL_COLUMNS];
} jarRailTrack_t;
typedef struct {
	const char *name, *target;
	vec3_t mins, maxs;
	int start;
} jarRailLane_t;
typedef struct {
	gentity_t *entity;
	unsigned epoch;
	jarRailTrack_t *track;
	vec3_t offset;
	int first, last, width, length, start;
	qboolean centered, lane, active;
	byte heard[MAX_CLIENTS];
} jarRailMover_t;
static struct {
	jarRailTrack_t tracks[16];
	jarRailLane_t lanes[32];
	jarRailMover_t movers[256];
	int trackCount, laneCount, moverCount;
	qboolean ready;
} jarRail;

static jarRailTrack_t *JAR_RailTrack(const char *name) {
	int i;
	if (VALIDSTRING(name)) {
		for (i = 0; i < jarRail.trackCount; ++i)
			if (!Q_stricmp(jarRail.tracks[i].name, name)) return &jarRail.tracks[i];
	}
	return NULL;
}

qboolean JAR_CampaignRailLock(const char *trackName, qboolean locked) {
	jarRailTrack_t *track;
	if (!JAR_CampaignActive() || !(track = JAR_RailTrack(trackName))) return qfalse;
	// A cutscene can lock the center without popping existing scenery away.
	track->locked = locked;
	return qtrue;
}

static float JAR_RailSnap(float x, float cell) {
	float n = fabsf(x) / cell;
	float snapped = floorf(n) + ((n - floorf(n)) > 0.5f ? 1.0f : 0.0f);
	return (x < 0 ? -snapped : snapped) * cell;
}

static void JAR_SpawnRail(gentity_t *ent) {
	int delay, angle;
	ent->r.svFlags |= SVF_NOCLIENT;
	if (!VALIDSTRING(ent->model) || ent->model[0] != '*') return;
	trap->SetBrushModel((sharedEntity_t *)ent, ent->model);
	trap->UnlinkEntity((sharedEntity_t *)ent);
	ent->r.contents = ent->clipmask = 0;
	ent->r.bmodel = qfalse;
	G_SpawnInt("delay", "0", &delay);
	if (!Q_stricmp(ent->classname, "rail_track") && VALIDSTRING(ent->targetname)
		&& jarRail.trackCount < ARRAY_LEN(jarRail.tracks)) {
		jarRailTrack_t *t = &jarRail.tracks[jarRail.trackCount];
		angle = ((int)(AngleNormalize360(ent->s.angles[YAW]) + 45.0f) / 90) & 3;
		t->axis = angle & 1;
		t->side = 1 - t->axis;
		t->sign = (angle >= 2) ? -1 : 1;
		t->name = ent->targetname;
		G_SpawnFloat("radius", "512", &t->cell);
		if (!(ent->speed > 0 && ent->speed <= 100 && t->cell >= 1 && t->cell <= 65536)) return;
		t->period = (int)ceilf(1000.0f / ent->speed);
		t->velocity = ent->speed * t->cell;
		t->start = level.time + delay;
		t->attempts = ent->count > 0 ? Com_Clampi(1, 64, ent->count) : 3;
		t->distance = ent->r.maxs[t->axis] - ent->r.mins[t->axis];
		t->along = JAR_RailSnap(t->sign > 0 ? ent->r.mins[t->axis] : ent->r.maxs[t->axis], t->cell);
		t->across = JAR_RailSnap(ent->r.mins[t->side], t->cell);
		t->columns = (int)((JAR_RailSnap(ent->r.maxs[t->side], t->cell) - t->across) / t->cell);
		if (t->columns > 0 && t->columns <= JAR_RAIL_COLUMNS && t->distance > 0)
			++jarRail.trackCount;
	} else if (!Q_stricmp(ent->classname, "rail_lane") && VALIDSTRING(ent->targetname)
		&& jarRail.laneCount < ARRAY_LEN(jarRail.lanes)) {
		jarRailLane_t *lane = &jarRail.lanes[jarRail.laneCount++];
		lane->name = ent->targetname;
		lane->target = ent->target;
		lane->start = level.time + delay;
		VectorCopy(ent->r.mins, lane->mins);
		VectorCopy(ent->r.maxs, lane->maxs);
	} else if (!Q_stricmp(ent->classname, "rail_mover") && VALIDSTRING(ent->target)
		&& jarRail.moverCount < ARRAY_LEN(jarRail.movers)) {
		jarRailMover_t *m = &jarRail.movers[jarRail.moverCount++];
		m->entity = ent;
		m->epoch = JAR_MP_EntityEpoch(ent->s.number);
		m->centered = (ent->spawnflags & 1) ? qtrue : qfalse;
		VectorAdd(ent->r.mins, ent->r.maxs, m->offset);
		VectorScale(m->offset, 0.5f, m->offset);
		m->offset[2] = 0;
		// The renderer registers each inline *model under its BSP name.
		// ET_GENERAL keeps prediction and the server's pusher loop out of it.
		ent->s.eType = ET_GENERAL;
		ent->s.modelindex = G_ModelIndex(ent->model);
		ent->s.eFlags |= EF_NODRAW;
		G_SetAngles(ent, vec3_origin);
	} else trap->Print("Campaign rail: invalid or excessive %s\n", ent->classname);
}

static qboolean JAR_RailAlive(jarRailMover_t *m) {
	return m->entity->inuse && JAR_MP_EntityEpoch(m->entity->s.number) == m->epoch;
}

static void JAR_RailResolve(void) {
	int i, j;
	// The retail map places movers ahead of their tracks and lanes in the BSP.
	for (i = 0; i < jarRail.moverCount; ++i) {
		jarRailMover_t *m = &jarRail.movers[i];
		jarRailLane_t *lane = NULL;
		jarRailTrack_t *t;
		vec3_t size;
		if (!JAR_RailAlive(m)) continue;
		t = JAR_RailTrack(m->entity->target);
		for (j = 0; !t && j < jarRail.laneCount; ++j) {
			if (!Q_stricmp(jarRail.lanes[j].name, m->entity->target)) {
				lane = &jarRail.lanes[j];
				t = JAR_RailTrack(lane->target);
			}
		}
		if (!t) {
			trap->Print("Campaign rail: missing track %s\n", m->entity->target);
			continue;
		}
		m->track = t;
		m->lane = lane ? qtrue : qfalse;
		m->start = lane ? lane->start : t->start;
		m->first = lane ? Com_Clampi(0, t->columns - 1, (int)((JAR_RailSnap(lane->mins[t->side],
			t->cell) - t->across) / t->cell)) : 0;
		m->last = lane ? Com_Clampi(m->first + 1, t->columns, (int)((JAR_RailSnap(lane->maxs[t->side],
			t->cell) - t->across) / t->cell)) : t->columns;
		VectorSubtract(m->entity->r.maxs, m->entity->r.mins, size);
		m->width = Com_Clampi(1, m->last - m->first, 1 + (int)(size[t->side] / t->cell));
		m->length = 1 + (int)(size[t->axis] / t->cell);
	}
	jarRail.ready = qtrue;
}

static void JAR_RailInsert(jarRailTrack_t *t, jarRailMover_t *m) {
	int first, count, start, k, col, i;
	gentity_t *ent = m->entity;
	vec3_t pos = {0};
	if (m->active || m->start > level.time || (m->centered && t->locked) || !JAR_RailAlive(m)) return;
	first = m->first;
	count = m->last - first - m->width + 1;
	if (m->centered) {
		first += (count - 1) / 2;
		count = 1;
	}
	start = Q_irand(0, count - 1);
	for (k = 0; k < count; ++k) {
		col = first + ((start + k) % count);
		for (i = col; i < col + m->width; ++i) if (t->busy[i] > level.time) break;
		if (i != col + m->width) continue;
		// Same speed on a track, so keeping each occupied column reserved
		// until the rear clears the entry prevents overlaps at any tick rate.
		for (i = col; i < col + m->width; ++i) t->busy[i] = level.time + m->length * t->period;
		pos[t->axis] = t->along - t->sign * (m->length * 0.5f * t->cell) - m->offset[t->axis];
		pos[t->side] = t->across + (col + m->width * 0.5f) * t->cell - m->offset[t->side];
		if (m->centered) {
			pos[t->side] = t->across + (m->first + m->last) * 0.5f * t->cell - m->offset[t->side];
			if (fabsf(pos[t->side]) < t->cell * 0.5f) pos[t->side] = 0;
		}
		G_SetOrigin(ent, pos);
		ent->s.pos.trType = TR_LINEAR_STOP;
		ent->s.pos.trTime = level.time;
		ent->s.pos.trDuration = (int)ceilf(1000.0f * (t->distance + m->length * t->cell) / t->velocity);
		ent->s.pos.trDelta[t->axis] = t->sign * t->velocity;
		ent->s.eFlags &= ~EF_NODRAW;
		ent->s.eFlags ^= EF_TELEPORT_BIT;
		ent->r.svFlags = SVF_USE_CURRENT_ORIGIN | SVF_BROADCAST;
		memset(m->heard, 0, sizeof(m->heard));
		m->active = qtrue;
		break;
	}
}

static void JAR_RailPass(jarRailMover_t *m) {
	static const int small[] = {2,4,6,13,17}, medium[] = {1,3,14,15,16,18,19,20,21,26,27,28};
	static const int large[] = {5,10,11,12,22,23,29}, support[] = {7,8,9,24,25};
	int i;
	for (i = 0; i < level.maxclients; ++i) {
		gentity_t *listener = &g_entities[i], *event;
		vec3_t delta, pos;
		float d;
		int sound;
		if (m->heard[i] || !listener->inuse || !listener->client ||
			listener->client->pers.connected != CON_CONNECTED) continue;
		VectorAdd(m->entity->r.currentOrigin, m->offset, delta);
		VectorSubtract(delta, listener->r.currentOrigin, delta);
		delta[2] = 0;
		d = VectorNormalize(delta);
		if (m->centered && !m->lane) {
			if (d >= (m->length > 10 ? 3000 : 2500)) continue;
			sound = m->length > 10 ? 0 : support[Q_irand(0, ARRAY_LEN(support) - 1)];
			VectorCopy(listener->r.currentOrigin, pos);
			pos[2] += 50;
		} else {
			if (d >= 1500 || delta[m->track->axis] * m->track->sign <= -0.45f) continue;
			sound = m->length > 4 ? large[Q_irand(0, ARRAY_LEN(large) - 1)] :
				m->length > 2 ? medium[Q_irand(0, ARRAY_LEN(medium) - 1)] :
				small[Q_irand(0, ARRAY_LEN(small) - 1)];
			VectorMA(listener->r.currentOrigin, 0.6f * d * (d / 1500) * (d / 1500), delta, pos);
		}
		m->heard[i] = 1;
		event = G_TrySpawn();
		if (!event) continue;
		event->classname = "rail_pass";
		event->s.eType = ET_EVENTS + EV_GENERAL_SOUND;
		event->s.eventParm = G_SoundIndex(sound ? va("sound/effects/woosh%d", sound) : "sound/effects/whoosh_tunnel");
		event->s.saberEntityNum = CHAN_AUTO;
		event->eventTime = level.time;
		event->freeAfterEvent = qtrue;
		event->r.svFlags = SVF_SINGLECLIENT | SVF_BROADCAST;
		event->r.singleClient = i;
		G_SetOrigin(event, pos);
		trap->LinkEntity((sharedEntity_t *)event);
	}
}

static void JAR_RailFrame(void) {
	int i, j, count, indices[ARRAY_LEN(jarRail.movers)];
	if (!jarRail.moverCount) return;
	if (!jarRail.ready) JAR_RailResolve();
	for (i = 0; i < jarRail.trackCount; ++i) {
		jarRailTrack_t *t = &jarRail.tracks[i];
		if (level.time < t->next) continue;
		t->next = level.time + t->period;
		for (count = j = 0; j < jarRail.moverCount; ++j)
			if (jarRail.movers[j].track == t) indices[count++] = j;
		for (j = 0; count && j < t->attempts; ++j)
			JAR_RailInsert(t, &jarRail.movers[indices[Q_irand(0, count - 1)]]);
	}
	for (i = 0; i < jarRail.moverCount; ++i) {
		jarRailMover_t *m = &jarRail.movers[i];
		gentity_t *ent = m->entity;
		if (!m->active || !JAR_RailAlive(m)) continue;
		if (level.time - ent->s.pos.trTime >= ent->s.pos.trDuration) {
			ent->s.eFlags |= EF_NODRAW;
			ent->r.svFlags |= SVF_NOCLIENT;
			trap->UnlinkEntity((sharedEntity_t *)ent);
			m->active = qfalse;
			continue;
		}
		BG_EvaluateTrajectory(&ent->s.pos, level.time, ent->r.currentOrigin);
		trap->LinkEntity((sharedEntity_t *)ent);
		JAR_RailPass(m);
	}
}
