// SPDX-License-Identifier: GPL-2.0-only
#include "jar_mp_emplaced.h"
// Versioned field order. Encode integers, floats, strings, durations,
// resource names and entity references explicitly. Never serialize padding.
static int JAR_CW_Word(jarCWContext_t *c, int value)
{
	if (c->io.src)
		return JAR_CKGet(&c->io);
	JAR_CKPut(&c->io, value);
	return value;
}

static int JAR_CW_Limit(jarCWContext_t *c, int value, int minValue, int maxValue)
{
	int n = JAR_CW_Word(c, value);
	if (n < minValue || n > maxValue) {
		c->io.ok = 0;
		return c->io.src ? minValue : value;
	}
	return n;
}

static float JAR_CW_Float(jarCWContext_t *c, float value)
{
	int bits;
	memcpy(&bits, &value, sizeof(bits));
	bits = JAR_CW_Word(c, bits);
	memcpy(&value, &bits, sizeof(bits));
	if (!(value >= -1.0e30f && value <= 1.0e30f))
		c->io.ok = 0;
	return value;
}

static int JAR_CW_Time(jarCWContext_t *c, int value)
{
	int n = JAR_CW_Word(c, value);
	if (n > 0 && n != 0x7fffffff) {
		n = (int)((unsigned)n + c->offset);
		// Keep expired deadlines enabled so their completion runs once.
		if (n <= 0)
			n = 1;
	}
	return n;
}

static void JAR_CW_Buffer(jarCWContext_t *c, char *value, int capacity)
{
	if (c->io.src)
		JAR_CKGetString(&c->io, value, capacity);
	else
		JAR_CKPutString(&c->io, value, capacity);
}

static char *JAR_CW_Copy(const char *value, char *old)
{
	int bytes;
	char *text;
	if (!value[0])
		return NULL;
	if (old && !strcmp(old, value))
		return old;
	bytes = (int)strlen(value) + 1;
	text = (char *)G_Alloc(bytes);
	memcpy(text, value, bytes);
	return text;
}

static char *JAR_CW_Text(jarCWContext_t *c, char *value)
{
	if (c->io.src) {
		char text[MAX_STRING_CHARS];
		if (!JAR_CKGetString(&c->io, text, sizeof(text)) || !c->apply)
			return NULL;
		return JAR_CW_Copy(text, value);
	}
	JAR_CKPutString(&c->io, value, MAX_STRING_CHARS);
	return value;
}

static int JAR_CW_Slot(const gentity_t *ent)
{
	uintptr_t p, first;
	if (!ent)
		return -1;
	p = (uintptr_t)ent;
	first = (uintptr_t)g_entities;
	if (p < first || p >= first + sizeof(gentity_t) * MAX_GENTITIES ||
		(p - first) % sizeof(gentity_t))
		return -1;
	return (int)((p - first) / sizeof(gentity_t));
}

static int JAR_CW_Ref(jarCWContext_t *c, int old, int missing)
{
	int n = JAR_CW_Limit(c, old, -1, ENTITYNUM_NONE);
	if (!c->apply || n < 0 || n >= ENTITYNUM_WORLD)
		return n;
	return c->slots[n] < 0 ? missing : c->slots[n];
}

static gentity_t *JAR_CW_Pointer(jarCWContext_t *c, gentity_t *ent)
{
	int n = JAR_CW_Ref(c, JAR_CW_Slot(ent), -1);
	if (!c->io.src)
		return ent;
	return c->apply && n >= 0 && n <= ENTITYNUM_WORLD ? &g_entities[n] : NULL;
}

// Configstring indices can change when actors spawn in another order.
// Resolve named assets through the server's normal registration functions.
static int JAR_CW_Resource(jarCWContext_t *c, int id, int category)
{
	char path[MAX_STRING_CHARS] = "";
	int limit = category == CS_MODELS ? MAX_MODELS : MAX_SOUNDS;
	id = JAR_CW_Word(c, id);
	if (id <= 0 || id >= limit)
		return id;
	if (!c->io.src)
		trap->GetConfigstring(category + id, path, sizeof(path));
	JAR_CW_Buffer(c, path, sizeof(path));
	if (c->io.ok && c->apply && path[0])
		return category == CS_MODELS ? G_ModelIndex(path) : G_SoundIndex(path);
	return id;
}

