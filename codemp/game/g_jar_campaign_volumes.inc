// SPDX-License-Identifier: GPL-2.0-only
// BSP triggers with different single-player and multiplayer spawn flags.
#include <stdio.h>

extern void hurt_use(gentity_t *self, gentity_t *other, gentity_t *activator);

static void JAR_MapVisible(gentity_t *self) {
	int i;
	vec3_t eye, dir, forward, mins = {-1,-1,-1}, maxs = {1,1,1};
	trace_t tr;
	self->nextthink = level.time + FRAMETIME * 2;
	if ((self->flags & FL_INACTIVE) || JAR_SceneActive()) return;
	for (i=0; i<level.maxclients; ++i) {
		gentity_t *p = g_entities + i;
		if (!JAR_CampaignPlayer(p)) continue;
		if ((self->spawnflags & 2) && !(p->client->ps.fd.forcePowersActive & (1 << FP_SEE))) continue;
		VectorCopy(p->client->ps.origin,eye);
		eye[2] += p->client->ps.viewheight;
		VectorSubtract(self->r.currentOrigin,eye,dir);
		if (VectorNormalize(dir) >= self->radius) continue;
		AngleVectors(p->client->ps.viewangles,forward,NULL,NULL);
		if (DotProduct(dir,forward) <= self->random || !trap->InPVS(self->r.currentOrigin,eye)) continue;
		if (!(self->spawnflags & 1)) {
			trap->Trace(&tr,eye,mins,maxs,self->r.currentOrigin,i,MASK_OPAQUE,qfalse,0,0);
			if (tr.startsolid || tr.allsolid || tr.fraction < 1) continue;
		}
		// Leave an inert authored slot for checkpoint replay. Only one
		// party member needs to see the mechanism for it to activate.
		self->think = NULL;
		self->nextthink = 0;
		self->flags |= FL_INACTIVE;
		trap->UnlinkEntity((sharedEntity_t *)self);
		G_UseTargets(self,p);
		return;
	}
}

static void JAR_MapSpawnVisible(gentity_t *self) {
	float fov;
	G_SpawnFloat("fov","0",&fov);
	self->random = fov > 0 ? 1.0f - fov / 90.0f : 0.7f;
	if (self->radius <= 0) self->radius = 512;
	if (self->spawnflags & 128) self->flags |= FL_INACTIVE;
	self->r.svFlags |= SVF_NOCLIENT;
	G_SetOrigin(self,self->s.origin);
	trap->LinkEntity((sharedEntity_t *)self);
	self->think = JAR_MapVisible;
	self->nextthink = level.time + FRAMETIME * 2;
}

// The native MP timer belongs to the whole volume. Keep a delivered mask
// for the current interval so the first player does not block teammates.
// Neither mask nor timestamp survives beyond the next interval.
static qboolean JAR_MapInterval(gentity_t *self, gentity_t *other, int interval) {
	const int n = other->s.number;
	const unsigned bit = n >= 0 && n < MAX_CLIENTS ? 1u << n : 0;
	if (self->timestamp <= level.time) {
		self->timestamp = level.time + interval;
		self->aimDebounceTime = level.time;
		self->genericValue13 = self->genericValue14 = 0;
	}
	if (bit) {
		if ((unsigned)self->genericValue13 & bit) return qfalse;
		self->genericValue13 = (int)((unsigned)self->genericValue13 | bit);
	} else {
		if (self->genericValue14 && (!(self->spawnflags & 2048) || self->aimDebounceTime != level.time))
			return qfalse;
		self->genericValue14 = 1;
	}
	return qtrue;
}

static void JAR_MapPush(gentity_t *self, gentity_t *other, trace_t *trace) {
	vec3_t v;
	if (!other || !other->client || other->client->ps.pm_type != PM_NORMAL ||
		(self->flags & FL_INACTIVE)) return;
	if ((self->spawnflags & 1) && !JAR_CampaignPlayer(other)) return;
	if ((self->spawnflags & 8) && !other->NPC) return;
	if ((self->spawnflags & 32) && other->client->ps.groundEntityNum == ENTITYNUM_NONE) return;
	if (self->wait > 0 && !JAR_MapInterval(self,other,(int)self->wait)) return;
	// With RELATIVE the network vector is a destination, even without
	// LINEAR. Treating it as velocity throws riders thousands of units.
	if (self->spawnflags & 16) {
		VectorSubtract(self->s.origin2,other->client->ps.origin,v);
		// The Bast shaft needs the native LINEAR speed. Its 550-unit
		// brush value, also stored in earlier saves, strands riders.
		const float speed = (self->spawnflags & 4) && !Q_stricmp(level.mapname,"maps/vjun2.bsp")
			? 1000.0f : self->speed;
		if (speed) {
			VectorNormalize(v);
			VectorScale(v,speed,v);
		}
	} else if (self->spawnflags & 4) {
		VectorScale(self->s.origin2,self->speed,v);
	} else {
		VectorCopy(self->s.origin2,v);
	}
	VectorCopy(v,other->client->ps.velocity);
	if (v[2] > 0) other->client->ps.fd.forceJumpZStart = other->client->ps.origin[2];
	if (self->wait < 0) self->touch = NULL;
}

