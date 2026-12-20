/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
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

#include "g_local.h"
#include "g_jar_campaign.h"
#include "jar_mp_number.h"
#include "g_jar_native_targets.inc"
#include "g_jar_native_actions.inc"

//==========================================================

/*QUAKED target_give (1 0 0) (-8 -8 -8) (8 8 8)
Gives the activator all the items pointed to.
*/



//==========================================================

/*QUAKED target_remove_powerups (1 0 0) (-8 -8 -8) (8 8 8)
takes away all the activators powerups.
Used to drop flight powerups into death puts.
*/
void Use_target_remove_powerups( gentity_t *ent, gentity_t *other, gentity_t *activator ) {
	if( !activator->client ) {
		return;
	}

	if( activator->client->ps.powerups[PW_REDFLAG] ) {
		Team_ReturnFlag( TEAM_RED );
	} else if( activator->client->ps.powerups[PW_BLUEFLAG] ) {
		Team_ReturnFlag( TEAM_BLUE );
	} else if( activator->client->ps.powerups[PW_NEUTRALFLAG] ) {
		Team_ReturnFlag( TEAM_FREE );
	}

	memset( activator->client->ps.powerups, 0, sizeof( activator->client->ps.powerups ) );
}

void SP_target_remove_powerups( gentity_t *ent ) {
	ent->use = Use_target_remove_powerups;
}


//==========================================================

/*QUAKED target_delay (1 0 0) (-8 -8 -8) (8 8 8) NO_RETRIGGER

NO_RETRIGGER - Keeps the delay from resetting the time if it is
activated again while it is counting down to an event.

"wait" seconds to pause before firing targets.
"random" delay variance, total delay = delay +/- random seconds
*/







//==========================================================

/*QUAKED target_score (1 0 0) (-8 -8 -8) (8 8 8)
"count" number of points to add, default 1

The activator is given this many points.
*/



//==========================================================

/*QUAKED target_print (1 0 0) (-8 -8 -8) (8 8 8) redteam blueteam private
"message"	text to print
"wait"		don't fire off again if triggered within this many milliseconds ago
If "private", only the activator gets the message.  If no checks, all clients get the message.
*/





//==========================================================


/*QUAKED target_speaker (1 0 0) (-8 -8 -8) (8 8 8) looped-on looped-off global activator
"noise"		wav file to play

A global sound will play full volume throughout the level.
Activator sounds will play on the player that activated the target.
Global and activator sounds can't be combined with looping.
Normal sounds play each time the target is used.
Looped sounds will be toggled by use functions.
Multiple identical looping sounds will just increase volume without any speed cost.
"wait" : Seconds between auto triggerings, 0 = don't auto trigger
"random"	wait variance, default is 0
*/
#include "g_jar_native_media.inc"

void SP_target_speaker( gentity_t *ent ) {
	char	buffer[MAX_QPATH];
	char	*s;

	G_SpawnFloat( "wait", "0", &ent->wait );
	G_SpawnFloat( "random", "0", &ent->random );

	if ( G_SpawnString ( "soundSet", "", &s ) )
	{	// this is a sound set
		ent->s.soundSetIndex = G_SoundSetIndex(s);
		ent->s.eFlags = EF_PERMANENT;
		VectorCopy( ent->s.origin, ent->s.pos.trBase );
		trap->LinkEntity ((sharedEntity_t *)ent);
		return;
	}

	if ( !G_SpawnString( "noise", "NOSOUND", &s ) ) {
		trap->Error( ERR_DROP, "target_speaker without a noise key at %s", vtos( ent->s.origin ) );
	}

	// force all client reletive sounds to be "activator" speakers that
	// play on the entity that activates it
	if ( s[0] == '*' ) {
		ent->spawnflags |= 8;
	}

	Q_strncpyz( buffer, s, sizeof(buffer) );

	ent->noise_index = G_SoundIndex(buffer);

	// a repeating speaker can be done completely client side
	ent->s.eType = ET_SPEAKER;
	ent->s.eventParm = ent->noise_index;
	ent->s.frame = ent->wait * 10;
	ent->s.clientNum = ent->random * 10;


	// check for prestarted looping sound
	if ( ent->spawnflags & 1 ) {
		ent->s.loopSound = ent->noise_index;
		ent->s.loopIsSoundset = qfalse;
	}

	ent->use = Use_Target_Speaker;

	if (ent->spawnflags & 4) {
		ent->r.svFlags |= SVF_BROADCAST;
	}

	VectorCopy( ent->s.origin, ent->s.pos.trBase );

	// must link the entity so we get areas and clusters so
	// the server can determine who to send updates to
	trap->LinkEntity( (sharedEntity_t *)ent );
}



