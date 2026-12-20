// SPDX-License-Identifier: GPL-2.0-only
// The level timer pool stores borrowed string pointers. Restored names have
// level lifetime and deadlines are relative to the new server frame.
#include "g_jar_campaign_world_private.h"

int JAR_CW_Timers(jarCheckpointStream_t *s, gentity_t *ent, int *total, qboolean apply)
{
	gtimer_t *t;
	int n = 0, i;
	if (!s->src) {
		for (t = g_timers[ent->s.number]; t; t = t->next)
			if (++n > MAX_GTIMERS)
				return 0;
		JAR_CKPut(s, n);
		for (t = g_timers[ent->s.number]; t; t = t->next) {
			if (!VALIDSTRING(t->name))
				return 0;
			JAR_CKPutString(s, t->name, MAX_QPATH);
			JAR_CKPut(s, (int)((unsigned)t->time - (unsigned)level.time));
		}
	} else {
		n = JAR_CKCount(s, MAX_GTIMERS);
		if (apply)
			TIMER_Clear2(ent);
		for (i = 0; i < n; ++i) {
			char name[MAX_QPATH];
			int remaining;
			if (!JAR_CKGetString(s, name, sizeof(name)) || !name[0])
				return 0;
			remaining = JAR_CKGet(s);
			if (apply && s->ok) {
				t = TIMER_GetNew(ent->s.number, name);
				if (!t)
					return 0;
				t->name = G_NewString(name);
				t->time = (int)((unsigned)level.time + (unsigned)remaining);
			}
		}
	}
	*total += n;
	return s->ok && *total <= MAX_GTIMERS;
}