#define CW_INT(x) ((x) = JAR_CW_Word(c, (int)(x)))
#define CW_N(x, lo, hi) ((x) = JAR_CW_Limit(c, (int)(x), (lo), (hi)))
#define CW_BIT(x) ((x) = (qboolean)JAR_CW_Limit(c, (int)(x), 0, 1))
#define CW_FLOAT(x) ((x) = JAR_CW_Float(c, (x)))
#define CW_VECTOR(x) do { CW_FLOAT((x)[0]); CW_FLOAT((x)[1]); CW_FLOAT((x)[2]); } while (0)
#define CW_TIME(x) ((x) = JAR_CW_Time(c, (x)))
#define CW_STAMP(x) ((x) = (int)((unsigned)JAR_CW_Word(c, (x)) + c->offset))
#define CW_BUF(x) JAR_CW_Buffer(c, (x), sizeof(x))
#define CW_STR(x) ((x) = JAR_CW_Text(c, (x)))
#define CW_PTR(x) ((x) = JAR_CW_Pointer(c, (x)))
#define CW_NUM(x, fallback) ((x) = JAR_CW_Ref(c, (x), (fallback)))
#define CW_MODEL(x) ((x) = JAR_CW_Resource(c, (x), CS_MODELS))
#define CW_SOUND(x) ((x) = JAR_CW_Resource(c, (x), CS_SOUNDS))

static void JAR_CW_Trajectory(jarCWContext_t *c, trajectory_t *t)
{
	CW_N(t->trType, TR_STATIONARY, TR_GRAVITY);
	CW_STAMP(t->trTime);
	CW_INT(t->trDuration);
	CW_VECTOR(t->trBase);
	CW_VECTOR(t->trDelta);
	if (t->trType == TR_SINE && t->trDuration <= 0)
		c->io.ok = 0;
}

static int JAR_CW_OptionalSlot(jarCWContext_t *c, int value);