//==========================================================

/*QUAKED target_laser (0 .5 .8) (-8 -8 -8) (8 8 8) START_ON
When triggered, fires a laser.  You can either set a target or a direction.
*/
#include "g_jar_native_laser.inc"

void target_laser_on (gentity_t *self)
{
	if (!self->activator)
		self->activator = self;
	target_laser_think (self);
}

void target_laser_use (gentity_t *self, gentity_t *other, gentity_t *activator)
{
	self->activator = activator;
	if ( self->nextthink > 0 )
		target_laser_off (self);
	else
		target_laser_on (self);
}

void target_laser_start (gentity_t *self)
{
	gentity_t *ent;

	self->s.eType = ET_BEAM;

	if (self->target) {
		ent = G_Find (NULL, FOFS(targetname), self->target);
		if (!ent) {
			trap->Print ("%s at %s: %s is a bad target\n", self->classname, vtos(self->s.origin), self->target);
		}
		self->enemy = ent;
	} else {
		G_SetMovedir (self->s.angles, self->movedir);
	}

	self->use = target_laser_use;
	self->think = target_laser_think;

	if ( !self->damage ) {
		self->damage = 1;
	}

	if (self->spawnflags & 1)
		target_laser_on (self);
	else
		target_laser_off (self);
}

void SP_target_laser (gentity_t *self)
{
	// let everything else get spawned before we start firing
	self->think = target_laser_start;
	self->nextthink = level.time + FRAMETIME;
}


//==========================================================

#include "g_jar_sandbox.h"
#include "g_jar_native_transport.inc"

/*QUAKED target_teleporter (1 0 0) (-8 -8 -8) (8 8 8)
The activator will be teleported away.
*/
void SP_target_teleporter( gentity_t *self ) {
	if (!self->targetname)
		trap->Print("untargeted %s at %s\n", self->classname, vtos(self->s.origin));

	self->use = target_teleporter_use;
}

//==========================================================


/*QUAKED target_relay (.5 .5 .5) (-8 -8 -8) (8 8 8) RED_ONLY BLUE_ONLY RANDOM x x x x INACTIVE
This doesn't perform any actions except fire its targets.
The activator can be forced to be from a certain team.
if RANDOM is checked, only one of the targets will be fired, not all of them

  INACTIVE  Can't be used until activated

wait - set to -1 to use it only once
*/





//==========================================================

/*QUAKED target_kill (.5 .5 .5) (-8 -8 -8) (8 8 8)
Kills the activator.
*/


/*QUAKED target_position (0 0.5 0) (-4 -4 -4) (4 4 4)
Used as a positional target for in-game calculation, like jumppad targets.
*/
void SP_target_position( gentity_t *self ){
	G_SetOrigin( self, self->s.origin );
	/*
	G_SetAngles( self, self->s.angles );
	self->s.eType = ET_INVISIBLE;
	*/
}

