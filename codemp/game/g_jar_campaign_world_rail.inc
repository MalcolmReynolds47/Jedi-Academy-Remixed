// SPDX-License-Identifier: GPL-2.0-only
// Retain track occupancy and moving scenery. The BSP recreates track and
// lane geometry, names, links and epochs. Operator cameras are transient.

void JAR_CW_CloseMonitors(void)
{
	int i;
	for (i = 0; i < MAX_CLIENTS; ++i)
		if (jarMonitors[i].camera)
			JAR_ReleaseMonitor(i, qfalse);
}

static void JAR_CW_RailClock(jarCheckpointStream_t *s, int *time, unsigned offset, qboolean apply)
{
	if (s->src) {
		int stamp = JAR_CKGet(s);
		if (apply)
			*time = (int)((unsigned)stamp + offset);
	} else {
		JAR_CKPut(s, *time);
	}
}

int JAR_CW_Rails(jarCheckpointStream_t *s, const int *slots, unsigned offset, qboolean apply)
{
	int i, j;
	if (!s->src) {
		JAR_CKPut(s, jarRail.trackCount);
		JAR_CKPut(s, jarRail.laneCount);
		JAR_CKPut(s, jarRail.moverCount);
	} else {
		if (JAR_CKGet(s) != jarRail.trackCount || JAR_CKGet(s) != jarRail.laneCount ||
			JAR_CKGet(s) != jarRail.moverCount)
			return 0;
		if (apply && jarRail.moverCount && !jarRail.ready)
			JAR_RailResolve();
	}
	for (i = 0; i < jarRail.trackCount; ++i) {
		jarRailTrack_t *track = &jarRail.tracks[i];
		if (s->src) {
			int locked = JAR_CKCount(s, 1);
			if (apply)
				track->locked = (qboolean)locked;
		} else {
			JAR_CKPut(s, track->locked);
		}
		JAR_CW_RailClock(s, &track->start, offset, apply);
		JAR_CW_RailClock(s, &track->next, offset, apply);
		for (j = 0; j < JAR_RAIL_COLUMNS; ++j)
			JAR_CW_RailClock(s, &track->busy[j], offset, apply);
	}
	for (i = 0; i < jarRail.laneCount; ++i)
		JAR_CW_RailClock(s, &jarRail.lanes[i].start, offset, apply);
	for (i = 0; i < jarRail.moverCount; ++i) {
		jarRailMover_t *m = &jarRail.movers[i];
		if (s->src) {
			int old = JAR_CKGet(s);
			int active = JAR_CKCount(s, 1);
			const unsigned char *heard = JAR_CKRead(s, MAX_CLIENTS);
			if (!heard || old < -1 || old >= ENTITYNUM_WORLD ||
				(old != -1 && (!JAR_RailAlive(m) || slots[old] != m->entity->s.number)))
				return 0;
			if (apply) {
				m->active = old >= 0 && active ? qtrue : qfalse;
				memset(m->heard, 0, sizeof(m->heard));
				for (j = 0; j < MAX_CLIENTS; ++j)
					if (slots[j] >= 0 && slots[j] < MAX_CLIENTS)
						m->heard[slots[j]] = heard[j] ? 1 : 0;
			}
		} else {
			JAR_CKPut(s, JAR_RailAlive(m) ? m->entity->s.number : -1);
			JAR_CKPut(s, m->active);
			JAR_CKWrite(s, m->heard, MAX_CLIENTS);
		}
		JAR_CW_RailClock(s, &m->start, offset, apply);
	}
	return s->ok;
}
