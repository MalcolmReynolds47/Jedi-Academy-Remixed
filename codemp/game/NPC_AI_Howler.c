/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#include "b_local.h"

// Port of the creature behavior in code/game/AI_Howler.cpp. Use MP
// collision, player factions and animation timers for all contact.
#define MIN_DISTANCE 54
#define MAX_DISTANCE 128
#define HOWLER_RETREAT_DIST 300
#define HOWLER_PANIC_HEALTH 10

enum { HOWLER_CLEAR, HOWLER_WAIT, HOWLER_FLEE, HOWLER_BERSERK };
extern qboolean PM_InKnockDown(playerState_t *ps);

void NPC_Howler_Precache(void)
{
	G_EffectIndex("howler/sonic");
	G_SoundIndex("sound/chars/howler/howl.mp3");
	for (int i = 1; i <= 2; ++i)
		G_SoundIndex(va("sound/chars/howler/idle_hiss%d.mp3", i));
	for (int i = 1; i <= 5; ++i)
	{
		G_SoundIndex(va("sound/chars/howler/howl_talk%d.mp3", i));
		G_SoundIndex(va("sound/chars/howler/howl_yell%d.mp3", i));
	}
}

static void Howler_Voice(gentity_t *self)
{
	if (!TIMER_Done(self, "speaking"))
		return;
	const int state = self->NPC->localState;
	const char *line;
	if (!TIMER_Done(self, "standing") || !TIMER_Done(self, "retreating") ||
		(!self->enemy && !Q_irand(0, 3)))
		line = va("sound/chars/howler/idle_hiss%d.mp3", Q_irand(1, 2));
	else if (!self->enemy || !TIMER_Done(self, "walking") || state == HOWLER_FLEE)
		line = va("sound/chars/howler/howl_talk%d.mp3", Q_irand(1, 5));
	else
		line = va("sound/chars/howler/howl_yell%d.mp3", Q_irand(1, 5));
	G_Sound(self, CHAN_VOICE, G_SoundIndex(line));
	const qboolean urgent = state == HOWLER_BERSERK || state == HOWLER_FLEE;
	TIMER_Set(self, "speaking", !self->enemy ? Q_irand(4000, 12000) :
		urgent ? Q_irand(1000, 4000) : Q_irand(3000, 8000));
}

static qboolean Howler_Bolt(gentity_t *self, int bolt, vec3_t point)
{
	mdxaBone_t matrix;
	vec3_t angles = {0, self->client->ps.viewangles[YAW], 0};
	if (!self->ghoul2 || self->client->renderInfo.lastG2 != self->ghoul2 || bolt < 0 ||
		!trap->G2API_GetBoltMatrix(self->ghoul2, 0, bolt, &matrix, angles,
			self->r.currentOrigin, level.time, NULL, self->modelScale))
		return qfalse;
	BG_GiveMeVectorFromMatrix(&matrix, ORIGIN, point);
	return qtrue;
}

static qboolean Howler_Victim(gentity_t *victim)
{
	return victim && victim->client && victim->client->NPC_class != CLASS_HOWLER &&
		!(victim->flags & FL_DONT_SHOOT) && victim->takedamage && NPC_ValidEnemy(victim);
}

static void Howler_Strike(gentity_t *self, int damage, qboolean tongue)
{
	vec3_t start, end, dir;
	trace_t hit;
	if (tongue)
	{
		renderInfo_t *rig = &self->client->renderInfo;
		if (!Howler_Bolt(self, rig->handLBolt, start) || !Howler_Bolt(self, rig->handRBolt, end))
			return;
		VectorSubtract(end, start, dir);
		if (VectorNormalize(dir) < 1)
			return;
		VectorMA(end, 16, dir, end);
	}
	else
	{
		VectorCopy(self->r.currentOrigin, start);
		AngleVectors(self->client->ps.viewangles, dir, NULL, NULL);
		VectorMA(start, MIN_DISTANCE * 2, dir, end);
	}
	trap->Trace(&hit, start, NULL, NULL, end, self->s.number, MASK_SHOT, qfalse, 0, 0);
	if (hit.entityNum >= ENTITYNUM_WORLD || !Howler_Victim(&g_entities[hit.entityNum]))
		return;
	G_Damage(&g_entities[hit.entityNum], self, self, dir, hit.endpos, damage, DAMAGE_NO_KNOCKBACK, MOD_MELEE);
}