/*QUAKED target_location (0 0.5 0) (-8 -8 -8) (8 8 8)
Set "message" to the name of this location.
Set "count" to 0-7 for color.
0:white 1:red 2:green 3:yellow 4:blue 5:cyan 6:magenta 7:white

Closest target_location in sight used for the location, if none
in site, closest in distance
*/
void SP_target_location( gentity_t *self ) {
	if ( self->targetname && self->targetname[0] ) {
		SP_target_position( self );
		return;
	}
	else {
		static qboolean didwarn = qfalse;
		if ( !self->message ) {
			trap->Print( "target_location with no message at %s\n", vtos( self->s.origin ) );
			G_FreeEntity( self );
			return;
		}

		// CS_LOCATIONS itself is the reserved "unknown" slot.
		if ( level.locations.num >= MAX_LOCATIONS - 1 ) {
			if ( !didwarn ) {
				trap->Print( "Maximum target_locations hit (%d)! Remaining locations will be removed.\n", MAX_LOCATIONS - 1 );
				didwarn = qtrue;
			}
			G_FreeEntity( self );
			return;
		}

		VectorCopy( self->s.origin, level.locations.data[level.locations.num].origin );
		Q_strncpyz( level.locations.data[level.locations.num].message, self->message, sizeof( level.locations.data[level.locations.num].message ) );
		level.locations.data[level.locations.num].count = Com_Clampi( 0, 7, self->count );

		level.locations.num++;

		G_FreeEntity( self );
	}
}

/*QUAKED target_counter (1.0 0 0) (-4 -4 -4) (4 4 4) x x x x x x x INACTIVE
Acts as an intermediary for an action that takes multiple inputs.

INACTIVE cannot be used until used by a target_activate

target2 - what the counter should fire each time it's incremented and does NOT reach it's count

After the counter has been triggered "count" times (default 2), it will fire all of it's targets and remove itself.

bounceCount - number of times the counter should reset to it's full count when it's done
*/
extern void G_DebugPrint( int level, const char *format, ... );




/*QUAKED target_random (.5 .5 .5) (-4 -4 -4) (4 4 4) USEONCE
Randomly fires off only one of it's targets each time used

USEONCE	set to never fire again
*/

#include "g_jar_native_random.inc"

int	numNewICARUSEnts = 0;
void scriptrunner_run (gentity_t *self)
{
	/*
	if (self->behaviorSet[BSET_USE])
	{
		char	newname[MAX_FILENAME_LENGTH];

		sprintf((char *) &newname, "%s/%s", Q3_SCRIPT_DIR, self->behaviorSet[BSET_USE] );

		ICARUS_RunScript( self, newname );
	}
	*/

	if ( self->count != -1 )
	{
		if ( self->count <= 0 )
		{
			self->use = 0;
			self->behaviorSet[BSET_USE] = NULL;
			return;
		}
		else
		{
			--self->count;
		}
	}

	if (self->behaviorSet[BSET_USE])
	{
		if ( self->spawnflags & 1 )
		{
			if ( !self->activator )
			{
				if (developer.integer)
				{
					Com_Printf("target_scriptrunner tried to run on invalid entity!\n");
				}
				return;
			}

			//if ( !self->activator->sequencer || !self->activator->taskManager )
			if (!trap->ICARUS_IsInitialized(self->activator->s.number))
			{//Need to be initialized through ICARUS
				if ( !self->activator->script_targetname || !self->activator->script_targetname[0] )
				{
					//We don't have a script_targetname, so create a new one
					self->activator->script_targetname = G_NewString(va("newICARUSEnt%d", numNewICARUSEnts++));
				}

				if ( trap->ICARUS_ValidEnt( (sharedEntity_t *)self->activator ) )
				{
					trap->ICARUS_InitEnt( (sharedEntity_t *)self->activator );
				}
				else
				{
					if (developer.integer)
					{
						Com_Printf("target_scriptrunner tried to run on invalid ICARUS activator!\n");
					}
					return;
				}
			}

			if (developer.integer)
			{
				Com_Printf( "target_scriptrunner running %s on activator %s\n", self->behaviorSet[BSET_USE], self->activator->targetname );
			}
			trap->ICARUS_RunScript( (sharedEntity_t *)self->activator, va( "%s/%s", Q3_SCRIPT_DIR, self->behaviorSet[BSET_USE] ) );
		}
		else
		{
			if ( developer.integer && self->activator )
			{
				Com_Printf( "target_scriptrunner %s used by %s\n", self->targetname, self->activator->targetname );
			}
			G_ActivateBehavior( self, BSET_USE );
		}
	}

	if ( self->wait )
	{
		self->nextthink = level.time + self->wait;
	}
}