static int JAR_CW_EntityFields(jarCWContext_t *c, gentity_t *e, int type, const gentity_t *turret)
{
	int i;
	entityState_t *v = &e->s;
	qboolean linked = e->r.linked;
	int flags = e->r.svFlags;
	// Looking at a point temporarily publishes it. Save the original
	// map state and let the restored gaze cue request its own snapshot.
	if (!c->io.src && JAR_SceneTemporaryPoint(e->s.number)) {
		linked = qfalse;
		flags &= ~SVF_BROADCAST;
	}
	CW_BIT(linked);
	CW_INT(flags);
	if (c->io.src)
		e->r.svFlags = flags;
	if (e->r.svFlags & (SVF_SINGLECLIENT | SVF_NOTSINGLECLIENT))
		CW_NUM(e->r.singleClient, ENTITYNUM_NONE);
	CW_VECTOR(e->r.mins);
	CW_VECTOR(e->r.maxs);
	CW_VECTOR(e->r.currentOrigin);
	CW_VECTOR(e->r.currentAngles);
	CW_INT(e->r.contents);
	CW_NUM(e->r.ownerNum, ENTITYNUM_NONE);
	for (i = 0; i < 3; ++i)
		if (e->r.mins[i] > e->r.maxs[i])
			return 0;

	CW_INT(v->eFlags);
	CW_INT(v->eFlags2);
	JAR_CW_Trajectory(c, &v->pos);
	JAR_CW_Trajectory(c, &v->apos);
	if (type == ET_MOVER)
		CW_TIME(v->time);
	else
		CW_INT(v->time);
	CW_INT(v->time2);
	CW_VECTOR(v->origin);
	CW_VECTOR(v->origin2);
	CW_VECTOR(v->angles);
	CW_VECTOR(v->angles2);
	CW_INT(v->bolt1);
	CW_INT(v->bolt2);
	CW_FLOAT(v->speed);
	CW_INT(v->fireflag);
	CW_INT(v->genericenemyindex);
	CW_INT(v->activeForcePass);
	CW_INT(v->emplacedOwner);
	v->otherEntityNum = JAR_CW_OptionalSlot(c, v->otherEntityNum);
	CW_INT(v->otherEntityNum2);
	CW_NUM(v->groundEntityNum, ENTITYNUM_NONE);
	CW_INT(v->constantLight);
	CW_BIT(v->loopIsSoundset);
	if (v->loopIsSoundset)
		CW_INT(v->loopSound);
	else
		CW_SOUND(v->loopSound);
	if (type != ET_NPC) {
		if (type == ET_ITEM || e->r.bmodel)
			CW_INT(v->modelindex);
		else
			CW_MODEL(v->modelindex);
		if (type == ET_ITEM) {
			// A value of one marks a dropped item. Rack medpacks use
			// a real model index in the same field instead.
			int named = v->modelindex2 > 1;
			CW_N(named, 0, 1);
			if (named)
				CW_MODEL(v->modelindex2);
			else
				CW_INT(v->modelindex2);
		} else {
			CW_MODEL(v->modelindex2);
		}
	}
	CW_INT(v->frame);
	CW_INT(v->saberMove);
	CW_INT(v->saberHolstered);
	CW_INT(v->forcePowersActive);
	CW_BIT(v->isPortalEnt);
	if (type == ET_NPC)
		CW_NUM(v->owner, ENTITYNUM_NONE);
	else
		v->owner = JAR_CW_OptionalSlot(c, v->owner);
	CW_INT(v->teamowner);
	CW_BIT(v->shouldtarget);
	CW_INT(v->powerups);
	CW_INT(v->weapon);
	CW_INT(v->legsAnim);
	CW_INT(v->torsoAnim);
	CW_BIT(v->legsFlip);
	CW_BIT(v->torsoFlip);
	CW_INT(v->forceFrame);
	CW_INT(v->generic1);
	CW_INT(v->iModelScale);
	CW_INT(v->brokenLimbs);
	CW_BIT(v->hasLookTarget);
	if (v->hasLookTarget)
		CW_NUM(v->lookTarget, ENTITYNUM_NONE);
	for (i = 0; i < 4; ++i)
		CW_INT(v->customRGBA[i]);
	CW_INT(v->health);
	CW_INT(v->maxhealth);
	CW_INT(v->surfacesOn);
	CW_INT(v->surfacesOff);
	CW_VECTOR(v->boneAngles1);
	CW_VECTOR(v->boneAngles2);
	CW_VECTOR(v->boneAngles3);
	CW_VECTOR(v->boneAngles4);
	CW_INT(v->userInt1);
	CW_INT(v->userInt2);
	CW_INT(v->userInt3);
	CW_FLOAT(v->userFloat1);
	CW_FLOAT(v->userFloat2);
	CW_FLOAT(v->userFloat3);
	CW_VECTOR(v->userVec1);
	CW_VECTOR(v->userVec2);

	CW_VECTOR(e->modelScale);
	CW_STR(e->fullName);
	CW_STR(e->targetname);
	CW_INT(e->waypoint);
	CW_INT(e->lastWaypoint);
	CW_INT(e->lastValidWaypoint);
	CW_TIME(e->noWaypointTime);
	CW_INT(e->combatPoint);
	for (i = 0; i < MAX_FAILED_NODES; ++i)
		CW_INT(e->failedWaypoints[i]);
	CW_TIME(e->failedWaypointCheckTime);
	CW_INT(e->cantHitEnemyCounter);
	CW_INT(e->lockCount);
	CW_INT(e->teamnodmg);
	CW_STR(e->roffname);
	CW_STR(e->rofftarget);
	CW_STR(e->healingclass);
	CW_STR(e->healingsound);
	CW_INT(e->healingrate);
	CW_TIME(e->healingDebounce);
	CW_STR(e->ownername);
	CW_INT(e->objective);
	CW_INT(e->side);
	CW_TIME(e->aimDebounceTime);
	CW_TIME(e->painDebounceTime);
	CW_TIME(e->attackDebounceTime);
	CW_INT(e->alliedTeam);
	CW_INT(e->flags);
	CW_STR(e->model);
	CW_STR(e->model2);
	CW_BIT(e->physicsObject);
	CW_FLOAT(e->physicsBounce);
	CW_INT(e->clipmask);
	CW_STR(e->NPC_targetname);
	CW_STR(e->NPC_target);
	CW_N(e->moverState, MOVER_POS1, MOVER_2TO1);
	CW_PTR(e->parent);
	CW_PTR(e->nextTrain);
	CW_PTR(e->prevTrain);
	CW_VECTOR(e->pos1);
	CW_VECTOR(e->pos2);
	CW_VECTOR(e->pos3);
	CW_STR(e->message);
	CW_TIME(e->timestamp);
	CW_FLOAT(e->angle);
	CW_STR(e->target);
	CW_STR(e->target2);
	CW_STR(e->target3);
	CW_STR(e->target4);
	CW_STR(e->target5);
	CW_STR(e->target6);
	CW_STR(e->team);
	CW_STR(e->targetShaderName);
	CW_STR(e->targetShaderNewName);
	CW_PTR(e->target_ent);
	CW_STR(e->closetarget);
	CW_STR(e->opentarget);
	CW_STR(e->paintarget);
	CW_STR(e->goaltarget);
	CW_STR(e->idealclass);
	CW_FLOAT(e->radius);
	CW_INT(e->maxHealth);
	CW_FLOAT(e->speed);
	CW_VECTOR(e->movedir);
	CW_FLOAT(e->mass);
	CW_TIME(e->setTime);
	CW_TIME(e->nextthink);
	if (!JAR_CW_Callbacks(c, e))
		return 0;
	CW_TIME(e->pain_debounce_time);
	CW_TIME(e->fly_sound_debounce_time);
	CW_TIME(e->last_move_time);
	CW_INT(e->health);
	CW_BIT(e->takedamage);
	CW_INT(e->material);
	CW_INT(e->damage);
	CW_INT(e->dflags);
	CW_INT(e->splashDamage);
	CW_INT(e->splashRadius);
	CW_INT(e->methodOfDeath);
	CW_INT(e->splashMethodOfDeath);
	for (i = 0; i < HL_MAX; ++i)
		CW_INT(e->locationDamage[i]);
	CW_INT(e->count);
	CW_INT(e->bounceCount);
	CW_BIT(e->alt_fire);
	CW_PTR(e->chain);
	CW_PTR(e->enemy);
	CW_PTR(e->lastEnemy);
	CW_PTR(e->activator);
	// The wire owner duplicates the saved activator. NPC slots can move.
	if (c->apply && JAR_MP_EWebState(v) && v->activeForcePass == NUM_FORCE_POWERS + 1)
		v->emplacedOwner = e->activator ? e->activator->s.number : ENTITYNUM_NONE;
	CW_PTR(e->teamchain);
	CW_PTR(e->teammaster);
	CW_INT(e->watertype);
	CW_INT(e->waterlevel);
	CW_SOUND(e->noise_index);
	CW_FLOAT(e->wait);
	CW_FLOAT(e->random);
	CW_INT(e->delay);
	CW_INT(e->genericValue1);
	CW_INT(e->genericValue2);
	CW_INT(e->genericValue3);
	CW_INT(e->genericValue4);
	if (JAR_MP_EWebState(v)) CW_TIME(e->genericValue5);
	else CW_INT(e->genericValue5);
	CW_INT(e->genericValue6);
	CW_INT(e->genericValue7);
	if (JAR_MP_EWebState(v)) CW_TIME(e->genericValue8);
	else CW_INT(e->genericValue8);
	CW_INT(e->genericValue9);
	CW_INT(e->genericValue10);
	CW_INT(e->genericValue11);
	CW_INT(e->genericValue12);
	CW_INT(e->genericValue13);
	CW_INT(e->genericValue14);
	CW_INT(e->genericValue15);
	CW_STR(e->soundSet);
	CW_INT(e->damageRedirect);
	CW_INT(e->damageRedirectTo);
	CW_VECTOR(e->epVelocity);
	CW_FLOAT(e->epGravFactor);
	CW_TIME(e->useDebounceTime);
	if (c->apply) {
		if (turret) {
			JAR_CW_RestoreTurret(e, turret);
			if (e->r.svFlags & SVF_NOCLIENT)
				linked = qfalse;
		}
		if (linked)
			trap->LinkEntity((sharedEntity_t *)e);
		else
			trap->UnlinkEntity((sharedEntity_t *)e);
	}
	return c->io.ok;
}

