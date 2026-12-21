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

extern void G_GetBoltPosition( gentity_t *self, int boltIndex, vec3_t pos, int modelIndex );

// These define the working combat range for these suckers
#define MIN_DISTANCE		128
#define MIN_DISTANCE_SQR	( MIN_DISTANCE * MIN_DISTANCE )

#define MAX_DISTANCE		1024
#define MAX_DISTANCE_SQR	( MAX_DISTANCE * MAX_DISTANCE )

#define LSTATE_CLEAR		0
#define LSTATE_WAITING		1

static qboolean Rancor_Mutant(const gentity_t *self)
{
	// The multiplayer spawner also uses bit 1 for ordinary NPCs.
	return VALIDSTRING(self->NPC_type) && !Q_stricmp(self->NPC_type, "mutant_rancor");
}

static float Rancor_Scale(const gentity_t *self)
{
	return self->modelScale[0] > 0 ? self->modelScale[0] : 1.0f;
}

static int Rancor_AimHeight(const gentity_t *self, int low, int mid, int high)
{
	const float height = self->enemy->r.currentOrigin[2] - self->r.currentOrigin[2];
	const float scale = self->modelScale[2] > 0 ? self->modelScale[2] : 1.0f;
	return height >= 128*scale ? high : height >= 64*scale ? mid : low;
}

// Share the attack envelope with the factory pursuit. The route still
// owns navigation outside the cone, including the crane and breakables.
qboolean Rancor_InChargeRange(gentity_t *self, gentity_t *enemy)
{
	const float scale = Rancor_Scale(self);
	vec3_t angles = {0, self->client->ps.viewangles[YAW], 0};
	return enemy && enemy->inuse && enemy->health > 0 &&
		(!Rancor_Mutant(self) || enemy->client) &&
		fabsf(Distance(self->r.currentOrigin, enemy->r.currentOrigin) - 250 * scale) <= 80 * scale &&
		InFOV3(enemy->r.currentOrigin, self->r.currentOrigin, angles, 30, 30);
}

static void Rancor_Rest(gentity_t *self)
{
	if (self->enemy && NPC_PlayerInPlay(self->enemy))
	{
		const int skill = Com_Clampi(0, 2, g_npcspskill.integer);
		TIMER_Set(self, "attackDebounce", self->client->ps.legsTimer + Q_irand(2000, 4000 + (2-skill)*2000));
	}
}

static void Rancor_Charge(gentity_t *self, float distance)
{
	playerState_t *ps = &self->client->ps;
	const int flags = SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD;
	if (!Q_irand(0, 3))
	{
		NPC_SetAnim(self, SETANIM_BOTH, BOTH_ATTACK5, flags);
	}
	else if (Rancor_Mutant(self))
	{
		const int anim = Rancor_AimHeight(self, BOTH_ATTACK4, BOTH_ATTACK6, BOTH_ATTACK7);
		NPC_SetAnim(self, SETANIM_BOTH, anim, flags);
		if (ps->legsAnim == anim && ps->legsTimer > 500)
		{
			TIMER_Set(self, "breathAttack", ps->legsTimer - 500);
			G_Sound(self, CHAN_WEAPON, G_SoundIndex("sound/chars/rancor/breath_start.wav"));
			ps->loopSound = G_SoundIndex("sound/chars/rancor/breath_loop.wav");
		}
	}
	else
	{
		vec3_t forward, angles = {0, ps->viewangles[YAW], 0};
		NPC_SetAnim(self, SETANIM_BOTH, BOTH_MELEE2, flags);
		TIMER_Set(self, "attack_dmg", 1250);
		AngleVectors(angles, forward, NULL, NULL);
		VectorScale(forward, distance*1.5f, ps->velocity);
		ps->velocity[2] = 150;
		ps->groundEntityNum = ENTITYNUM_NONE;
	}
	Rancor_Rest(self);
}

static qboolean Rancor_Breath(gentity_t *self)
{
	if (!TIMER_Exists(self, "breathAttack"))
		return qfalse;
	playerState_t *ps = &self->client->ps;
	if (TIMER_Done(self, "breathAttack") || !Rancor_Mutant(self) ||
		(ps->legsAnim != BOTH_ATTACK4 && ps->legsAnim != BOTH_ATTACK6 && ps->legsAnim != BOTH_ATTACK7))
	{
		TIMER_Remove(self, "breathAttack");
		ps->loopSound = 0;
		return qfalse;
	}
	const int jaw = self->client->renderInfo.torsoBolt;
	mdxaBone_t matrix;
	vec3_t angles = {0, ps->viewangles[YAW], 0};
	if (!self->ghoul2 || jaw < 0 ||
		!trap->G2API_GetBoltMatrix(self->ghoul2, 0, jaw, &matrix, angles,
			self->r.currentOrigin, level.time, NULL, self->modelScale))
		return qtrue;

	// Sweep the original jet once per AI update. A solid hit stops
	// the jet, and the radius damage routine tests cover at the impact.
	vec3_t start, end, dir, mins = {-4,-4,-4}, maxs = {4,4,4};
	trace_t trace;
	BG_GiveMeVectorFromMatrix(&matrix, ORIGIN, start);
	BG_GiveMeVectorFromMatrix(&matrix, NEGATIVE_Z, dir);
	VectorMA(start, 512, dir, end);
	trap->Trace(&trace, start, mins, maxs, end, self->s.number, MASK_SHOT, qfalse, 0, 0);
	const int damage = Q_irand(10, 15);
	if (trace.entityNum < ENTITYNUM_WORLD)
	{
		gentity_t *target = &g_entities[trace.entityNum];
		if (target->inuse && target->takedamage && target->client)
			G_Damage(target, self, self, dir, trace.endpos, damage*2,
				DAMAGE_NO_ARMOR | DAMAGE_NO_KNOCKBACK | DAMAGE_NO_HIT_LOC, MOD_LAVA);
	}
	if (trace.fraction < 1)
		G_RadiusDamage(trace.endpos, self, damage, 250, self, NULL, MOD_LAVA);
	return qtrue;
}

void Rancor_SetBolts( gentity_t *self )
{
	if ( self && self->client )
	{
		renderInfo_t *ri = &self->client->renderInfo;
		ri->handRBolt = trap->G2API_AddBolt( self->ghoul2, 0, "*r_hand" );
		ri->handLBolt = trap->G2API_AddBolt( self->ghoul2, 0, "*l_hand" );
		ri->headBolt = trap->G2API_AddBolt( self->ghoul2, 0, "*head_eyes" );
		ri->torsoBolt = trap->G2API_AddBolt( self->ghoul2, 0, "jaw_bone" );
	}
}

/*
-------------------------
NPC_Rancor_Precache
-------------------------
*/
void NPC_Rancor_Precache( void )
{
	int i;
	for ( i = 1; i < 3; i ++ )
	{
		G_SoundIndex( va("sound/chars/rancor/snort_%d.wav", i) );
	}
	G_SoundIndex( "sound/chars/rancor/swipehit.wav" );
	G_SoundIndex( "sound/chars/rancor/chomp.wav" );
}