// Rancor's hallway trigger admits every NPC. The script uses PARM3 to
// count each prisoner once, but multiple touches can queue before the
// first assignment runs. Store admission on this runner across saves.
static qboolean JAR_AcceptFleeCounter(gentity_t *self, gentity_t *activator)
{
	static const char *const prisoners[] = {
		"jail1_cell1_prisoner1", "jail1_cell2_prisoner1",
		"jail1_cell3_prisoner1", "jail1_cell4_prisoner1"
	};
	int i;
	if (!(self->spawnflags & 1) || !JAR_CampaignActive() ||
		Q_stricmp(level.mapname, "maps/t2_rancor.bsp") ||
		!VALIDSTRING(self->targetname) || Q_stricmp(self->targetname, "t1111118290") ||
		!VALIDSTRING(self->behaviorSet[BSET_USE]) ||
		Q_stricmp(self->behaviorSet[BSET_USE], "t2_rancor/fleeCounter1")) return qtrue;
	if (!activator || !activator->NPC || activator->health <= 0 ||
		!VALIDSTRING(activator->targetname)) return qfalse;
	for (i = 0; i < ARRAY_LEN(prisoners); ++i) {
		if (Q_stricmp(activator->targetname, prisoners[i])) continue;
		if (self->genericValue1 & (1 << i)) return qfalse;
		self->genericValue1 |= 1 << i;
		return qtrue;
	}
	return qfalse;
}

// A second device has already consumed itself when it reaches the shared
// runner. Keep the pending count and timer together across checkpoints.
static void JAR_NextDisarm(gentity_t *self)
{
	// Bakura has an authored four-second cooldown. Wedge has none and
	// needs the previous ICARUS task to finish before the next can begin.
	if (!self->wait && trap->ICARUS_IsRunning(self->s.number)) {
		self->nextthink = level.time + FRAMETIME;
		return;
	}
	if (--self->genericValue1 <= 0)
		self->think = NULL;
	else if (!self->wait)
		self->nextthink = level.time + FRAMETIME;
	scriptrunner_run(self);
}

// A burst of Wedge disarms replaces the same task queue before even the
// first increment runs. The four one-use devices all run on t584 itself.
static qboolean JAR_QueueWedgeDisarm(gentity_t *self, gentity_t *device)
{
	if (self->delay || self->wait || (self->spawnflags & 1) || !JAR_CampaignActive() ||
		Q_stricmp(level.mapname, "maps/t2_wedge.bsp") ||
		!VALIDSTRING(self->targetname) || Q_stricmp(self->targetname, "t584") ||
		!VALIDSTRING(self->behaviorSet[BSET_USE]) ||
		Q_stricmp(self->behaviorSet[BSET_USE], "t2_wedge/bombdisarmed") ||
		!device || !VALIDSTRING(device->classname) ||
		Q_stricmp(device->classname, "misc_model_bomb_planted")) return qfalse;

	if (self->genericValue1 < self->count && ++self->genericValue1 == 1) {
		self->think = JAR_NextDisarm;
		self->nextthink = level.time + FRAMETIME;
	}
	return qtrue;
}