// A zero vehicle/saber handle is "none", unlike a zero entity owner.
static int JAR_CW_OptionalSlot(jarCWContext_t *c, int value)
{
	int old = JAR_CW_Limit(c, value, -1, ENTITYNUM_NONE);
	if (!c->apply || old <= 0 || old >= ENTITYNUM_WORLD)
		return old;
	return c->slots[old] >= 0 ? c->slots[old] : 0;
}

static int JAR_CW_PlayerFields(jarCWContext_t *c, gclient_t *client)
{
	playerState_t *p = &client->ps;
	forcedata_t *fd = &p->fd;
	int i;
	CW_STAMP(p->commandTime);
	CW_INT(p->pm_type);
	CW_INT(p->bobCycle);
	CW_INT(p->pm_flags);
	CW_INT(p->pm_time);
	CW_INT(p->weaponTime);
	CW_INT(p->gravity);
	CW_INT(p->basespeed);
	CW_INT(p->legsTimer);
	CW_INT(p->legsAnim);
	CW_INT(p->torsoTimer);
	CW_INT(p->torsoAnim);
	CW_INT(p->movementDir);
	CW_INT(p->eFlags);
	CW_INT(p->eFlags2);
	CW_INT(p->weaponstate);
	CW_INT(p->viewheight);
	CW_INT(p->painDirection);
	CW_VECTOR(p->origin);
	CW_VECTOR(p->velocity);
	CW_VECTOR(p->moveDir);
	CW_VECTOR(p->viewangles);
	CW_FLOAT(p->speed);
	CW_FLOAT(p->yawAngle);
	CW_FLOAT(p->pitchAngle);
	CW_BIT(p->legsFlip);
	CW_BIT(p->torsoFlip);
	CW_BIT(p->yawing);
	CW_BIT(p->pitching);
	CW_TIME(p->weaponChargeTime);
	CW_TIME(p->weaponChargeSubtractTime);
	CW_TIME(p->slopeRecalcTime);
	CW_TIME(p->useTime);
	CW_TIME(p->painTime);
	CW_N(p->weapon, 0, WP_NUM_WEAPONS - 1);
	CW_NUM(p->groundEntityNum, ENTITYNUM_NONE);
	for (i = 0; i < 3; ++i)
		CW_INT(p->delta_angles[i]);
	for (i = 0; i < MAX_STATS; ++i)
		CW_INT(p->stats[i]);
	for (i = 0; i < MAX_PERSISTANT; ++i)
		CW_INT(p->persistant[i]);
	for (i = 0; i < MAX_POWERUPS; ++i)
		CW_TIME(p->powerups[i]);
	for (i = 0; i < MAX_AMMO; ++i)
		CW_INT(p->ammo[i]);
	CW_INT(p->generic1);
	CW_INT(p->saberMove);
	CW_INT(p->saberBlocking);
	CW_INT(p->saberBlocked);
	CW_INT(p->saberLockFrame);
	CW_INT(p->saberLockHits);
	CW_INT(p->saberEventFlags);
	CW_INT(p->activeForcePass);
	CW_INT(p->saberAttackSequence);
	CW_INT(p->forceHandExtend);
	CW_INT(p->forceDodgeAnim);
	CW_INT(p->saberAttackChainCount);
	CW_INT(p->saberHolstered);
	CW_INT(p->brokenLimbs);
	CW_INT(p->iModelScale);
	CW_INT(p->standheight);
	CW_INT(p->crouchheight);
	CW_INT(p->vehSurfaces);
	CW_INT(p->jetpackFuel);
	CW_INT(p->cloakFuel);
	CW_TIME(p->lastOnGround);
	CW_TIME(p->saberLockTime);
	CW_TIME(p->saberLockHitCheckTime);
	CW_TIME(p->saberLockHitIncrementTime);
	CW_TIME(p->saberThrowDelay);
	CW_TIME(p->saberDidThrowTime);
	CW_TIME(p->saberDamageDebounceTime);
	CW_TIME(p->saberHitWallSoundDebounceTime);
	CW_TIME(p->electrifyTime);
	CW_TIME(p->saberIdleWound);
	CW_TIME(p->saberAttackWound);
	CW_TIME(p->saberBlockTime);
	CW_TIME(p->forceHandExtendTime);
	CW_TIME(p->forceRageDrainTime);
	CW_TIME(p->groundTime);
	CW_TIME(p->footstepTime);
	CW_TIME(p->otherSoundTime);
	CW_TIME(p->forceAllowDeactivateTime);
	CW_TIME(p->fallingToDeath);
	CW_TIME(p->useDelay);
	CW_TIME(p->vehTurnaroundTime);
	CW_TIME(p->hyperSpaceTime);
	CW_BIT(p->saberCanThrow);
	CW_BIT(p->forceRestricted);
	CW_BIT(p->trueJedi);
	CW_BIT(p->trueNonJedi);
	CW_BIT(p->forceJumpFlip);
	CW_BIT(p->quickerGetup);
	CW_BIT(p->inAirAnim);
	CW_BIT(p->hasLookTarget);
	CW_BIT(p->vehBoarding);
	CW_BIT(p->vehWeaponsLinked);
	CW_VECTOR(p->lastHitLoc);
	CW_VECTOR(p->vehOrientation);
	CW_VECTOR(p->hyperSpaceAngles);
	CW_NUM(p->saberLockEnemy, ENTITYNUM_NONE);
	CW_NUM(p->rocketLockIndex, ENTITYNUM_NONE);
	if (p->hasLookTarget)
		CW_NUM(p->lookTarget, ENTITYNUM_NONE);
	p->m_iVehicleNum = JAR_CW_OptionalSlot(c, p->m_iVehicleNum);
	p->emplacedIndex = JAR_CW_OptionalSlot(c, p->emplacedIndex);
	for (i = 0; i < 4; ++i)
		CW_INT(p->customRGBA[i]);
	for (i = 0; i < NUM_FORCE_POWERS; ++i) {
		CW_TIME(fd->forcePowerDebounce[i]);
		CW_TIME(fd->forcePowerDuration[i]);
		CW_INT(fd->forcePowerLevel[i]);
		CW_INT(fd->forcePowerBaseLevel[i]);
	}
	CW_INT(fd->forcePowersKnown);
	CW_INT(fd->forcePowersActive);
	CW_INT(fd->forcePowerSelected);
	CW_INT(fd->forceButtonNeedRelease);
	CW_INT(fd->forcePower);
	CW_INT(fd->forcePowerMax);
	CW_INT(fd->forceUsingAdded);
	CW_INT(fd->forceJumpSound);
	CW_INT(fd->forceGripCripple);
	CW_INT(fd->forceHealAmount);
	CW_INT(fd->forceSide);
	CW_INT(fd->forceRank);
	CW_INT(fd->saberAnimLevelBase);
	CW_INT(fd->saberAnimLevel);
	CW_INT(fd->saberDrawAnimLevel);
	CW_TIME(fd->forcePowerRegenDebounceTime);
	CW_TIME(fd->forceJumpAddTime);
	CW_TIME(fd->forceGripDamageDebounceTime);
	CW_TIME(fd->forceGripUseTime);
	CW_TIME(fd->forceHealTime);
	CW_TIME(fd->forceRageRecoveryTime);
	CW_FLOAT(fd->forceJumpZStart);
	CW_FLOAT(fd->forceJumpCharge);
	CW_NUM(fd->forceGripEntityNum, ENTITYNUM_NONE);
	CW_NUM(fd->forceDrainEntNum, ENTITYNUM_NONE);
	CW_INT(client->pers.maxHealth);
	CW_INT(client->sess.sessionTeam);
	CW_INT(client->saberCycleQueue);
	CW_INT(client->brokenLimbs);
	CW_INT(client->playerTeam);
	CW_INT(client->enemyTeam);
	CW_INT(client->numFollowers);
	CW_TIME(client->invulnerableTimer);
	CW_TIME(client->lastCmdTime);
	CW_TIME(client->respawnTime);
	CW_TIME(client->airOutTime);
	CW_TIME(client->lastKillTime);
	CW_TIME(client->lookTime);
	CW_TIME(client->dangerTime);
	CW_TIME(client->idleTime);
	CW_TIME(client->forcePowerSoundDebounce);
	CW_TIME(client->pushVecTime);
	CW_BIT(client->noclip);
	CW_BIT(client->noCorpse);
	CW_BIT(client->jetPackOn);
	CW_VECTOR(client->oldOrigin);
	CW_VECTOR(client->lastHeadAngles);
	CW_VECTOR(client->idleViewAngles);
	if (c->apply) {
		client->previousView[PITCH] = p->viewangles[PITCH];
		client->previousView[YAW] = p->viewangles[YAW];
	}
	CW_VECTOR(client->hiddenDir);
	CW_VECTOR(client->pushVec);
	CW_FLOAT(client->hiddenDist);
	CW_STR(client->squadname);
	CW_PTR(client->team_leader);
	CW_PTR(client->leader);
	CW_PTR(client->follower);
	CW_PTR(client->formationGoal);
	if (c->apply) {
		// No projectile, sound handle, stale last command or thrown-saber
		// owner from a previous world may be reused by the new actor.
		p->saberInFlight = qfalse;
		p->saberEntityState = 0;
		p->eventSequence = p->entityEventSequence = p->externalEvent = 0;
		client->buttons = client->oldbuttons = client->latched_buttons = 0;
		ReleasePartyGrapple(client);
		VectorCopy(p->origin, client->renderInfo.eyePoint);
		client->renderInfo.eyePoint[2] += p->viewheight;
	}
	return c->io.ok;
}

