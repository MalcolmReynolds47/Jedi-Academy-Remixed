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

#define	MIN_MELEE_RANGE		640
#define	MIN_MELEE_RANGE_SQR	( MIN_MELEE_RANGE * MIN_MELEE_RANGE )

#define MIN_DISTANCE		128
#define MIN_DISTANCE_SQR	( MIN_DISTANCE * MIN_DISTANCE )

#define TURN_OFF			0x00000100//G2SURFACEFLAG_NODESCENDANTS

#define LEFT_ARM_HEALTH 40
#define RIGHT_ARM_HEALTH 40

extern void G_SoundOnEnt( gentity_t *ent, soundChannel_t channel, const char *soundPath );
/*
-------------------------
NPC_ATST_Precache
-------------------------
*/
void NPC_ATST_Precache(void)
{
	G_SoundIndex( "sound/chars/atst/atst_damaged1" );
	G_SoundIndex( "sound/chars/atst/atst_damaged2" );

	G_EffectIndex("atst/main_muzzleflash");
	G_EffectIndex("atst/alt_muzzleflash");
	G_EffectIndex("atst/shot");
	G_EffectIndex("atst/wall_impact");
	G_EffectIndex("atst/side_main_shot");
	G_EffectIndex("atst/side_main_impact");
	G_EffectIndex("atst/side_alt_shot");
	G_EffectIndex("atst/side_alt_explosion");
	RegisterItem(BG_FindItemForWeapon(WP_TURRET));
	RegisterItem( BG_FindItemForWeapon( WP_BOWCASTER ));	//precache the weapon
	RegisterItem( BG_FindItemForWeapon( WP_ROCKET_LAUNCHER ));	//precache the weapon

	G_EffectIndex( "env/med_explode2" );
//	G_EffectIndex( "smaller_chunks" );
	G_EffectIndex( "blaster/smoke_bolton" );
	G_EffectIndex( "explosions/droidexplosion1" );
}

//-----------------------------------------------------------------
static const char *const atstSide[] = {"head_light_blaster_cann", "head_concussion_charger"};

static qboolean ATST_BarrelPoint(gentity_t *self, int barrel, vec3_t org)
{
	const renderInfo_t *rig = &self->client->renderInfo;
	if (!self->ghoul2 || self->ghoul2 != rig->lastG2) return qfalse;
	const int bolt = rig->walkerBolt[barrel - 1];
	vec3_t yaw = {0, self->client->ps.viewangles[YAW], 0};
	mdxaBone_t matrix;
	if (bolt < 0 || !trap->G2API_GetBoltMatrix(self->ghoul2, 0, bolt, &matrix,
		yaw, self->r.currentOrigin, level.time, NULL, self->modelScale))
		return qfalse;
	BG_GiveMeVectorFromMatrix(&matrix, ORIGIN, org);
	return qtrue;
}

static qboolean ATST_SideIntact(gentity_t *self, int side)
{
	return self->ghoul2 && trap->G2API_GetSurfaceRenderStatus(self->ghoul2, 0, atstSide[side]) == 0;
}

static void ATST_CheckCannon(gentity_t *self, int side, int health)
{
	if (self->locationDamage[side ? HL_ARM_RT : HL_ARM_LT] <= health || !ATST_SideIntact(self, side))
		return;
	vec3_t org, up = {0, 0, 1};
	if (G_HasFreeEntitySlots(3) && ATST_BarrelPoint(self, side + 3, org))
	{
		G_PlayEffectID(G_EffectIndex("env/med_explode2"), org, up);
		G_PlayEffectID(G_EffectIndex("blaster/smoke_bolton"), org, up);
	}
	NPC_SetSurfaceOnOff(self, atstSide[side], TURN_OFF);
}

void NPC_ATSTFire(gentity_t *self, qboolean alt)
{
	if (!self->enemy || !self->enemy->inuse || !self->client || self->health <= 0 ||
		(self->NPC->scriptFlags & SCF_DONT_FIRE) || (self->enemy->flags & FL_DONT_SHOOT))
		return;
	int barrel;
	if (DistanceHorizontalSquared(self->r.currentOrigin, self->enemy->r.currentOrigin) <= MIN_MELEE_RANGE_SQR)
	{
		barrel = self->count ? 1 : 2;
		self->count = !self->count;
	}
	else
	{
		if (!ATST_SideIntact(self, alt)) return;
		barrel = alt ? 4 : 3;
	}
	vec3_t origin, target, dir;
	if (!ATST_BarrelPoint(self, barrel, origin)) return;
	CalcEntitySpot(self->enemy, SPOT_HEAD, target);
	VectorSubtract(target, origin, dir);
	if (VectorNormalize(dir))
		G_FireWalkerBarrel(self, barrel, origin, dir);
}