static qboolean JAR_DeferDisarm(gentity_t *self, gentity_t *bomb)
{
	if (self->delay || self->wait <= 0 || !JAR_CampaignActive() ||
		Q_stricmp(level.mapname, "maps/t1_fatal.bsp") ||
		!VALIDSTRING(self->targetname) || Q_stricmp(self->targetname, "bomb_runner") ||
		!VALIDSTRING(self->behaviorSet[BSET_USE]) ||
		Q_stricmp(self->behaviorSet[BSET_USE], "t1_fatal/disarmBomb") ||
		!bomb || !VALIDSTRING(bomb->model) ||
		Q_stricmp(bomb->model, "models/map_objects/factory/bomb_new_deact.md3"))
		return qfalse;

	// A double press against the same switch must count only once.
	if (bomb->genericValue1) return qtrue;
	bomb->genericValue1 = 1;
	if (self->nextthink <= level.time && self->think != JAR_NextDisarm)
		return qfalse;

	++self->genericValue1;
	self->think = JAR_NextDisarm;
	return qtrue;
}

// The Blenjeel party carries one ship part at a time. Its pickup script
// waits a second before locking the other three trigger_once volumes.
// Reserve the slot synchronously so co-op touches cannot consume two parts.
static gentity_t *JAR_ShipPartActivator(gentity_t *self, gentity_t *activator)
{
	const char *script = self->behaviorSet[BSET_USE];
	if (!JAR_CampaignActive() || !VALIDSTRING(script) ||
		Q_stricmp(level.mapname, "maps/t1_danger.bsp") ||
		!activator || activator->s.number >= level.maxclients)
		return activator;

	if (!Q_stricmp(script, "t1_danger/piece_pickup")) {
		for (int i = 1; i <= 4; ++i)
			G_UseTargets2(self, activator, va("piece%d_deactivate", i));
	} else if ((self->spawnflags & 1) && !Q_stricmp(script, "t1_danger/piece_returned")) {
		// The pickup writes SET_COUNT on 'player'. Read it there even
		// when another party member is the one returning to the ship.
		gentity_t *leader = JAR_CampaignLeader();
		if (leader) return leader;
	}
	return activator;
}

void target_scriptrunner_use(gentity_t *self, gentity_t *other, gentity_t *activator)
{
	if (JAR_QueueWedgeDisarm(self, other) || JAR_DeferDisarm(self, activator) ||
		self->nextthink > level.time ||
		!JAR_AcceptFleeCounter(self, activator))
	{
		return;
	}

	self->activator = JAR_ShipPartActivator(self, activator);
	self->enemy = other;
	if ( self->delay )
	{//delay before firing scriptrunner
		self->think = scriptrunner_run;
		self->nextthink = level.time + self->delay;
	}
	else
	{
		scriptrunner_run (self);
	}
}

/*QUAKED target_scriptrunner (1 0 0) (-4 -4 -4) (4 4 4) runonactivator x x x x x x INACTIVE
--- SPAWNFLAGS ---
runonactivator - Will run the script on the entity that used this or tripped the trigger that used this
INACTIVE - start off

----- KEYS ------
Usescript - Script to run when used
count - how many times to run, -1 = infinite.  Default is once
wait - can't be used again in this amount of seconds (Default is 1 second if it's multiple-use)
delay - how long to wait after use to run script

*/
void SP_target_scriptrunner( gentity_t *self )
{
	float v;
	if ( self->spawnflags & 128 )
	{
		self->flags |= FL_INACTIVE;
	}

	if ( !self->count )
	{
		self->count = 1;//default 1 use only
	}
	/*
	else if ( !self->wait )
	{
		self->wait = 1;//default wait of 1 sec
	}
	*/
	// FIXME: this is a hack... because delay is read in as an int, so I'm bypassing that because it's too late in the project to change it and I want to be able to set less than a second delays
	// no one should be setting a radius on a scriptrunner, if they are this would be bad, take this out for the next project
	v = 0.0f;
	G_SpawnFloat( "delay", "0", &v );
	self->delay = v * 1000;//sec to ms
	// Both runners share their trigger with NPC spawners. Their first
	// affect() needs the names registered by NPC_Begin on the next tick.
	if ( !self->delay && level.spawning && !level.mBSPInstanceDepth &&
		JAR_CampaignActive() && !Q_stricmp(level.mapname, "maps/t2_rancor.bsp") &&
		VALIDSTRING(self->behaviorSet[BSET_USE]) &&
		(!Q_stricmp(self->behaviorSet[BSET_USE], "t2_rancor/specator_area_1") ||
		 !Q_stricmp(self->behaviorSet[BSET_USE], "t2_rancor/lower_thugs_ambushed")) )
	{
		self->delay = 2 * FRAMETIME;
	}
	self->wait *= 1000;//sec to ms

	G_SetOrigin( self, self->s.origin );
	self->use = target_scriptrunner_use;
}