static int JAR_CW_NPCFields(jarCWContext_t *c, gNPC_t *n, gentity_t *goal)
{
	CW_INT(n->enemyLastVisibility);
	CW_INT(n->eFlags);
	CW_INT(n->aiFlags);
	CW_INT(n->currentAmmo);
	CW_INT(n->burstCount);
	CW_INT(n->burstMin);
	CW_INT(n->burstMean);
	CW_INT(n->burstMax);
	CW_INT(n->burstSpacing);
	CW_INT(n->attackHold);
	CW_INT(n->rank);
	CW_INT(n->behaviorState);
	CW_INT(n->defaultBehavior);
	CW_INT(n->tempBehavior);
	CW_INT(n->investigateCount);
	CW_INT(n->jumpState);
	CW_INT(n->lastSideStepSide);
	CW_INT(n->homeWp);
	CW_INT(n->currentAim);
	CW_INT(n->currentAggression);
	CW_INT(n->scriptFlags);
	CW_INT(n->desiredSpeed);
	CW_INT(n->currentSpeed);
	CW_INT(n->consecutiveBlockedMoves);
	CW_INT(n->shoveCount);
	CW_INT(n->combatPoint);
	CW_INT(n->lastFailedCombatPoint);
	CW_INT(n->goalRadius);
	CW_INT(n->localState);
	CW_INT(n->squadState);
	CW_INT(n->ffireCount);
	CW_FLOAT(n->desiredYaw);
	CW_FLOAT(n->desiredPitch);
	CW_FLOAT(n->lockedDesiredYaw);
	CW_FLOAT(n->lockedDesiredPitch);
	CW_FLOAT(n->followDist);
	CW_FLOAT(n->distToGoal);
	CW_FLOAT(n->lastAimErrorYaw);
	CW_FLOAT(n->lastAimErrorPitch);
	CW_FLOAT(n->movementSpeechChance);
	CW_TIME(n->timeOfDeath);
	CW_TIME(n->aimTime);
	CW_TIME(n->enemyLastSeenTime);
	CW_TIME(n->enemyLastHeardTime);
	CW_TIME(n->shotTime);
	CW_TIME(n->attackHoldTime);
	CW_TIME(n->duckDebounceTime);
	CW_TIME(n->walkDebounceTime);
	CW_TIME(n->enemyCheckDebounceTime);
	CW_TIME(n->investigateDebounceTime);
	CW_TIME(n->investigateSoundDebounceTime);
	CW_TIME(n->greetingDebounceTime);
	CW_TIME(n->goalTime);
	CW_TIME(n->navTime);
	CW_TIME(n->blockedSpeechDebounceTime);
	CW_TIME(n->sideStepHoldTime);
	CW_TIME(n->aimErrorDebounceTime);
	CW_TIME(n->phaseLockUntil);
	CW_TIME(n->blockedDebounceTime);
	CW_TIME(n->nextBStateThink);
	CW_TIME(n->pauseTime);
	CW_TIME(n->standTime);
	CW_TIME(n->confusionTime);
	CW_TIME(n->charmedTime);
	CW_TIME(n->controlledTime);
	CW_TIME(n->surrenderTime);
	CW_TIME(n->ffireDebounce);
	CW_TIME(n->ffireFadeDebounce);
	CW_BIT(n->ignorePain);
	CW_BIT(n->straightToGoal);
	CW_BIT(n->combatMove);
	CW_VECTOR(n->enemyLastSeenLocation);
	CW_VECTOR(n->enemyLastHeardLocation);
	CW_VECTOR(n->shootAngles);
	CW_VECTOR(n->investigateGoal);
	CW_VECTOR(n->lastPathAngles);
	CW_VECTOR(n->aimOfs);
	CW_VECTOR(n->lastClearOrigin);
	CW_VECTOR(n->blockedDest);
	CW_PTR(n->touchedByPlayer);
	CW_PTR(n->aimingBeam);
	CW_PTR(n->eventOwner);
	CW_PTR(n->coverTarg);
	CW_PTR(n->goalEntity);
	CW_PTR(n->lastGoalEntity);
	CW_PTR(n->eventualGoal);
	CW_PTR(n->captureGoal);
	CW_PTR(n->defendEnt);
	CW_PTR(n->greetEnt);
	CW_PTR(n->watchTarget);
	CW_INT(n->stats.aggression);
	CW_INT(n->stats.aim);
	CW_INT(n->stats.evasion);
	CW_INT(n->stats.hfov);
	CW_INT(n->stats.intelligence);
	CW_INT(n->stats.move);
	CW_INT(n->stats.reactions);
	CW_INT(n->stats.vfov);
	CW_INT(n->stats.runSpeed);
	CW_INT(n->stats.walkSpeed);
	CW_INT(n->stats.health);
	CW_INT(n->stats.acceleration);
	CW_FLOAT(n->stats.earshot);
	CW_FLOAT(n->stats.shootDistance);
	CW_FLOAT(n->stats.vigilance);
	CW_FLOAT(n->stats.visrange);
	CW_FLOAT(n->stats.yawSpeed);
	CW_NUM(n->blockingEntNum, ENTITYNUM_NONE);
	if (goal) {
		CW_VECTOR(goal->r.currentOrigin);
		CW_VECTOR(goal->r.currentAngles);
		CW_VECTOR(goal->s.origin);
		CW_VECTOR(goal->s.angles);
		CW_VECTOR(goal->r.mins);
		CW_VECTOR(goal->r.maxs);
		CW_INT(goal->flags);
		CW_INT(goal->waypoint);
		CW_INT(goal->lastWaypoint);
		CW_INT(goal->lastValidWaypoint);
		CW_FLOAT(goal->radius);
		CW_PTR(goal->enemy);
		if (c->apply)
			VectorCopy(goal->r.currentOrigin, goal->s.pos.trBase);
	}
	if (c->apply) {
		n->lastAlertID = -1;
		n->group = NULL;
		memset(&n->squad, 0, sizeof(n->squad));
		memset(&n->last_ucmd, 0, sizeof(n->last_ucmd));
		memset(&n->turn, 0, sizeof(n->turn));
		n->droidCombat = qfalse;
	}
	return c->io.ok;
}