// Each rail tracks its own exposure for each campaign character. Native
// timers survive a checkpoint as relative times, even if the seat changes.
// TIMER_Set borrows the names, so keep them alive for the entire level.
static qboolean JAR_MapExposure(gentity_t *self, const gentity_t *other, int interval, unsigned *age) {
	static char begin[JAR_CS_RECORDS][20], tick[JAR_CS_RECORDS][20];
	const int n = JAR_CampaignRecord(other);
	if (n < 0 || n >= JAR_CS_RECORDS) return qfalse;
	if (!begin[n][0]) {
		snprintf(begin[n],sizeof(begin[n]),"jarHurtStart%d",n);
		snprintf(tick[n],sizeof(tick[n]),"jarHurtTick%d",n);
	}
	const unsigned now = (unsigned)level.time;
	const qboolean fresh = !TIMER_Exists(self,tick[n]);
	const unsigned gap = now - (unsigned)TIMER_Get(self,tick[n]);
	*age = 0;
	// Older checkpoints only know which seats were served in the current
	// interval. Honor that cooldown without inheriting another person's ramp.
	if (fresh && self->timestamp > level.time && ((unsigned)self->genericValue13 & (1u << other->s.number)))
		return qtrue;
	if (!fresh && gap < (unsigned)interval) return qtrue;
	if (fresh || gap > 2u*(unsigned)interval || !TIMER_Exists(self,begin[n]))
		TIMER_Set(self,begin[n],0);
	TIMER_Set(self,tick[n],0);
	// Retain the regular volume cooldown if the level timer pool is full.
	if (!TIMER_Exists(self,tick[n]) || !TIMER_Exists(self,begin[n])) return qfalse;
	*age = now - (unsigned)TIMER_Get(self,begin[n]);
	return qtrue;
}

static void JAR_MapHurt(gentity_t *self, gentity_t *other, trace_t *trace) {
	int damage, flags, mod, interval;
	unsigned age = 0;
	if (!other || !other->takedamage || (self->flags & FL_INACTIVE)) return;
	if ((self->spawnflags & 2) && !JAR_CampaignPlayer(other)) return;
	if (VALIDSTRING(self->NPC_targetname) && (!VALIDSTRING(other->script_targetname) ||
		Q_stricmp(self->NPC_targetname,other->script_targetname))) return;
	interval = self->wait > 0 ? (int)self->wait : FRAMETIME;
	if (self->delay <= 0 || !JAR_MapExposure(self,other,interval,&age)) {
		if (!JAR_MapInterval(self,other,interval)) return;
		if (self->delay > 0) {
			if (!self->attackDebounceTime || level.time - self->attackDebounceTime > 2 * interval)
				self->painDebounceTime = level.time;
			self->attackDebounceTime = level.time;
			age = (unsigned)level.time - (unsigned)self->painDebounceTime;
		}
	}
	damage = self->damage;
	if (self->delay > 0 && age < (unsigned)self->delay)
		damage = (int)((double)damage * age / self->delay);
	if (damage <= 0) return;
	if (self->wait < 0) self->touch = NULL;
	if ((self->spawnflags & 64) && other->client) other->client->ps.electrifyTime = level.time + 1000;
	if (!(self->spawnflags & 4) && self->noise_index)
		G_Sound(other,CHAN_AUTO,self->noise_index);
	flags = (self->spawnflags & 8) ? DAMAGE_NO_PROTECTION : 0;
	mod = MOD_TRIGGER_HURT;
	if (self->spawnflags & 32) {
		flags |= DAMAGE_NO_ARMOR;
		mod = MOD_FALLING;
	}
	G_Damage(other,self,self,NULL,NULL,damage,flags,mod);
}

static void JAR_MapSpawnHurt(gentity_t *self) {
	char *noise;
	SP_trigger_hurt(self);
	self->touch = JAR_MapHurt;
	self->use = VALIDSTRING(self->targetname) ? hurt_use : NULL;
	self->noise_index = 0;
	if (G_SpawnString("noise","",&noise) && VALIDSTRING(noise)) self->noise_index = G_SoundIndex(noise);
	if (self->wait > 0) self->wait *= 1000;
	self->delay = JAR_MapDelay();
}

static void JAR_MapSpawnPush(gentity_t *self) {
	float speed = self->speed;
	SP_trigger_push(self);
	// The client predictor only understands a conventional MP jump pad.
	// Let the authoritative server handle roles, grounding and conveyors.
	self->r.svFlags |= SVF_NOCLIENT;
	self->touch = JAR_MapPush;
	self->speed = speed != 0 ? speed : ((self->spawnflags & 4) ? 1000.0f : 0.0f);
	if (self->wait > 0) self->wait *= 1000;
}