static void Howler_SonicPain(gentity_t *victim)
{
	playerState_t *ps = &victim->client->ps;
	if (victim->health <= 0 || victim->client->NPC_class == CLASS_RANCOR ||
		victim->client->NPC_class == CLASS_ATST || ps->m_iVehicleNum ||
		ps->saberLockTime > level.time || PM_InKnockDown(ps) ||
		!BG_HasAnimation(victim->localAnimIndex, BOTH_SONICPAIN_START))
		return;
	const qboolean reacting = ps->torsoAnim == BOTH_SONICPAIN_START || ps->torsoAnim == BOTH_SONICPAIN_HOLD;
	if (reacting && ps->torsoTimer > 100)
		return;
	const int anim = reacting ? BOTH_SONICPAIN_HOLD : BOTH_SONICPAIN_START;
	NPC_SetAnim(victim, SETANIM_LEGS, anim, SETANIM_FLAG_NORMAL);
	NPC_SetAnim(victim, SETANIM_TORSO, anim, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD | SETANIM_FLAG_RESTART);
	if (ps->torsoAnim == anim)
	{
		ps->torsoTimer += 100;
		ps->weaponTime = ps->torsoTimer;
	}
}

static void Howler_Howl(gentity_t *self)
{
	const float radius = (self->spawnflags & 1) ? 256 : 128;
	vec3_t mouth, mins, maxs;
	if (!Howler_Bolt(self, self->client->renderInfo.handLBolt, mouth))
		VectorCopy(self->r.currentOrigin, mouth);

	if (!self->count)
	{
		vec3_t forward;
		AngleVectors(self->client->ps.viewangles, forward, NULL, NULL);
		G_PlayEffectID(G_EffectIndex("howler/sonic"), mouth, forward);
		G_Sound(self, CHAN_VOICE, G_SoundIndex("sound/chars/howler/howl.mp3"));
		AddSoundEvent(self, self->r.currentOrigin, 512, AEL_DANGER, qfalse);
		self->count = 1;
	}
	for (int i = 0; i < 3; ++i)
	{
		mins[i] = mouth[i] - radius;
		maxs[i] = mouth[i] + radius;
	}
	// Deal with each exposed character, including late joiners. A wall
	// between the mouth and a listener blocks the pulse.
	int nearby[MAX_GENTITIES];
	const int count = trap->EntitiesInBox(mins, maxs, nearby, ARRAY_LEN(nearby));
	for (int i = 0; i < count; ++i)
	{
		gentity_t *victim = &g_entities[nearby[i]];
		if (!Howler_Victim(victim))
			continue;
		const float distance = DistanceSquared(mouth, victim->r.currentOrigin);
		if (distance > radius * radius || !NPC_ClearLOS3(mouth, victim))
			continue;
		if (distance < radius * radius * .25f && Q_irand(0, Com_Clampi(0, 3, g_npcspskill.integer)))
			G_Damage(victim, self, self, NULL, mouth, 1, DAMAGE_NO_KNOCKBACK, MOD_MELEE);
		if (victim->inuse && victim->client)
			Howler_SonicPain(victim);
	}
}