static int JAR_CW_VehicleFields(jarCWContext_t *c, Vehicle_t *v)
{
	int i, passengers = 0;
	v->m_pPilot = (bgEntity_t *)JAR_CW_Pointer(c, (gentity_t *)v->m_pPilot);
	v->m_pDroidUnit = (bgEntity_t *)JAR_CW_Pointer(c, (gentity_t *)v->m_pDroidUnit);
	for (i = 0; i < VEH_MAX_PASSENGERS; ++i) {
		v->m_ppPassengers[i] = (bgEntity_t *)JAR_CW_Pointer(c, (gentity_t *)v->m_ppPassengers[i]);
		if (v->m_ppPassengers[i])
			++passengers;
	}
	if (c->apply)
		v->m_iNumPassengers = passengers;
	CW_INT(v->m_ulFlags);
	CW_INT(v->m_iArmor);
	CW_INT(v->m_iShields);
	CW_INT(v->m_EjectDir);
	CW_TIME(v->m_iPilotTime);
	CW_TIME(v->m_iHitDebounce);
	CW_TIME(v->m_iLastFXTime);
	CW_TIME(v->m_iDieTime);
	CW_BIT(v->m_bHasHadPilot);
	CW_FLOAT(v->m_vAngularVelocity);
	CW_VECTOR(v->m_vBoardingVelocity);
	CW_VECTOR(v->m_vPrevOrientation);
	CW_VECTOR(v->m_vPrevRiderViewAngles);
	CW_VECTOR(v->m_vFullAngleVelocity);
	for (i = 0; i < MAX_VEHICLE_MUZZLES; ++i) {
		CW_TIME(v->m_iMuzzleTime[i]);
		CW_TIME(v->m_iMuzzleWait[i]);
	}
	return c->io.ok;
}