void G_ATSTCheckPain( gentity_t *self, gentity_t *other, int damage )
{
	ATST_CheckCannon(self, 0, LEFT_ARM_HEALTH);
	ATST_CheckCannon(self, 1, RIGHT_ARM_HEALTH);

	if ( rand() & 1 )
	{
		G_SoundOnEnt( self, CHAN_LESS_ATTEN, "sound/chars/atst/atst_damaged1" );
	}
	else
	{
		G_SoundOnEnt( self, CHAN_LESS_ATTEN, "sound/chars/atst/atst_damaged2" );
	}

}
/*
-------------------------
NPC_ATST_Pain
-------------------------
*/
void NPC_ATST_Pain(gentity_t *self, gentity_t *attacker, int damage)
{
	G_ATSTCheckPain( self, attacker, damage );
	NPC_Pain( self, attacker, damage );
}

/*
-------------------------
ATST_Hunt
-------------------------`
*/
void ATST_Hunt( qboolean visible, qboolean advance )
{

	if ( NPCS.NPCInfo->goalEntity == NULL )
	{//hunt
		NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
	}

	NPCS.NPCInfo->combatMove = qtrue;

	NPC_MoveToGoal( qtrue );

}

/*
-------------------------
ATST_Ranged
-------------------------
*/
void ATST_Ranged( qboolean visible, qboolean advance, qboolean altAttack )
{

	if ( TIMER_Done( NPCS.NPC, "atkDelay" ) && visible )	// Attack?
	{
		TIMER_Set( NPCS.NPC, "atkDelay", Q_irand( 500, 3000 ) );

		if (altAttack)
		{
			NPCS.ucmd.buttons |= BUTTON_ATTACK|BUTTON_ALT_ATTACK;
		}
		else
		{
			NPCS.ucmd.buttons |= BUTTON_ATTACK;
		}
	}

	if ( NPCS.NPCInfo->scriptFlags & SCF_CHASE_ENEMIES )
	{
		ATST_Hunt( visible, advance );
	}
}

/*
-------------------------
ATST_Attack
-------------------------
*/
void ATST_Attack( void )
{
	qboolean	altAttack=qfalse;
	float		distance;
	distance_e	distRate;
	qboolean	visible;
	qboolean	advance;

	if ( NPC_CheckEnemyExt(qfalse) == qfalse )//!NPC->enemy )//
	{
		NPCS.NPC->enemy = NULL;
		return;
	}

	NPC_FaceEnemy( qtrue );

	// Rate our distance to the target, and our visibilty
	distance	= (int) DistanceHorizontalSquared( NPCS.NPC->r.currentOrigin, NPCS.NPC->enemy->r.currentOrigin );
	distRate	= ( distance > MIN_MELEE_RANGE_SQR ) ? DIST_LONG : DIST_MELEE;
	visible		= NPC_ClearLOS4( NPCS.NPC->enemy );
	advance		= (qboolean)(distance > MIN_DISTANCE_SQR);

	// If we cannot see our target, move to see it
	if ( visible == qfalse )
	{
		if ( NPCS.NPCInfo->scriptFlags & SCF_CHASE_ENEMIES )
		{
			ATST_Hunt( visible, advance );
			return;
		}
	}

	if (distRate == DIST_LONG)
	{
		const qboolean blaster = ATST_SideIntact(NPCS.NPC, 0);
		const qboolean charger = ATST_SideIntact(NPCS.NPC, 1);
		if (!blaster && !charger)
		{
			// Close to front gun range even after losing both side mounts.
			if (NPCS.NPCInfo->scriptFlags & SCF_CHASE_ENEMIES)
				ATST_Hunt(visible, advance);
			return;
		}
		altAttack = charger && (!blaster || Q_irand(0, 1));
	}

	NPC_FaceEnemy( qtrue );

	ATST_Ranged( visible, advance,altAttack );
}

/*
-------------------------
ATST_Patrol
-------------------------
*/
void ATST_Patrol( void )
{
	if ( NPC_CheckPlayerTeamStealth() )
	{
		NPC_UpdateAngles( qtrue, qtrue );
		return;
	}

	//If we have somewhere to go, then do that
	if (!NPCS.NPC->enemy)
	{
		if ( UpdateGoal() )
		{
			NPCS.ucmd.buttons |= BUTTON_WALKING;
			NPC_MoveToGoal( qtrue );
			NPC_UpdateAngles( qtrue, qtrue );
		}
	}

}

/*
-------------------------
ATST_Idle
-------------------------
*/
void ATST_Idle( void )
{

	NPC_BSIdle();

	NPC_SetAnim( NPCS.NPC, SETANIM_BOTH, BOTH_STAND1, SETANIM_FLAG_NORMAL );
}

/*
-------------------------
NPC_BSDroid_Default
-------------------------
*/
void NPC_BSATST_Default( void )
{
	if ( NPCS.NPC->enemy )
	{
		if( (NPCS.NPCInfo->scriptFlags & SCF_CHASE_ENEMIES) )
		{
			NPCS.NPCInfo->goalEntity = NPCS.NPC->enemy;
		}
		ATST_Attack();
	}
	else if ( NPCS.NPCInfo->scriptFlags & SCF_LOOK_FOR_ENEMIES )
	{
		ATST_Patrol();
	}
	else
	{
		ATST_Idle();
	}
}