static void Howler_Contact(gentity_t *self)
{
	const playerState_t *ps = &self->client->ps;
	const int left = ps->legsTimer;
	const int elapsed = BG_AnimLength(self->localAnimIndex, (animNumber_t)ps->legsAnim) - left;
	const int damage = self->NPC->localState == HOWLER_BERSERK ? 5 : 2;
	if (self->NPC->scriptFlags & SCF_DONT_FIRE)
		return;
	switch (ps->legsAnim)
	{
	case BOTH_ATTACK1:
	case BOTH_MELEE1:
		if (elapsed >= 800 && left > 650)
			Howler_Strike(self, damage, qfalse);
		break;
	case BOTH_ATTACK2:
	case BOTH_MELEE2:
		if (elapsed >= 550 && left > 350)
			Howler_Strike(self, damage, qtrue);
		break;
	case BOTH_GESTURE1:
		if (elapsed >= 950 && left > 1800)
			Howler_Howl(self);
		break;
	default:
		if (left > 0)
			TIMER_Remove(self, "attacking");
		break;
	}
}

static void Howler_Attack(gentity_t *self, float distance, qboolean opening)
{
	playerState_t *ps = &self->client->ps;
	if (self->NPC->scriptFlags & SCF_DONT_FIRE)
		return;
	int anim = BOTH_GESTURE1;
	if (distance <= MIN_DISTANCE && self->enemy && self->enemy->client &&
		PM_InKnockDown(&self->enemy->client->ps))
		anim = BOTH_ATTACK2;
	else if (!opening && Q_irand(0, 4))
	{
		if (distance > MIN_DISTANCE && Q_irand(0, 1))
		{
			vec3_t forward, yaw = {0, ps->viewangles[YAW], 0};
			AngleVectors(yaw, forward, NULL, NULL);
			VectorScale(forward, distance * 3, ps->velocity);
			ps->velocity[2] = 200;
			ps->groundEntityNum = ENTITYNUM_NONE;
			anim = BOTH_ATTACK1;
		}
		else
			anim = BOTH_ATTACK2;
	}
	self->count = 0;
	NPC_SetAnim(self, SETANIM_BOTH, anim, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD | SETANIM_FLAG_RESTART);
	const int pause = self->NPC->localState == HOWLER_BERSERK ? 0 : Q_irand(0, 1500);
	TIMER_Set(self, "attacking", ps->legsTimer + pause);
	TIMER_Remove(self, "standing");
	TIMER_Remove(self, "walking");
	TIMER_Set(self, "running", ps->legsTimer + 5000);
}