#include "g_jar_native_switches.inc"

void target_level_change_use(gentity_t *self, gentity_t *other, gentity_t *activator)
{
	G_ActivateBehavior(self,BSET_USE);

	if (JAR_CampaignActive()) JAR_CampaignExit(self->message);
	else trap->SendConsoleCommand(EXEC_NOW, va("map %s", self->message));
}

/*QUAKED target_level_change (1 0 0) (-4 -4 -4) (4 4 4)
"mapname" - Name of map to change to
*/
void SP_target_level_change( gentity_t *self )
{
	char *s;

	G_SpawnString( "mapname", "", &s );
	self->message = G_NewString(s);

	if ( !self->message || !self->message[0] )
	{
		trap->Error( ERR_DROP, "target_level_change with no mapname!\n");
		return;
	}

	G_SetOrigin( self, self->s.origin );
	self->use = target_level_change_use;
}

void target_play_music_use(gentity_t *self, gentity_t *other, gentity_t *activator)
{
	G_ActivateBehavior(self,BSET_USE);
	JAR_MP_SetNativeMusic(self->message);
}

/*QUAKED target_play_music (1 0 0) (-4 -4 -4) (4 4 4)
target_play_music
Plays the requested music files when this target is used.

"targetname"
"music"		music WAV or MP3 file ( music/introfile.mp3 [optional]  music/loopfile.mp3 )

If an intro file and loop file are specified, the intro plays first, then the looping
portion will start and loop indefinetly.  If no introfile is entered, only the loopfile
will play.
*/
void SP_target_play_music( gentity_t *self )
{
	char *s;

	G_SetOrigin( self, self->s.origin );
	if (!G_SpawnString( "music", "", &s ))
	{
		trap->Error( ERR_DROP, "target_play_music without a music key at %s", vtos( self->s.origin ) );
	}

	self->message = G_NewString(s);

	self->use = target_play_music_use;
}

#include "g_jar_campaign_world_private.h"
const jarCWCallback_t JAR_CW_Callbacks_g_target[] = {
	JAR_CW_BIND(301, think, Think_Target_Delay),
	JAR_CW_BIND(302, think, target_laser_start),
	JAR_CW_BIND(303, think, target_laser_think),
	JAR_CW_BIND(304, use, Use_Target_Delay),
	JAR_CW_BIND(305, use, Use_Target_Give),
	JAR_CW_BIND(306, use, Use_Target_Print),
	JAR_CW_BIND(307, use, Use_Target_Score),
	JAR_CW_BIND(308, use, Use_Target_Speaker),
	JAR_CW_BIND(309, use, Use_target_remove_powerups),
	JAR_CW_BIND(310, use, target_activate_use),
	JAR_CW_BIND(311, use, target_counter_use),
	JAR_CW_BIND(312, use, target_deactivate_use),
	JAR_CW_BIND(313, use, target_kill_use),
	JAR_CW_BIND(314, use, target_laser_use),
	JAR_CW_BIND(315, use, target_level_change_use),
	JAR_CW_BIND(316, use, target_play_music_use),
	JAR_CW_BIND(317, use, target_random_use),
	JAR_CW_BIND(318, use, target_relay_use),
	JAR_CW_BIND(319, use, target_scriptrunner_use),
	JAR_CW_BIND(320, use, target_teleporter_use),
	JAR_CW_BIND(321, think, JAR_NextDisarm),
	{0}
};