/*
-------------------------
Rancor_Idle
-------------------------
*/
void Rancor_Idle( void )
{
	NPCS.NPCInfo->localState = LSTATE_CLEAR;

	//If we have somewhere to go, then do that
	if ( UpdateGoal() )
	{
		NPCS.ucmd.buttons &= ~BUTTON_WALKING;
		NPC_MoveToGoal( qtrue );
	}
}


qboolean Rancor_CheckRoar( gentity_t *self )
{
	if ( !self->wait )
	{//haven't ever gotten mad yet
		self->wait = 1;//do this only once
		self->client->ps.eFlags2 |= EF2_ALERTED;
		NPC_SetAnim( self, SETANIM_BOTH, BOTH_STAND1TO2, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
		TIMER_Set( self, "rageTime", self->client->ps.legsTimer );
		return qtrue;
	}
	return qfalse;
}
/*
-------------------------
Rancor_Patrol
-------------------------
*/
void Rancor_Patrol( void )
{
	NPCS.NPCInfo->localState = LSTATE_CLEAR;

	//If we have somewhere to go, then do that
	if ( UpdateGoal() )
	{
		NPCS.ucmd.buttons &= ~BUTTON_WALKING;
		NPC_MoveToGoal( qtrue );
	}
	else
	{
		if ( TIMER_Done( NPCS.NPC, "patrolTime" ))
		{
			TIMER_Set( NPCS.NPC, "patrolTime", Q_flrand(-1.0f, 1.0f) * 5000 + 5000 );
		}
	}

	if ( NPC_CheckEnemyExt( qtrue ) == qfalse )
	{
		Rancor_Idle();
		return;
	}
	Rancor_CheckRoar( NPCS.NPC );
	TIMER_Set( NPCS.NPC, "lookForNewEnemy", Q_irand( 5000, 15000 ) );
}

/*
-------------------------
Rancor_Move
-------------------------
*/
void Rancor_Move( qboolean visible )
{
	if ( NPCS.NPCInfo->localState != LSTATE_WAITING )
	{
		NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
		if ( !NPC_MoveToGoal( qtrue ) )
		{
			NPCS.NPCInfo->consecutiveBlockedMoves++;
		}
		else
		{
			NPCS.NPCInfo->consecutiveBlockedMoves = 0;
		}
		NPCS.NPCInfo->goalRadius = MAX_DISTANCE;	// just get us within combat range
	}
}

//---------------------------------------------------------
extern void G_Knockdown( gentity_t *victim );
extern void G_Dismember( gentity_t *ent, gentity_t *enemy, vec3_t point, int limbType, float limbRollBase, float limbPitchBase, int deathAnim, qboolean postDeath );
extern float NPC_EntRangeFromBolt( gentity_t *targEnt, int boltIndex );
extern int NPC_GetEntsNearBolt( int *radiusEnts, float radius, int boltIndex, vec3_t boltOrg );

void Rancor_DropVictim(gentity_t *self)
{
	if (!self || !self->client || self->client->NPC_class != CLASS_RANCOR)
		return;
	if (TIMER_Exists(self, "breathAttack"))
	{
		TIMER_Remove(self, "breathAttack");
		self->client->ps.loopSound = 0;
	}
	if (self->count != 1 && self->count != 2)
		return;

	gentity_t *victim = self->activator;
	const qboolean eaten = self->count == 2;
	self->activator = NULL;
	self->count = 0;
	self->client->ps.eFlags2 &= ~(EF2_USE_ALT_ANIM | EF2_GENERIC_NPC_FLAG);
	TIMER_Remove(self, "clearGrabbed");
	TIMER_Remove(self, "attack_dmg");
	TIMER_Remove(self, "attack_dmg2");
	TIMER_Remove(self, "attacking");
	TIMER_Remove(self, "rancorSniff");
	if (self->enemy == victim)
		self->enemy = NULL;
	if (!G_MonsterLinked(self, victim))
	{
		// Give a returning player time to move clear after a restore.
		if (self->health > 0)
			TIMER_Set(self, "attackDebounce", 2000);
		self->useDebounceTime = 0;
		return;
	}

	playerState_t *ps = &victim->client->ps;
	ps->eFlags2 &= ~EF2_HELD_BY_MONSTER;
	ps->hasLookTarget = qfalse;
	ps->lookTarget = ENTITYNUM_NONE;
	ps->viewangles[ROLL] = 0;
	if (victim->health <= 0)
	{
		if (eaten)
			ps->eFlags |= EF_NODRAW;
		else
			ps->legsTimer = ps->torsoTimer = 0;
		self->useDebounceTime = 0;
		return;
	}
	if (victim->s.number < MAX_CLIENTS)
	{
		if (!NPC_PlayerInPlay(victim))
			return;
		self->lastEnemy = victim;
		TIMER_Set(self, "attackDebounce", Q_irand(2000,4000+(2-Com_Clampi(0,2,g_npcspskill.integer))*2000));
	}
	if (victim->NPC)
		victim->NPC->nextBStateThink = level.time;

	// Let the captive fall from the hand unless it would leave them
	// inside the Rancor. Use the same clear spot when restoring a save.
	vec3_t landing;
	if (G_MonsterLanding(self, victim, landing) &&
		(fabsf(ps->origin[0]-landing[0]) > 1 || fabsf(ps->origin[1]-landing[1]) > 1))
	{
		G_SetOrigin(victim, landing);
		VectorCopy(landing, ps->origin);
		trap->LinkEntity((sharedEntity_t *)victim);
	}
	ps->viewangles[PITCH] = 0;
	SetClientViewAngle(victim, ps->viewangles);
	G_SetAngles(victim, ps->viewangles);
	VectorClear(ps->velocity);
	ps->legsTimer = ps->torsoTimer = 0;
	ps->groundEntityNum = ENTITYNUM_NONE;
}

static qboolean Rancor_CanGrab(gentity_t *victim)
{
	const playerState_t *ps = &victim->client->ps;
	return victim->health > 0 && !(victim->flags & FL_NOTARGET) &&
		(victim->NPC || NPC_PlayerInPlay(victim)) &&
		!victim->m_pVehicle && !ps->m_iVehicleNum && !ps->emplacedIndex &&
		!ps->duelInProgress && !ps->heldByClient && ps->saberLockTime <= level.time &&
		!victim->client->grappleState && ps->pm_type == PM_NORMAL &&
		!JAR_MP_ActorControlled(victim);
}

extern qboolean G_EntIsBreakable(int entityNum);
extern void G_UcmdMoveForDir(gentity_t *self, usercmd_t *cmd, vec3_t dir);

// Single-player can reserve scenery for a named attacker. Do not let a
// second creature open a story gate, or turn a weapon puzzle into a shortcut.
static gentity_t *Rancor_Breakable(gentity_t *self, int n)
{
	if (n < MAX_CLIENTS || n >= ENTITYNUM_WORLD)
		return NULL;
	gentity_t *item = &g_entities[n];
	if (!item->inuse || item->client || !item->takedamage || item->health <= 0 ||
		(item->flags & (FL_GODMODE | FL_SHIELDED | FL_DMG_BY_SABER_ONLY | FL_DMG_BY_HEAVY_WEAP_ONLY)) ||
		!VALIDSTRING(item->classname) || !G_EntIsBreakable(n))
		return NULL;
	if (VALIDSTRING(item->NPC_targetname) && (!VALIDSTRING(self->targetname) ||
		Q_stricmp(item->NPC_targetname, self->targetname)))
		return NULL;
	return item;
}

// Trace the hand through its arc and from the body to this frame's hand.
// Neither a navigation trace nor a target behind the wall causes damage.
static void Rancor_StrikeBrush(gentity_t *self, const vec3_t hand, qboolean smash)
{
	vec3_t from;
	trace_t tr;
	VectorCopy(self->r.currentOrigin, from);
	if (!smash)
		from[2] += self->r.maxs[2] * 0.5f;
	const float reach = 320 * Rancor_Scale(self);
	// A teleport or a load can invalidate the previous hand sample.
	const int first = DistanceSquared(self->pos3, from) <= reach * reach ? 0 : 1;
	for (int pass = first; pass < 2; ++pass)
	{
		trap->Trace(&tr, pass ? from : self->pos3, NULL, NULL, hand, self->s.number,
		            CONTENTS_SOLID | CONTENTS_BODY, qfalse, 0, 0);
		gentity_t *item = Rancor_Breakable(self, tr.entityNum);
		if (!item) continue;
		G_Damage(item, self, self, vec3_origin, tr.endpos, smash || pass ? 200 : 100, 0, MOD_MELEE);
		break;
	}
	VectorCopy(hand, self->pos3);
}

static void Rancor_Swing(int bolt, qboolean tryGrab)
{
	int			radiusEntNums[128];
	int			numEnts;
	const float	radius = Rancor_Mutant(NPCS.NPC) ? 200 : 88;
	const float	radiusSquared = (radius*radius);
	int			i;
	vec3_t		boltOrg;

	if (bolt < 0 || !NPCS.NPC->ghoul2)
		return;
	numEnts = NPC_GetEntsNearBolt(radiusEntNums, radius, bolt, boltOrg);
	Rancor_StrikeBrush(NPCS.NPC, boltOrg, qfalse);

	for ( i = 0; i < numEnts; i++ )
	{
		gentity_t *radiusEnt = &g_entities[radiusEntNums[i]];
		if ( !radiusEnt->inuse )
		{
			continue;
		}

		if ( radiusEnt == NPCS.NPC )
		{//Skip the rancor ent
			continue;
		}

		if ( radiusEnt->client == NULL )
		{//must be a client
			continue;
		}

		if ( (radiusEnt->client->ps.eFlags2&EF2_HELD_BY_MONSTER) )
		{//can't be one already being held
			continue;
		}

		if (DistanceSquared(radiusEnt->r.currentOrigin, boltOrg) <= radiusSquared &&
			!(radiusEnt->s.eFlags & EF_NODRAW) && NPC_ClearLOS4(radiusEnt))
		{
			if ( tryGrab && Rancor_CanGrab(radiusEnt)
				&& NPCS.NPC->count != 1 //don't have one in hand or in mouth already - FIXME: allow one in hand and any number in mouth!
				&& radiusEnt->client->NPC_class != CLASS_RANCOR
				&& radiusEnt->client->NPC_class != CLASS_GALAKMECH
				&& radiusEnt->client->NPC_class != CLASS_ATST
				&& radiusEnt->client->NPC_class != CLASS_GONK
				&& radiusEnt->client->NPC_class != CLASS_R2D2
				&& radiusEnt->client->NPC_class != CLASS_R5D2
				&& radiusEnt->client->NPC_class != CLASS_MARK1
				&& radiusEnt->client->NPC_class != CLASS_MARK2
				&& radiusEnt->client->NPC_class != CLASS_MOUSE
				&& radiusEnt->client->NPC_class != CLASS_PROBE
				&& radiusEnt->client->NPC_class != CLASS_SEEKER
				&& radiusEnt->client->NPC_class != CLASS_REMOTE
				&& radiusEnt->client->NPC_class != CLASS_SENTRY
				&& radiusEnt->client->NPC_class != CLASS_INTERROGATOR
				&& radiusEnt->client->NPC_class != CLASS_VEHICLE )
			{//grab
				if ( NPCS.NPC->count == 2 )
				{//have one in my mouth, remove him
					TIMER_Remove( NPCS.NPC, "clearGrabbed" );
					Rancor_DropVictim( NPCS.NPC );
				}
				if (NPCS.NPC->lastEnemy != radiusEnt || NPCS.NPC->enemy != radiusEnt)
					NPCS.NPC->useDebounceTime = 0;
				NPCS.NPC->enemy = radiusEnt;
				radiusEnt->client->ps.eFlags2 |= EF2_HELD_BY_MONSTER;
				radiusEnt->client->ps.groundEntityNum = ENTITYNUM_NONE;
				VectorClear(radiusEnt->client->ps.velocity);
				radiusEnt->client->ps.hasLookTarget = qtrue;
				radiusEnt->client->ps.lookTarget = NPCS.NPC->s.number;
				NPCS.NPC->activator = radiusEnt;//remember him
				NPCS.NPC->count = 1;//in my hand
				//wait to attack
				TIMER_Set( NPCS.NPC, "attacking", NPCS.NPC->client->ps.legsTimer + Q_irand(500, 2500) );
				if ( radiusEnt->health > 0 && radiusEnt->pain )
				{//do pain on enemy
					radiusEnt->pain( radiusEnt, NPCS.NPC, 100 );
					//GEntity_PainFunc( radiusEnt, NPC, NPC, radiusEnt->r.currentOrigin, 0, MOD_CRUSH );
				}
				else if ( radiusEnt->client )
				{
					radiusEnt->client->ps.forceHandExtend = HANDEXTEND_NONE;
					radiusEnt->client->ps.forceHandExtendTime = 0;
					NPC_SetAnim( radiusEnt, SETANIM_BOTH, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				}
			}
			else
			{//smack
				vec3_t pushDir;
				vec3_t angs;

				G_Sound( radiusEnt, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/swipehit.wav" ) );
				//actually push the enemy
				/*
				//VectorSubtract( radiusEnt->r.currentOrigin, boltOrg, pushDir );
				VectorSubtract( radiusEnt->r.currentOrigin, NPC->r.currentOrigin, pushDir );
				pushDir[2] = Q_flrand( 100, 200 );
				VectorNormalize( pushDir );
				*/
				VectorCopy( NPCS.NPC->client->ps.viewangles, angs );
				angs[YAW] += flrand( 25, 50 );
				angs[PITCH] = flrand( -25, -15 );
				AngleVectors( angs, pushDir, NULL, NULL );
				if ( radiusEnt->client->NPC_class != CLASS_RANCOR
					&& radiusEnt->client->NPC_class != CLASS_ATST )
				{
					G_Damage( radiusEnt, NPCS.NPC, NPCS.NPC, vec3_origin, radiusEnt->r.currentOrigin, Q_irand( 25, 40 ), DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK, MOD_MELEE );
					G_Throw( radiusEnt, pushDir, 250 );
					if ( radiusEnt->health > 0 )
					{//do pain on enemy
						G_Knockdown( radiusEnt );//, NPC, pushDir, 100, qtrue );
					}
				}
			}
		}
	}
}

void Rancor_Smash( void )
{
	int			radiusEntNums[128];
	int			numEnts;
	const float	radius = Rancor_Mutant(NPCS.NPC) ? 256 : 128;
	const float	halfRadSquared = ((radius/2)*(radius/2));
	const float	radiusSquared = (radius*radius);
	float		distSq;
	int			i;
	vec3_t		boltOrg;

	AddSoundEvent( NPCS.NPC, NPCS.NPC->r.currentOrigin, 512, AEL_DANGER, qfalse );//, qtrue );

	numEnts = NPC_GetEntsNearBolt( radiusEntNums, radius, NPCS.NPC->client->renderInfo.handLBolt, boltOrg );
	Rancor_StrikeBrush(NPCS.NPC, boltOrg, qtrue);

	for ( i = 0; i < numEnts; i++ )
	{
		gentity_t *radiusEnt = &g_entities[radiusEntNums[i]];
		if ( !radiusEnt->inuse )
		{
			continue;
		}

		if ( radiusEnt == NPCS.NPC )
		{//Skip the rancor ent
			continue;
		}

		if ( radiusEnt->client == NULL )
		{//must be a client
			continue;
		}

		if ( (radiusEnt->client->ps.eFlags2&EF2_HELD_BY_MONSTER) )
		{//can't be one being held
			continue;
		}

		distSq = DistanceSquared( radiusEnt->r.currentOrigin, boltOrg );
		if (distSq <= radiusSquared && !(radiusEnt->s.eFlags & EF_NODRAW) && NPC_ClearLOS4(radiusEnt))
		{
			G_Sound( radiusEnt, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/swipehit.wav" ) );
			if ( distSq < halfRadSquared )
			{//close enough to do damage, too
				G_Damage( radiusEnt, NPCS.NPC, NPCS.NPC, vec3_origin, radiusEnt->r.currentOrigin,
					Rancor_Mutant(NPCS.NPC) ? Q_irand(40,55) : Q_irand(10,25), DAMAGE_NO_KNOCKBACK, MOD_MELEE);
			}
			if ( radiusEnt->health > 0
				&& radiusEnt->client
				&& radiusEnt->client->NPC_class != CLASS_RANCOR
				&& radiusEnt->client->NPC_class != CLASS_ATST )
			{
				if ( distSq < halfRadSquared
					|| radiusEnt->client->ps.groundEntityNum != ENTITYNUM_NONE )
				{//within range of my fist or withing ground-shaking range and not in the air
					G_Knockdown( radiusEnt );//, NPC, vec3_origin, 100, qtrue );
				}
			}
		}
	}
}

void Rancor_Bite( void )
{
	int			radiusEntNums[128];
	int			numEnts;
	const float	radius = 100;
	const float	radiusSquared = (radius*radius);
	int			i;
	vec3_t		boltOrg;

	if (!NPCS.NPC->ghoul2 || NPCS.NPC->client->renderInfo.torsoBolt < 0)
		return;
	numEnts = NPC_GetEntsNearBolt( radiusEntNums, radius, NPCS.NPC->client->renderInfo.torsoBolt, boltOrg );

	for ( i = 0; i < numEnts; i++ )
	{
		gentity_t *radiusEnt = &g_entities[radiusEntNums[i]];
		if ( !radiusEnt->inuse )
		{
			continue;
		}

		if ( radiusEnt == NPCS.NPC )
		{//Skip the rancor ent
			continue;
		}

		if ( radiusEnt->client == NULL )
		{//must be a client
			continue;
		}

		if ( (radiusEnt->client->ps.eFlags2&EF2_HELD_BY_MONSTER) )
		{//can't be one already being held
			continue;
		}

		if (DistanceSquared(radiusEnt->r.currentOrigin, boltOrg) <= radiusSquared &&
			!(radiusEnt->s.eFlags & EF_NODRAW) && NPC_ClearLOS4(radiusEnt))
		{
			G_Damage(radiusEnt, NPCS.NPC, NPCS.NPC, vec3_origin, radiusEnt->r.currentOrigin,
				Rancor_Mutant(NPCS.NPC) ? Q_irand(35,50) : Q_irand(15,30), DAMAGE_NO_KNOCKBACK, MOD_MELEE);
			if ( radiusEnt->health <= 0 && radiusEnt->client )
			{//killed them, chance of dismembering
				if ( !Q_irand( 0, 1 ) )
				{//bite something off
					int hitLoc = Q_irand( G2_MODELPART_HEAD, G2_MODELPART_RLEG );
					if ( hitLoc == G2_MODELPART_HEAD )
					{
						NPC_SetAnim( radiusEnt, SETANIM_BOTH, BOTH_DEATH17, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
					}
					else if ( hitLoc == G2_MODELPART_WAIST )
					{
						NPC_SetAnim( radiusEnt, SETANIM_BOTH, BOTH_DEATHBACKWARD2, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
					}
					//radiusEnt->client->dismembered = qfalse;
					//FIXME: the limb should just disappear, cuz I ate it
					G_Dismember( radiusEnt, NPCS.NPC, radiusEnt->r.currentOrigin, hitLoc, 90, 0, radiusEnt->client->ps.torsoAnim, qtrue);
					//G_DoDismemberment( radiusEnt, radiusEnt->r.currentOrigin, MOD_SABER, 1000, hitLoc, qtrue );
				}
			}
			G_Sound( radiusEnt, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/chomp.wav" ) );
		}
	}
}
//------------------------------
extern void TossClientItems( gentity_t *self );
static void Rancor_CheckAnimDamage(gentity_t *self)
{
	const int anim = self->client->ps.legsAnim;
	const int left = self->client->ps.legsTimer;
	renderInfo_t *ri = &self->client->renderInfo;
	if (anim == BOTH_ATTACK2 || anim == BOTH_ATTACK10 || anim == BOTH_ATTACK11)
	{
		if (left >= 1100 && left <= 1550)
			Rancor_Swing(ri->handRBolt, left < 1200 || left > 1350 || !Q_irand(0, 2));
	}
	else if (anim == BOTH_ATTACK5)
	{
		if (left >= 750 && left <= 1300)
			Rancor_Swing(ri->handLBolt, qfalse);
		else if (left >= 1700 && left <= 2300)
			Rancor_Swing(ri->handRBolt, qfalse);
	}
}

static void Rancor_Attack(float distance, qboolean doCharge, const gentity_t *obstacle)
{
	if (!TIMER_Exists(NPCS.NPC, "attacking") &&
		(NPCS.NPC->count || TIMER_Done(NPCS.NPC, "attackDebounce")))
	{
		VectorCopy(NPCS.NPC->r.currentOrigin, NPCS.NPC->pos3);
		if ( NPCS.NPC->count == 2 && NPCS.NPC->activator )
		{
		}
		else if ( NPCS.NPC->count == 1 && NPCS.NPC->activator )
		{//holding enemy
			if ( NPCS.NPC->activator->health > 0 && Q_irand( 0, 1 ) )
			{//quick bite
				NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_ATTACK1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				TIMER_Set( NPCS.NPC, "attack_dmg", 450 );
			}
			else
			{//full eat
				NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_ATTACK3, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				TIMER_Set( NPCS.NPC, "attack_dmg", 900 );
				//Make victim scream in fright
				if ( NPCS.NPC->activator->health > 0 && NPCS.NPC->activator->client )
				{
					G_AddEvent( NPCS.NPC->activator, Q_irand(EV_DEATH1, EV_DEATH3), 0 );
					NPC_SetAnim( NPCS.NPC->activator, SETANIM_TORSO, BOTH_FALLDEATH1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
					if ( NPCS.NPC->activator->NPC )
					{//no more thinking for you
						TossClientItems( NPCS.NPC );
						NPCS.NPC->activator->NPC->nextBStateThink = Q3_INFINITE;
					}
				}
			}
		}
		else if (NPCS.NPC->enemy->health > 0 && doCharge)
		{
			Rancor_Charge(NPCS.NPC, distance);
		}
		else if (!Q_irand(0, 1))
		{
			NPC_SetAnim(NPCS.NPC, SETANIM_BOTH, BOTH_MELEE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
			TIMER_Set(NPCS.NPC, "attack_dmg", 900);
		}
		else if (obstacle || Rancor_Mutant(NPCS.NPC) ||
			distance >= NPCS.NPC->r.maxs[0] + MIN_DISTANCE * Rancor_Scale(NPCS.NPC) - 64)
		{
			int grab = Rancor_AimHeight(NPCS.NPC, BOTH_ATTACK2, BOTH_ATTACK10, BOTH_ATTACK11);
			if (obstacle)
			{
				const float center = 0.5f * (obstacle->r.absmin[2] + obstacle->r.absmax[2]);
				const float height = (center - NPCS.NPC->r.currentOrigin[2]) / Rancor_Scale(NPCS.NPC);
				grab = height >= 128 ? BOTH_ATTACK11 : height >= 64 ? BOTH_ATTACK10 : BOTH_ATTACK2;
			}
			NPC_SetAnim(NPCS.NPC, SETANIM_BOTH, grab, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
			if (!obstacle) Rancor_Rest(NPCS.NPC);
		}
		else
		{
			NPCS.ucmd.forwardmove = -64;
			return;
		}
		TIMER_Set( NPCS.NPC, "attacking", NPCS.NPC->client->ps.legsTimer + Q_flrand(0.0f, 1.0f) * 200 );
	}

	// Need to do delayed damage since the attack animations encapsulate multiple mini-attacks

	if ( TIMER_Done2( NPCS.NPC, "attack_dmg", qtrue ) )
	{
		vec3_t shakePos;
		switch ( NPCS.NPC->client->ps.legsAnim )
		{
		case BOTH_MELEE1:
			if (!NPCS.NPC->ghoul2 || NPCS.NPC->client->renderInfo.handLBolt < 0)
				break;
			Rancor_Smash();
			G_GetBoltPosition( NPCS.NPC, NPCS.NPC->client->renderInfo.handLBolt, shakePos, 0 );
			G_ScreenShake( shakePos, NULL, 4.0f, 1000, qfalse );
			//CGCam_Shake( 1.0f*playerDist/128.0f, 1000 );
			break;
		case BOTH_MELEE2:
			Rancor_Bite();
			TIMER_Set( NPCS.NPC, "attack_dmg2", 450 );
			break;
		case BOTH_ATTACK1:
			if ( NPCS.NPC->count == 1 && NPCS.NPC->activator )
			{
				G_Damage( NPCS.NPC->activator, NPCS.NPC, NPCS.NPC, vec3_origin, NPCS.NPC->activator->r.currentOrigin, Q_irand( 25, 40 ), DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK, MOD_MELEE );
				if ( NPCS.NPC->activator->health <= 0 )
				{//killed him
					//make it look like we bit his head off
					//NPC->activator->client->dismembered = qfalse;
					G_Dismember( NPCS.NPC->activator, NPCS.NPC, NPCS.NPC->activator->r.currentOrigin, G2_MODELPART_HEAD, 90, 0, NPCS.NPC->activator->client->ps.torsoAnim, qtrue);
					//G_DoDismemberment( NPC->activator, NPC->activator->r.currentOrigin, MOD_SABER, 1000, HL_HEAD, qtrue );
					NPCS.NPC->activator->client->ps.forceHandExtend = HANDEXTEND_NONE;
					NPCS.NPC->activator->client->ps.forceHandExtendTime = 0;
					NPC_SetAnim( NPCS.NPC->activator, SETANIM_BOTH, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				}
				G_Sound( NPCS.NPC->activator, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/chomp.wav" ) );
			}
			break;
		case BOTH_ATTACK3:
			if ( NPCS.NPC->count == 1 && NPCS.NPC->activator )
			{
				//cut in half
				if ( NPCS.NPC->activator->client )
				{
					//NPC->activator->client->dismembered = qfalse;
					G_Dismember( NPCS.NPC->activator, NPCS.NPC, NPCS.NPC->activator->r.currentOrigin, G2_MODELPART_WAIST, 90, 0, NPCS.NPC->activator->client->ps.torsoAnim, qtrue);
					//G_DoDismemberment( NPC->activator, NPC->enemy->r.currentOrigin, MOD_SABER, 1000, HL_WAIST, qtrue );
				}
				//KILL
				G_Damage( NPCS.NPC->activator, NPCS.NPC, NPCS.NPC, vec3_origin, NPCS.NPC->activator->r.currentOrigin, NPCS.NPC->activator->health+10, DAMAGE_NO_PROTECTION|DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK|DAMAGE_NO_HIT_LOC, MOD_MELEE );
				if ( NPCS.NPC->activator->client )
				{
					NPCS.NPC->activator->client->ps.forceHandExtend = HANDEXTEND_NONE;
					NPCS.NPC->activator->client->ps.forceHandExtendTime = 0;
					NPC_SetAnim( NPCS.NPC->activator, SETANIM_BOTH, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
				}
				TIMER_Set( NPCS.NPC, "attack_dmg2", 1350 );
				G_Sound( NPCS.NPC->activator, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/swipehit.wav" ) );
				G_AddEvent( NPCS.NPC->activator, EV_JUMP, NPCS.NPC->activator->health );
			}
			break;
		}
	}
	else if ( TIMER_Done2( NPCS.NPC, "attack_dmg2", qtrue ) )
	{
		switch ( NPCS.NPC->client->ps.legsAnim )
		{
		case BOTH_MELEE1:
			break;
		case BOTH_MELEE2:
			Rancor_Bite();
			break;
		case BOTH_ATTACK1:
			break;
		case BOTH_ATTACK2:
			break;
		case BOTH_ATTACK3:
			if ( NPCS.NPC->count == 1 && NPCS.NPC->activator )
			{//swallow victim
				G_Sound( NPCS.NPC->activator, CHAN_AUTO, G_SoundIndex( "sound/chars/rancor/chomp.wav" ) );
				//FIXME: sometimes end up with a live one in our mouths?
				//just make sure they're dead
				if ( NPCS.NPC->activator->health > 0 )
				{
					//cut in half
					//NPC->activator->client->dismembered = qfalse;
					G_Dismember( NPCS.NPC->activator, NPCS.NPC, NPCS.NPC->activator->r.currentOrigin, G2_MODELPART_WAIST, 90, 0, NPCS.NPC->activator->client->ps.torsoAnim, qtrue);
					//G_DoDismemberment( NPC->activator, NPC->enemy->r.currentOrigin, MOD_SABER, 1000, HL_WAIST, qtrue );
					//KILL
					G_Damage( NPCS.NPC->activator, NPCS.NPC, NPCS.NPC, vec3_origin, NPCS.NPC->activator->r.currentOrigin, NPCS.NPC->activator->health+10, DAMAGE_NO_PROTECTION|DAMAGE_NO_ARMOR|DAMAGE_NO_KNOCKBACK|DAMAGE_NO_HIT_LOC, MOD_MELEE );
					NPCS.NPC->activator->client->ps.forceHandExtend = HANDEXTEND_NONE;
					NPCS.NPC->activator->client->ps.forceHandExtendTime = 0;
					NPC_SetAnim( NPCS.NPC->activator, SETANIM_BOTH, BOTH_SWIM_IDLE1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
					G_AddEvent( NPCS.NPC->activator, EV_JUMP, NPCS.NPC->activator->health );
				}
				if ( NPCS.NPC->activator->client )
				{//*sigh*, can't get tags right, just remove them?
					NPCS.NPC->activator->client->ps.eFlags |= EF_NODRAW;
				}
				NPCS.NPC->count = 2;
				TIMER_Set( NPCS.NPC, "clearGrabbed", 2600 );
			}
			break;
		}
	}

	// Just using this to remove the attacking flag at the right time
	TIMER_Done2( NPCS.NPC, "attacking", qtrue );
}

//----------------------------------
// The first catch of a player is an inspection. A new target gets
// their own chance to escape even if the last player was already held.
static qboolean Rancor_Inspect(gentity_t *self)
{
	if (self->count != 1 || self->activator->s.number >= MAX_CLIENTS)
		return qfalse;

	playerState_t *ps = &self->client->ps;
	const int flags = SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD;
	if (ps->legsAnim == BOTH_HOLD_DROP)
	{
		Rancor_DropVictim(self);
		return qtrue;
	}
	if (TIMER_Exists(self, "rancorSniff"))
	{
		if (TIMER_Done(self, "rancorSniff"))
		{
			NPC_SetAnim(self, SETANIM_BOTH, BOTH_HOLD_DROP, flags);
			if (ps->legsAnim != BOTH_HOLD_DROP)
				Rancor_DropVictim(self);
		}
		return qtrue;
	}
	if (self->useDebounceTime)
		return qfalse;
	if (TIMER_Done(self, "attacking"))
	{
		NPC_SetAnim(self, SETANIM_BOTH, BOTH_HOLD_SNIFF, flags);
		const int duration = ps->legsTimer + Q_irand(500,2000);
		self->useDebounceTime = level.time + duration;
		TIMER_Set(self, "rancorSniff", duration - 100);
	}
	return qtrue;
}

// Check the full hull on the way back to an enemy who just took cover.
// When the obstacle is in reach, keep the victim as our combat target
// and aim the swing at the obstruction instead.
static qboolean Rancor_PursueBehindCover(gentity_t *self)
{
	if (!self->enemy || !self->enemy->inuse || !self->enemy->client || self->enemy->health <= 0 ||
		(self->enemy->s.number < MAX_CLIENTS && !NPC_PlayerInPlay(self->enemy)) ||
		(self->enemy->flags & FL_NOTARGET) || (self->NPC->scriptFlags & SCF_DONT_FIRE) ||
		NPCS.NPCInfo->localState == LSTATE_WAITING || !TIMER_Done(self, "takingPain"))
		return qfalse;

	vec3_t dir, end;
	trace_t tr;
	VectorSubtract(self->enemy->r.currentOrigin, self->r.currentOrigin, dir);
	dir[2] = 0;
	const float length = fminf(VectorNormalize(dir), 512.0f);
	if (length < 1.0f) return qfalse;
	VectorMA(self->r.currentOrigin, length, dir, end);
	trap->Trace(&tr, self->r.currentOrigin, self->r.mins, self->r.maxs, end, self->s.number,
	            self->clipmask | CONTENTS_BOTCLIP, qfalse, 0, 0);
	gentity_t *barrier = Rancor_Breakable(self, tr.entityNum);
	if (!barrier || tr.allsolid || tr.startsolid)
		return qfalse;

	const float distance = tr.fraction * length;
	if (distance > 64 && TIMER_Done(self, "attacking"))
	{
		// Do not bypass normal navigation when the ground falls away.
		vec3_t foot;
		VectorMA(self->r.currentOrigin, 64, dir, end);
		VectorCopy(end, foot);
		foot[2] += self->r.mins[2] - STEPSIZE - 1;
		trap->Trace(&tr, end, NULL, NULL, foot, self->s.number, MASK_SOLID, qfalse, 0, 0);
		if (tr.fraction == 1 || tr.startsolid || tr.plane.normal[2] < 0.7f)
			return qfalse;
		NPCS.NPCInfo->combatMove = qtrue;
		self->client->ps.speed = NPCS.NPCInfo->stats.runSpeed;
		G_UcmdMoveForDir(self, &NPCS.ucmd, dir);
	}
	else
	{
		TIMER_Remove(self, "attackDebounce");
		Rancor_Attack(distance, qfalse, barrier);
	}
	NPC_FacePosition(end, qfalse);
	NPC_UpdateAngles(qtrue, qtrue);
	return qtrue;
}

void Rancor_Combat( void )
{
	if (NPCS.NPC->count)
	{
		if (TIMER_Done2(NPCS.NPC, "takingPain", qtrue))
			NPCS.NPCInfo->localState = LSTATE_CLEAR;
		else if (!Rancor_Inspect(NPCS.NPC))
			Rancor_Attack(0, qfalse, NULL);
		NPC_UpdateAngles(qtrue, qtrue);
		return;
	}

	if (Rancor_PursueBehindCover(NPCS.NPC)) return;

	// If we cannot see our target or we have somewhere to go, then do that
	if ( !NPC_ClearLOS4( NPCS.NPC->enemy ) )//|| UpdateGoal( ))
	{
		NPCS.NPCInfo->combatMove = qtrue;
		NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
		NPCS.NPCInfo->goalRadius = MIN_DISTANCE;//MAX_DISTANCE;	// just get us within combat range

		if ( !NPC_MoveToGoal( qtrue ) )
		{//couldn't go after him?  Look for a new one
			TIMER_Set( NPCS.NPC, "lookForNewEnemy", 0 );
			NPCS.NPCInfo->consecutiveBlockedMoves++;
		}
		else
		{
			NPCS.NPCInfo->consecutiveBlockedMoves = 0;
		}
		return;
	}

	// Sometimes I have problems with facing the enemy I'm attacking, so force the issue so I don't look dumb
	NPC_FaceEnemy( qtrue );

	{
		float	distance;
		qboolean	advance;
		qboolean	doCharge;

		distance	= Distance( NPCS.NPC->r.currentOrigin, NPCS.NPC->enemy->r.currentOrigin );
		advance = distance > NPCS.NPC->r.maxs[0] + MIN_DISTANCE * Rancor_Scale(NPCS.NPC);
		doCharge = qfalse;
		if (advance && TIMER_Done(NPCS.NPC, "attackDebounce") &&
			Rancor_InChargeRange(NPCS.NPC, NPCS.NPC->enemy))
		{
			const int chance = Rancor_Mutant(NPCS.NPC) ? 5 - Com_Clampi(0,2,g_npcspskill.integer) : 9;
			if (!Q_irand(0, chance))
			{
				doCharge = qtrue;
				advance = qfalse;
			}
		}
		if (( advance /*|| NPCInfo->localState == LSTATE_WAITING*/ ) && TIMER_Done( NPCS.NPC, "attacking" )) // waiting monsters can't attack
		{
			if ( TIMER_Done2( NPCS.NPC, "takingPain", qtrue ))
			{
				NPCS.NPCInfo->localState = LSTATE_CLEAR;
			}
			else
			{
				Rancor_Move( qtrue );
			}
		}
		else
		{
			Rancor_Attack(distance, doCharge, NULL);
		}
	}
}

/*
-------------------------
NPC_Rancor_Pain
-------------------------
*/
void NPC_Rancor_Pain( gentity_t *self, gentity_t *attacker, int damage )
{
	qboolean hitByRancor = qfalse;
	if (!TIMER_Done(self, "breathAttack") || (self->NPC && self->NPC->ignorePain))
		return;
	if ( attacker&&attacker->client&&attacker->client->NPC_class==CLASS_RANCOR )
	{
		hitByRancor = qtrue;
	}
	if ( attacker
		&& attacker->inuse
		&& attacker != self->enemy
		&& !(attacker->flags&FL_NOTARGET) )
	{
		if ( !self->count )
		{
			if ( (NPC_PlayerInPlay(attacker) && !Q_irand(0,3))
				|| !self->enemy
				|| self->enemy->health == 0
				|| (self->enemy->client&&self->enemy->client->NPC_class == CLASS_RANCOR)
				|| (self->NPC && self->NPC->consecutiveBlockedMoves>=10 && DistanceSquared( attacker->r.currentOrigin, self->r.currentOrigin ) < DistanceSquared( self->enemy->r.currentOrigin, self->r.currentOrigin )) )
			{//if my enemy is dead (or attacked by player) and I'm not still holding/eating someone, turn on the attacker
				//FIXME: if can't nav to my enemy, take this guy if I can nav to him
				self->useDebounceTime = 0;
				G_SetEnemy( self, attacker );
				TIMER_Set( self, "lookForNewEnemy", Q_irand( 5000, 15000 ) );
				if ( hitByRancor )
				{//stay mad at this Rancor for 2-5 secs before looking for attacker enemies
					TIMER_Set( self, "rancorInfight", Q_irand( 2000, 5000 ) );
				}

			}
		}
	}
	if ( (hitByRancor|| (self->count==1&&self->activator&&!Q_irand(0,4)) || Q_irand( 0, 200 ) < damage )//hit by rancor, hit while holding live victim, or took a lot of damage
		&& self->client->ps.legsAnim != BOTH_STAND1TO2
		&& TIMER_Done( self, "takingPain" ) )
	{
		if ( !Rancor_CheckRoar( self ) )
		{
			if ( self->client->ps.legsAnim != BOTH_MELEE1
				&& self->client->ps.legsAnim != BOTH_MELEE2
				&& self->client->ps.legsAnim != BOTH_ATTACK2
				&& self->client->ps.legsAnim != BOTH_ATTACK10
				&& self->client->ps.legsAnim != BOTH_ATTACK11 )
			{//cant interrupt one of the big attack anims
				/*
				if ( self->count != 1
					|| attacker == self->activator
					|| (self->client->ps.legsAnim != BOTH_ATTACK1&&self->client->ps.legsAnim != BOTH_ATTACK3) )
				*/
				{//if going to bite our victim, only victim can interrupt that anim
					if ( self->health > 100 || hitByRancor )
					{
						TIMER_Remove( self, "attacking" );

						VectorCopy( self->NPC->lastPathAngles, self->s.angles );

						if ( self->count == 1 )
						{
							NPC_SetAnim( self, SETANIM_BOTH, BOTH_PAIN2, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
						}
						else
						{
							NPC_SetAnim( self, SETANIM_BOTH, BOTH_PAIN1, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD );
						}
						TIMER_Set( self, "takingPain", self->client->ps.legsTimer+Q_irand(0, 500) );

						if ( self->NPC )
						{
							self->NPC->localState = LSTATE_WAITING;
						}
					}
				}
			}
		}
		//let go
		/*
		if ( !Q_irand( 0, 3 ) && self->count == 1 )
		{
			Rancor_DropVictim( self );
		}
		*/
	}
}

//if he's stepping on things then crush them -rww
void Rancor_Crush(void)
{
	gentity_t *crush;

	if (!NPCS.NPC ||
		!NPCS.NPC->client ||
		NPCS.NPC->client->ps.groundEntityNum >= ENTITYNUM_WORLD)
	{ //nothing to crush
		return;
	}

	crush = &g_entities[NPCS.NPC->client->ps.groundEntityNum];
	if (crush->inuse && crush->client && !crush->localAnimIndex)
	{ //a humanoid, smash them good.
		G_Damage(crush, NPCS.NPC, NPCS.NPC, NULL, NPCS.NPC->r.currentOrigin, 200, 0, MOD_CRUSH);
	}
}

/*
-------------------------
NPC_BSRancor_Default
-------------------------
*/
void NPC_BSRancor_Default( void )
{
	AddSightEvent( NPCS.NPC, NPCS.NPC->r.currentOrigin, 1024, AEL_DANGER_GREAT, 50 );

	// A checkpoint, disconnect or revive can replace either body while
	// an attack is winding up. Never apply its damage to a reused slot.
	gentity_t *self = NPCS.NPC;
	if (self->count &&
		(!G_MonsterLinked(self, self->activator) ||
		 (self->activator->s.number < MAX_CLIENTS && self->activator->health > 0 &&
		  !NPC_PlayerInPlay(self->activator))))
		Rancor_DropVictim(self);
	Rancor_Crush();
	Rancor_CheckAnimDamage(NPCS.NPC);
	if (Rancor_Breath(NPCS.NPC))
	{
		NPC_UpdateAngles(qtrue, qtrue);
		return;
	}

	self->client->ps.eFlags2 &= ~(EF2_USE_ALT_ANIM | EF2_GENERIC_NPC_FLAG);
	if (self->count)
	{
		self->client->ps.eFlags2 |= EF2_USE_ALT_ANIM;
		if (self->count == 2)
			self->client->ps.eFlags2 |= EF2_GENERIC_NPC_FLAG;

		if (TIMER_Done2(self, "clearGrabbed", qtrue) ||
			(self->count == 1 && self->client->ps.legsAnim == BOTH_PAIN2 &&
			 (!(self->spawnflags & 2) || self->activator->s.number < MAX_CLIENTS)))
			Rancor_DropVictim(self);
		else
			Rancor_Combat();
		return;
	}

	if ( !TIMER_Done( NPCS.NPC, "rageTime" ) )
	{//do nothing but roar first time we see an enemy
		AddSoundEvent( NPCS.NPC, NPCS.NPC->r.currentOrigin, 1024, AEL_DANGER_GREAT, qfalse );//, qfalse );
		NPC_FaceEnemy( qtrue );
		return;
	}
	if ( NPCS.NPC->enemy )
	{
		/*
		if ( NPC->enemy->client //enemy is a client
			&& (NPC->enemy->client->NPC_class == CLASS_UGNAUGHT || NPC->enemy->client->NPC_class == CLASS_JAWA )//enemy is a lowly jawa or ugnaught
			&& NPC->enemy->enemy != NPC//enemy's enemy is not me
			&& (!NPC->enemy->enemy || !NPC->enemy->enemy->client || NPC->enemy->enemy->client->NPC_class!=CLASS_RANCOR) )//enemy's enemy is not a client or is not a rancor (which is as scary as me anyway)
		{//they should be scared of ME and no-one else
			G_SetEnemy( NPC->enemy, NPC );
		}
		*/
		if ( TIMER_Done(NPCS.NPC,"angrynoise") )
		{
			G_Sound( NPCS.NPC, CHAN_AUTO, G_SoundIndex( va("sound/chars/rancor/misc/anger%d.wav", Q_irand(1, 3))) );

			TIMER_Set( NPCS.NPC, "angrynoise", Q_irand( 5000, 10000 ) );
		}
		else
		{
			AddSoundEvent( NPCS.NPC, NPCS.NPC->r.currentOrigin, 512, AEL_DANGER_GREAT, qfalse );//, qfalse );
		}
		if ( NPCS.NPC->count == 2 && NPCS.NPC->client->ps.legsAnim == BOTH_ATTACK3 )
		{//we're still chewing our enemy up
			NPC_UpdateAngles( qtrue, qtrue );
			return;
		}
		//else, if he's in our hand, we eat, else if he's on the ground, we keep attacking his dead body for a while
		if( NPCS.NPC->enemy->client && NPCS.NPC->enemy->client->NPC_class == CLASS_RANCOR )
		{//got mad at another Rancor, look for a valid enemy
			if ( TIMER_Done( NPCS.NPC, "rancorInfight" ) )
			{
				NPC_CheckEnemyExt( qtrue );
			}
		}
		else if ( !NPCS.NPC->count )
		{
			if ( ValidEnemy( NPCS.NPC->enemy ) == qfalse )
			{
				TIMER_Remove( NPCS.NPC, "lookForNewEnemy" );//make them look again right now
				if ( !NPCS.NPC->enemy->inuse || level.time - NPCS.NPC->enemy->s.time > Q_irand( 10000, 15000 ) )
				{//it's been a while since the enemy died, or enemy is completely gone, get bored with him
					NPCS.NPC->enemy = NULL;
					Rancor_Patrol();
					NPC_UpdateAngles( qtrue, qtrue );
					return;
				}
			}
			if ( TIMER_Done( NPCS.NPC, "lookForNewEnemy" ) )
			{
				gentity_t *newEnemy, *sav_enemy = NPCS.NPC->enemy;//FIXME: what about NPC->lastEnemy?
				NPCS.NPC->enemy = NULL;
				newEnemy = NPC_CheckEnemy( NPCS.NPCInfo->confusionTime < level.time, qfalse, qfalse );
				NPCS.NPC->enemy = sav_enemy;
				if ( newEnemy && newEnemy != sav_enemy )
				{//picked up a new enemy!
					NPCS.NPC->useDebounceTime = 0;
					NPCS.NPC->lastEnemy = NPCS.NPC->enemy;
					G_SetEnemy( NPCS.NPC, newEnemy );
					//hold this one for at least 5-15 seconds
					TIMER_Set( NPCS.NPC, "lookForNewEnemy", Q_irand( 5000, 15000 ) );
				}
				else
				{//look again in 2-5 secs
					TIMER_Set( NPCS.NPC, "lookForNewEnemy", Q_irand( 2000, 5000 ) );
				}
			}
		}
		Rancor_Combat();
	}
	else
	{
		if ( TIMER_Done(NPCS.NPC,"idlenoise") )
		{
			G_Sound( NPCS.NPC, CHAN_AUTO, G_SoundIndex( va("sound/chars/rancor/snort_%d.wav", Q_irand(1, 2))) );

			TIMER_Set( NPCS.NPC, "idlenoise", Q_irand( 2000, 4000 ) );
			AddSoundEvent( NPCS.NPC, NPCS.NPC->r.currentOrigin, 384, AEL_DANGER, qfalse );//, qfalse );
		}
		if ( NPCS.NPCInfo->scriptFlags & SCF_LOOK_FOR_ENEMIES )
		{
			Rancor_Patrol();
		}
		else
		{
			Rancor_Idle();
		}
	}

	NPC_UpdateAngles( qtrue, qtrue );
}