void NPC_Howler_Pain(gentity_t *self, gentity_t *attacker, int damage)
{
	if (!self || !self->NPC || !self->client || self->health <= 0 ||
		self->NPC->localState == HOWLER_BERSERK)
		return;
	gNPC_t *info = self->NPC;
	info->stats.aggression += damage;
	info->localState = HOWLER_WAIT;
	TIMER_Remove(self, "attacking");
	TIMER_Remove(self, "standing");
	TIMER_Remove(self, "walking");
	TIMER_Remove(self, "retreating");
	TIMER_Remove(self, "running");
	if (self->count && self->client->ps.legsAnim == BOTH_GESTURE1)
		G_MuteSound(self->s.number, CHAN_VOICE);
	self->count = 0;
	NPC_SetAnim(self, SETANIM_BOTH, BOTH_PAIN1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
	const int pain = self->client->ps.legsTimer;
	TIMER_Set(self, "takingPain", pain);
	if (self->health > HOWLER_PANIC_HEALTH)
	{
		if (Q_irand(0, self->client->ps.stats[STAT_MAX_HEALTH]) > self->health)
			TIMER_Set(self, "retreating", Q_irand(1000, 5000));
		else
			TIMER_Set(self, "running", pain + Q_irand(3000, 6000));
	}
	else if (Q_irand(0, 1))
		info->localState = HOWLER_BERSERK;
	else
	{
		info->localState = HOWLER_FLEE;
		TIMER_Set(self, "flee", Q_irand(10000, 30000));
	}
}

static qboolean Howler_BackAway(gentity_t *self)
{
	vec3_t forward, end, floor;
	trace_t tr;
	vec3_t yaw = {0, self->client->ps.viewangles[YAW], 0};
	AngleVectors(yaw, forward, NULL, NULL);
	VectorMA(self->r.currentOrigin, -32, forward, end);
	trap->Trace(&tr, self->r.currentOrigin, self->r.mins, self->r.maxs, end,
		self->s.number, self->clipmask, qfalse, 0, 0);
	if (tr.startsolid || tr.fraction < 1)
		return qfalse;
	VectorCopy(end, floor);
	floor[2] -= 64;
	trap->Trace(&tr, end, self->r.mins, self->r.maxs, floor, self->s.number,
		self->clipmask, qfalse, 0, 0);
	if (tr.startsolid || tr.fraction == 1 || tr.plane.normal[2] < .7f)
		return qfalse;
	NPCS.ucmd.buttons |= BUTTON_WALKING;
	NPCS.ucmd.forwardmove = -127;
	return qtrue;
}

static void Howler_Gait(gentity_t *self)
{
	// A resting animal starts cautiously. Once moving it normally
	// alternates walking and running, pausing only away from its prey.
	const usercmd_t *last = &self->NPC->last_ucmd;
	if (self->NPC->localState == HOWLER_BERSERK || !TIMER_Done(self, "standing"))
		return;
	if (!last->forwardmove && !last->rightmove)
	{
		if (!TIMER_Done(self, "running") || !TIMER_Done(self, "walking"))
			return;
		if (Q_irand(0, 2))
			TIMER_Set(self, "walking", Q_irand(4000, 8000));
		else
			TIMER_Set(self, "running", Q_irand(2500, 5000));
		return;
	}
	const qboolean walking = (last->buttons & BUTTON_WALKING) != 0;
	if (!TIMER_Done(self, walking ? "walking" : "running"))
		return;
	if (!Q_irand(0, walking ? 5 : 8) && (!self->enemy ||
		DistanceSquared(self->enemy->r.currentOrigin, self->r.currentOrigin) >= MAX_DISTANCE * MAX_DISTANCE))
		TIMER_Set(self, "standing", Q_irand(2000, 6000));
	else if (walking)
		TIMER_Set(self, "running", Q_irand(4000, 20000));
	else
		TIMER_Set(self, "walking", Q_irand(3000, 10000));
}

// Match NPC_TryJump in the solo game. Trial velocities use the actor's
// gravity. Sweep the entire hull, including the descending part of the
// arc, before committing to a launch. Never use a failed trial as a fallback.
static qboolean Howler_Arc(gentity_t *self, const vec3_t end, int mask, vec3_t velocity)
{
	vec3_t delta;
	VectorSubtract(end, self->r.currentOrigin, delta);
	const float distance = VectorLength(delta);
	const float initial = Com_Clamp(30, 500, distance);
	const int gravity = self->client->ps.gravity;
	if (gravity <= 0 || distance < 1)
		return qfalse;
	for (int i = 0; i < 10; ++i)
	{
		const float speed = initial + ((i & 1) ? -50 : 50) * ((i+1)/2);
		if (speed < 30 || speed > 500)
			continue;
		const float duration = distance / speed;
		// A short pounce cannot clear an arbitrary wall by taking
		// progressively longer flights. Keep the apex in reach.
		if (duration > 1.25f)
			continue;
		VectorScale(delta, 1.0f / duration, velocity);
		velocity[2] += .5f * gravity * duration;
		if (velocity[2] <= 0 || velocity[2] > 500 || velocity[2] >= gravity * duration)
			continue;
		vec3_t last;
		VectorCopy(self->r.currentOrigin, last);
		const int steps = (int)ceilf(duration * 20);
		for (int j = 1; j <= steps; ++j)
		{
			trace_t hit;
			vec3_t point;
			const float time = duration * j / steps;
			VectorMA(self->r.currentOrigin, time, velocity, point);
			point[2] -= .5f * gravity * time * time;
			trap->Trace(&hit, last, self->r.mins, self->r.maxs, point,
				self->s.number, mask, qfalse, 0, 0);
			if (hit.startsolid || hit.allsolid || hit.fraction < 1)
				break;
			if (j == steps)
				return qtrue;
			VectorCopy(point, last);
		}
	}
	return qfalse;
}

static qboolean Howler_Jump(gentity_t *self)
{
	static const int sides[][2] = {
		{1,0}, {1,1}, {0,1}, {-1,1}, {-1,0}, {-1,-1}, {0,-1}, {1,-1}
	};
	playerState_t *ps = &self->client->ps;
	gentity_t *target = self->NPC->goalEntity;
	if (!target || !target->inuse || (self->NPC->scriptFlags & SCF_NO_ACROBATICS) ||
		ps->groundEntityNum == ENTITYNUM_NONE || PM_InKnockDown(ps) || BG_InRoll(ps, ps->legsAnim) ||
		!TIMER_Done(self, "jumpCheck") || (target->client && target->client->ps.groundEntityNum == ENTITYNUM_NONE))
		return qfalse;
	vec3_t forward, approach;
	VectorSubtract(target->r.currentOrigin, self->r.currentOrigin, forward);
	const float height = forward[2];
	forward[2] = 0;
	const float range = VectorNormalize(forward);
	if (range > 400 || height < -256 || (height <= 0 && range <= 128))
		return qfalse;

	const int hazards = CONTENTS_BOTCLIP | CONTENTS_LAVA | CONTENTS_SLIME;
	const int mask = self->clipmask | hazards | CONTENTS_BODY;
	trace_t tr;
	VectorMA(self->r.currentOrigin, 34, forward, approach);
	trap->Trace(&tr, self->r.currentOrigin, NULL, NULL, approach, self->s.number, mask, qfalse, 0, 0);
	if (tr.fraction < 1 && TIMER_Done(self, "jumpBackupDebounce"))
	{
		NPC_FaceEntity(target, qfalse);
		if (Howler_BackAway(self))
		{
			TIMER_Set(self, "jumpBackup", 1000);
			TIMER_Set(self, "jumpBackupDebounce", 5000);
			return qtrue;
		}
	}
	TIMER_Set(self, "jumpCheck", Q_irand(1000, 3000));
	const float radius = 1.5f * (self->r.maxs[0] + target->r.maxs[0]);
	const int first = Q_irand(0, 7);
	for (int i = 0; i < 8; ++i)
	{
		const int *side = sides[(first+i) % 8];
		vec3_t spot, down, velocity;
		VectorCopy(target->r.currentOrigin, spot);
		spot[0] += radius * side[0];
		spot[1] += radius * side[1];
		spot[2] += target->r.mins[2] - self->r.mins[2] + 16;
		VectorCopy(spot, down);
		down[2] -= 48;
		trap->Trace(&tr, spot, self->r.mins, self->r.maxs, down, self->s.number, mask, qfalse, 0, 0);
		if (tr.startsolid || tr.allsolid || tr.fraction == 1 || tr.plane.normal[2] < .7f ||
			(tr.contents & (hazards | CONTENTS_BODY)))
			continue;
		tr.endpos[2] += 1;
		if (!Howler_Arc(self, tr.endpos, mask, velocity))
			continue;

		NPC_FaceEntity(target, qfalse);
		VectorCopy(velocity, ps->velocity);
		ps->groundEntityNum = ENTITYNUM_NONE;
		NPC_SetAnim(self, SETANIM_BOTH, BOTH_JUMP1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
		NPCS.ucmd.forwardmove = NPCS.ucmd.rightmove = NPCS.ucmd.upmove = 0;
		VectorClear(ps->moveDir);
		TIMER_Remove(self, "duck");
		return qtrue;
	}
	return qfalse;
}

// A low barrier can block the body even when the animal can see
// over it. MP steering reports success while sliding along that wall.
static qboolean Howler_Obstacle(gentity_t *self)
{
	gentity_t *target = self->enemy;
	if (!target || self->NPC->goalEntity != target || !TIMER_Done(self, "jumpCheck") ||
		DistanceHorizontalSquared(self->r.currentOrigin, target->r.currentOrigin) > 400*400)
		return qfalse;
	vec3_t bottom;
	trace_t tr;
	VectorCopy(self->r.mins, bottom);
	bottom[2] += STEPSIZE;
	trap->Trace(&tr, self->r.currentOrigin, bottom, self->r.maxs, target->r.currentOrigin,
		self->s.number, MASK_SOLID, qfalse, 0, 0);
	return !tr.startsolid && tr.fraction < 1 && tr.plane.normal[2] < .7f;
}

static void Howler_Move(gentity_t *self, int jumpChance)
{
	playerState_t *ps = &self->client->ps;
	gNPC_t *info = self->NPC;
	if (ps->groundEntityNum == ENTITYNUM_NONE)
		return;
	if (info->goalEntity && !TIMER_Done(self, "jumpBackup"))
	{
		NPC_FaceEntity(info->goalEntity, qfalse);
		if (Howler_BackAway(self))
			return;
		TIMER_Remove(self, "jumpBackup");
	}
	Howler_Gait(self);
	if (!TIMER_Done(self, "standing") && info->localState != HOWLER_BERSERK)
	{
		if (self->enemy)
			NPC_FaceEnemy(qtrue);
		return;
	}
	if (!TIMER_Done(self, "walking") && info->localState != HOWLER_BERSERK)
		NPCS.ucmd.buttons |= BUTTON_WALKING;
	if ((Howler_Obstacle(self) || (jumpChance && !Q_irand(0, jumpChance))) && Howler_Jump(self))
		return;
	const qboolean moving = NPC_MoveToGoal(qtrue);
	if (!moving && Howler_Jump(self))
		return;
	if (moving && VectorLengthSquared(ps->moveDir))
	{
		// A quadruped turns into the route instead of strafing.
		info->lockedDesiredYaw = info->desiredYaw = info->lastPathAngles[YAW];
		NPC_UpdateAngles(qfalse, qtrue);
		NPCS.ucmd.rightmove = 0;
		// Wait for the body to turn if the next corner is behind us.
		NPCS.ucmd.forwardmove = fabsf(AngleDelta(info->desiredYaw, ps->viewangles[YAW])) < 75 ? 127 : 0;
		VectorClear(ps->moveDir);
	}
	else if (info->goalEntity)
		NPC_FaceEntity(info->goalEntity, qfalse);
}

static qboolean Howler_Acquire(gentity_t *self)
{
	if (!(self->NPC->scriptFlags & SCF_LOOK_FOR_ENEMIES) || self->NPC->confusionTime > level.time)
		return qfalse;
	// SP also notices a player within 256 units from behind. In MP,
	// consider all nearby opponents and respect cover and stealth.
	gentity_t *target = NULL;
	float closest = 256*256;
	for (int i = 0; i < level.maxclients; ++i)
	{
		gentity_t *other = &g_entities[i];
		if (!Howler_Victim(other) || !NPC_Noticeable(other))
			continue;
		const float distance = DistanceSquared(other->r.currentOrigin, self->r.currentOrigin);
		if (distance < closest && NPC_ClearLOS4(other))
		{
			closest = distance;
			target = other;
		}
	}
	if (target)
		G_SetEnemy(self, target);
	else
		NPC_CheckEnemyExt(!(self->NPC->scriptFlags & SCF_IGNORE_ALERTS));
	return self->enemy && NPC_ValidEnemy(self->enemy);
}

void NPC_BSHowler_Default(void)
{
	gentity_t *self = NPCS.NPC;
	gNPC_t *info = self->NPC;
	playerState_t *ps = &self->client->ps;
	if (!TIMER_Done(self, "attacking"))
	{
		Howler_Contact(self);
		NPC_UpdateAngles(qfalse, qtrue);
		return;
	}
	if (!TIMER_Done(self, "takingPain"))
		return;
	if (info->localState == HOWLER_WAIT)
		info->localState = HOWLER_CLEAR;
	if (info->stats.aggression > 0 && TIMER_Done(self, "aggressionDecay"))
	{
		--info->stats.aggression;
		TIMER_Set(self, "aggressionDecay", self->enemy ? 500 : 200);
	}

	if (!NPC_ValidEnemy(self->enemy) && !NPC_KeepsScriptEnemy(self))
	{
		if (self->enemy)
		{
			if (info->goalEntity == self->enemy)
				info->goalEntity = NULL;
			G_ClearEnemy(self);
		}
		if (!Howler_Acquire(self))
		{
			if (UpdateGoal())
				Howler_Move(self, 100);
			else
				NPC_UpdateAngles(qtrue, qtrue);
			Howler_Voice(self);
			return;
		}
		if (NPC_ClearLOS4(self->enemy) && ps->groundEntityNum != ENTITYNUM_NONE &&
			!(info->scriptFlags & SCF_DONT_FIRE))
		{
			NPC_FaceEnemy(qtrue);
			Howler_Attack(self, 0, qtrue);
			return;
		}
	}
	if (!NPC_KeepsScriptEnemy(self))
		NPC_CheckPlayerDistance();
	if (!self->enemy)
		return;
	const float distance = sqrtf(DistanceHorizontalSquared(self->r.currentOrigin, self->enemy->r.currentOrigin));
	const qboolean visible = NPC_ClearLOS4(self->enemy);
	if (info->localState == HOWLER_FLEE)
	{
		// SP ends panic when steering can no longer find an escape,
		// then counterattacks if the threat is still in sight. MP's
		// general flee behavior can follow the old pursuit goal instead.
		if (!TIMER_Done(self, "flee") && visible && distance < HOWLER_RETREAT_DIST)
		{
			NPC_FaceEnemy(qtrue);
			if (Howler_BackAway(self))
			{
				NPCS.ucmd.buttons &= ~BUTTON_WALKING;
				return;
			}
		}
		TIMER_Remove(self, "flee");
		info->localState = visible ? HOWLER_BERSERK : HOWLER_CLEAR;
		if (!visible)
			TIMER_Set(self, "standing", Q_irand(3000, 10000));
	}
	if (info->stats.aggression >= Q_irand(75, 125))
		info->localState = HOWLER_BERSERK;
	if (info->localState != HOWLER_BERSERK && !TIMER_Done(self, "retreating"))
	{
		NPC_FaceEnemy(qtrue);
		if (distance < HOWLER_RETREAT_DIST)
			info->stats.aggression += Howler_BackAway(self) ? 1 : 2;
		return;
	}
	if (ps->groundEntityNum == ENTITYNUM_NONE)
	{
		if (ps->legsAnim == BOTH_JUMP1 || ps->legsAnim == BOTH_INAIR1)
		{
			NPC_FaceEnemy(qtrue);
			if (!(info->scriptFlags & SCF_DONT_FIRE))
				Howler_Strike(self, 10, qfalse);
		}
		return;
	}
	const qboolean down = self->enemy->client && PM_InKnockDown(&self->enemy->client->ps);
	if (!visible || distance > (down ? MIN_DISTANCE : MAX_DISTANCE))
	{
		if (info->scriptFlags & SCF_CHASE_ENEMIES)
		{
			info->goalEntity = self->enemy;
			info->goalRadius = down ? MIN_DISTANCE : MAX_DISTANCE;
			Howler_Move(self, visible ? 0 : (info->localState == HOWLER_BERSERK ? 3 : 10));
		}
		else
			NPC_FaceEnemy(qtrue);
	}
	else if (NPC_FaceEnemy(qtrue))
		Howler_Attack(self, distance, qfalse);
	Howler_Voice(self);
}
