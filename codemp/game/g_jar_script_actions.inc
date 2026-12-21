#include "g_jar_campaign_loadout.h"
// Campaign-specific script dispatch. The multiplayer table remains the
// fallback for ordinary entity and NPC operations.
#include "jar_mp_music.h"
extern qboolean G_SetSaber(gentity_t *ent, int slot, char *name, qboolean override);
extern qboolean G_SaberModelSetup(gentity_t *ent);
extern void Jedi_Cloak(gentity_t *ent);
extern void Jedi_Decloak(gentity_t *ent);
extern void Boba_FlyStart(gentity_t *ent);
extern void Boba_FlyStop(gentity_t *ent);

static qboolean JAR_CampaignEvent(const char *key, const char *data)
{
	static const char *const events[] = {
		"SET_OBJECTIVE_SHOW", "SET_OBJECTIVE_HIDE", "SET_OBJECTIVE_SUCCEEDED",
		"SET_OBJECTIVE_SUCCEEDED_NO_UPDATE", "SET_OBJECTIVE_FAILED", "SET_OBJECTIVE_CLEARALL",
		"SET_MISSIONFAILED", "SET_MISSIONSTATUSTEXT", "SET_MISSIONSTATUSTIME",
		"SET_MISSION_STATUS_SCREEN", "SET_MISSIONSTATUSACTIVE", "SET_LOADGAME",
		"SET_CLOSINGCREDITS", "SET_END_SCREENDISSOLVE", "SET_MENU_SCREEN",
		"SET_SECURITY_KEY", "SET_RAILCENTERTRACKLOCKED", "SET_RAILCENTERTRACKUNLOCKED"
	};
	int i;
	for (i = 0; i < (int)ARRAY_LEN(events); ++i) {
		if (!Q_stricmp(key, events[i])) {
			// The event handler can invoke another script, which reuses
			// gSharedBuffer. Preserve the argument for its whole call.
			char value[sizeof(((T_G_ICARUS_SET *)0)->data)];
			Q_strncpyz(value, data, sizeof(value));
			JAR_CampaignScriptEvent(events[i], value);
			return qtrue;
		}
	}
	return qfalse;
}

static qboolean JAR_CampaignSceneAction(int n, const char *key, const char *data, qboolean on)
{
	int bit = 0;
	if (!Q_stricmp(key, "SET_PLAYER_LOCKED"))
		bit = JAR_SCENE_LOCK;
	else if (!Q_stricmp(key, "SET_LOCK_PLAYER_WEAPONS"))
		bit = JAR_SCENE_NOGUNS;
	else if (!Q_stricmp(key, "SET_HUD") || !Q_stricmp(key, "SET_INTERFACE")) {
		bit = JAR_SCENE_NOHUD;
		on = on ? qfalse : qtrue;
	} else if (!Q_stricmp(key, "SET_VIDEO_FADE_IN"))
		bit = JAR_SCENE_VIDEO_IN;
	else if (!Q_stricmp(key, "SET_VIDEO_FADE_OUT"))
		bit = JAR_SCENE_VIDEO_OUT;
	if (bit) {
		if (on)
			jarScene.flags |= bit;
		else
			jarScene.flags &= ~bit;
		jarScene.dirty = qtrue;
	} else if (!Q_stricmp(key, "SET_TIMESCALE")) {
		JAR_SceneTimeScale((float)atof(data));
	} else if (!Q_stricmp(key, "SET_MUSIC_STATE")) {
		// Byss is the stock mission that explicitly requests combat
		// music. Restore the authored music configstring on DM_AUTO.
		char map[MAX_QPATH];
		trap->Cvar_VariableStringBuffer("mapname", map, sizeof(map));
		if (!Q_stricmp(data, "DM_ACTION") && !Q_stricmp(map, "t3_byss") && !jarScene.combatMusic) {
			const char *track = "music/t3_byss/alienhb_action.mp3";
			trap->GetConfigstring(CS_MUSIC, jarScene.oldMusic, sizeof(jarScene.oldMusic));
			trap->SetConfigstring(CS_MUSIC, va("%s %s %s", track, track, JAR_MUSIC_CUE_TAG));
			jarScene.combatMusic = qtrue;
		} else if (!Q_stricmp(data, "DM_AUTO") && jarScene.combatMusic) {
			trap->SetConfigstring(CS_MUSIC, jarScene.oldMusic);
			jarScene.combatMusic = qfalse;
		}
	} else if (!Q_stricmp(key, "SET_COLLIDABLE_ROFFS")) {
		jarScene.collidableRoffs = on;
	} else if (!Q_stricmp(key, "SET_VIDEO_PLAY")) {
		JAR_SceneMovie(data);
	} else if (!Q_stricmp(key, "SET_CINEMATIC_SKIPSCRIPT")) {
		jarScene.skip[0] = '\0';
		jarScene.skipOwner = ENTITYNUM_NONE;
		if (!JAR_SceneEmpty(data) && JAR_ScenePathName(data)) {
			char path[MAX_QPATH];
			fileHandle_t file = 0;
			Com_sprintf(path, sizeof(path), "scripts/%s.ibi", data);
			if (trap->FS_Open(path, &file, FS_READ) > 0 && file) {
				Q_strncpyz(jarScene.skip, data, sizeof(jarScene.skip));
				jarScene.skipOwner = n;
			}
			if (file)
				trap->FS_Close(file);
		}
	} else if (!Q_stricmp(key, "SET_CAMERA_GROUP")) {
		JAR_SceneGroup(&g_entities[n], data);
	} else if (!Q_stricmp(key, "SET_CAMERA_GROUP_Z_OFS")) {
		jarScene.groupZ = (float)atof(data);
	} else if (!Q_stricmp(key, "SET_CAMERA_GROUP_TAG")) {
		Q_strncpyz(jarScene.groupTag, JAR_SceneEmpty(data) ? "" : data, sizeof(jarScene.groupTag));
	} else if (!Q_stricmp(key, "SET_VIEWENTITY")) {
		gentity_t *camera = JAR_SceneTarget(data);
		if (camera) {
			int i;
			JAR_CameraEnable();
			for (i = 0; i < 3; ++i) {
				float a = camera->r.currentAngles[i], p = camera->r.currentOrigin[i];
				JAR_TrackSet(&jarScene.pos[i], p, p, level.time, 0);
				JAR_TrackSet(&jarScene.angles[i], a, a, level.time, 0);
			}
			++jarScene.shot;
		} else if (JAR_SceneEmpty(data)) {
			JAR_CameraDisable();
		}
	} else if (!Q_stricmp(key, "SET_CENTERTEXT")) {
		if (*data == '@' && JAR_ScenePathName(data + 1))
			trap->SendServerCommand(-1, va("jar_cue %s", data + 1));
	} else {
		return qfalse;
	}
	return qtrue;
}

static qboolean JAR_CampaignForce(gentity_t *ent, const char *key, const char *data, qboolean on)
{
	static const struct { const char *name; int power; } powers[] = {
		{"SET_FORCE_HEAL_LEVEL", FP_HEAL}, {"SET_FORCE_JUMP_LEVEL", FP_LEVITATION},
		{"SET_FORCE_SPEED_LEVEL", FP_SPEED}, {"SET_FORCE_PUSH_LEVEL", FP_PUSH},
		{"SET_FORCE_PULL_LEVEL", FP_PULL}, {"SET_FORCE_MINDTRICK_LEVEL", FP_TELEPATHY},
		{"SET_FORCE_GRIP_LEVEL", FP_GRIP}, {"SET_FORCE_LIGHTNING_LEVEL", FP_LIGHTNING},
		{"SET_FORCE_RAGE_LEVEL", FP_RAGE}, {"SET_FORCE_PROTECT_LEVEL", FP_PROTECT},
		{"SET_FORCE_ABSORB_LEVEL", FP_ABSORB}, {"SET_FORCE_DRAIN_LEVEL", FP_DRAIN},
		{"SET_FORCE_SIGHT_LEVEL", FP_SEE}, {"SET_SABER_OFFENSE", FP_SABER_OFFENSE},
		{"SET_SABER_DEFENSE", FP_SABER_DEFENSE}, {"SET_SABER_THROW", FP_SABERTHROW}
	};
	int i, button = 0;
	if (!ent->client)
		return qfalse;
	// The two games' Force enums are ordered differently. Never use
	// arithmetic on SET_* IDs to choose a multiplayer power.
	for (i = 0; i < (int)ARRAY_LEN(powers); ++i) {
		if (!Q_stricmp(key, powers[i].name)) {
			Q3_SetForcePowerLevel(ent->s.number, powers[i].power, atoi(data));
			JAR_LoadoutForceReward(ent,powers[i].power,atoi(data));
			return qtrue;
		}
	}
	if (!Q_stricmp(key, "SET_FORCE_GRIP"))
		button = BUTTON_FORCEGRIP;
	else if (!Q_stricmp(key, "SET_FORCE_LIGHTNING"))
		button = BUTTON_FORCE_LIGHTNING;
	if (button) {
		jarSceneActor_t *actor = &jarActor[ent->s.number];
		if (on)
			actor->forceButtons |= button;
		else
			actor->forceButtons &= ~button;
	} else if (!Q_stricmp(key, "SET_FORCE_HEAL")) {
		if (on)
			ForceHeal(ent);
	} else if (!Q_stricmp(key, "SET_FORCE_PULL") || !Q_stricmp(key, "SET_FORCE_PUSH")) {
		if (on)
			ForceThrow(ent, !Q_stricmp(key, "SET_FORCE_PULL") ? qtrue : qfalse);
	} else if (!Q_stricmp(key, "SET_FORCE_PUSH_FAKE")) {
		if (on)
			G_SetAnim(ent, NULL, SETANIM_TORSO, BOTH_FORCEPUSH, SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD, 0);
	} else {
		return qfalse;
	}
	return qtrue;
}

static qboolean JAR_CampaignAppearance(gentity_t *ent, const char *key, const char *data, qboolean on)
{
	int n = ent->s.number;
	jarSceneActor_t *actor = &jarActor[n];
	if (!Q_stricmp(key, "SET_MORELIGHT")) {
		JAR_SceneVisual(ent, JAR_SCENE_BRIGHT, on ? JAR_SCENE_BRIGHT : 0);
	} else if (!Q_stricmp(key, "SET_SKIN")) {
		if (!Q_stricmp(data, "models/players/tavion_new/model_default.skin"))
			JAR_SceneVisual(ent, JAR_SCENE_SKIN, JAR_SCENE_DEFAULT);
		else if (!Q_stricmp(data, "models/players/tavion_new/model_possessed.skin"))
			JAR_SceneVisual(ent, JAR_SCENE_SKIN, JAR_SCENE_POSSESSED);
	} else if (!Q_stricmp(key, "SET_WINTER_GEAR")) {
		if (ent->client)
			JAR_SceneVisual(ent, JAR_SCENE_SKIN, on ? JAR_SCENE_WINTER : 0);
	} else if (!Q_stricmp(key, "SET_DISMEMBER_LIMB")) {
		if (ent->NPC && !Q_stricmp(data, "HL_ARM_LT"))
			JAR_SceneVisual(ent, JAR_SCENE_LEFT_ARM, JAR_SCENE_LEFT_ARM);
	} else if (!Q_stricmp(key, "SET_ADDLHANDBOLT_MODEL") || !Q_stricmp(key, "SET_ADDRHANDBOLT_MODEL")) {
		int i;
		for (i = 1; i < JAR_SCENE_PROPS; ++i) {
			if (!Q_stricmp(data, jarSceneProp[i])) {
				if (!Q_stricmp(key, "SET_ADDLHANDBOLT_MODEL"))
					JAR_SceneVisual(ent, JAR_SCENE_LHAND, i);
				else
					JAR_SceneVisual(ent, JAR_SCENE_RHAND, i << 3);
				break;
			}
		}
	} else if (!Q_stricmp(key, "SET_REMOVELHANDBOLT_MODEL")) {
		JAR_SceneVisual(ent, JAR_SCENE_LHAND, 0);
	} else if (!Q_stricmp(key, "SET_REMOVERHANDBOLT_MODEL")) {
		JAR_SceneVisual(ent, JAR_SCENE_RHAND, 0);
	} else if (!Q_stricmp(key, "SET_NO_ANGLES")) {
		actor->noAngles = on;
	} else if (!Q_stricmp(key, "SET_SHADER_ANIM")) {
		if (on)
			ent->s.eFlags |= EF_SHADER_ANIM;
		else
			ent->s.eFlags &= ~EF_SHADER_ANIM;
	} else if (!Q_stricmp(key, "SET_DISABLE_SHADER_ANIM")) {
		// MP's shader frame override is equivalent to pinning shader time
		// to frame zero. Remember the pre-existing frame for reactivation.
		if (on && !actor->shaderStopped) {
			actor->shaderFrame = ent->s.frame;
			actor->shaderFlags = ent->s.eFlags & EF_SHADER_ANIM;
			actor->shaderStopped = qtrue;
			ent->s.frame = 0;
			ent->s.eFlags |= EF_SHADER_ANIM;
		} else if (!on && actor->shaderStopped) {
			ent->s.eFlags = (ent->s.eFlags & ~EF_SHADER_ANIM) | actor->shaderFlags;
			ent->s.frame = actor->shaderFrame;
			actor->shaderStopped = qfalse;
		}
	} else {
		return qfalse;
	}
	return qtrue;
}

// SP plays a draw or putaway on the change in blade length. MP
// switches the blade flag instantly, so start the same clip at the
// script cue. An explicit ICARUS pose or combat action takes priority.
static void JAR_SceneSaberSwitch(gentity_t *ent, int state)
{
	const playerState_t *ps = &ent->client->ps;
	if (!JAR_SceneCanSkip() || !JAR_ScenePerformer(ent) || ps->weapon != WP_SABER ||
		(ps->saberHolstered == 2) == (state == 2) || ps->saberInFlight || ps->m_iVehicleNum ||
		ent->health <= 0 || ent->enemy || ps->weaponTime > 0 || ps->torsoTimer || ps->legsTimer)
		return;

	int anim = BG_SaberSwitchAnim(ent->s.number, ps->fd.saberAnimLevel, state == 0 ? qtrue : qfalse);
	if (anim < 0 || anim >= MAX_TOTALANIMATIONS || !BG_HasAnimation(ent->localAnimIndex, anim))
		return;
	if (VectorLengthSquared(ps->velocity) < 1 && ps->groundEntityNum != ENTITYNUM_NONE)
		JAR_ScriptAnimation(ent, anim, qtrue);
	JAR_ScriptAnimation(ent, anim, qfalse);
}

static void JAR_CampaignWeapon(gentity_t *ent, const char *data)
{
	int wp = GetIDForString(WPTable, data);
	if (!ent->client)
		return;
	if (!Q_stricmp(data, "drop"))
		wp = WP_NONE;
	else if (!Q_stricmp(data, "WP_SCEPTER")) {
		wp = WP_MELEE;
		JAR_SceneVisual(ent, JAR_SCENE_RHAND, JAR_SCENE_SCEPTER << 3);
	}
	if (Q_stricmp(data, "WP_SCEPTER")) {
		gentity_t *helper = JAR_VisualHelper(ent->s.number);
		if (helper && (helper->s.frame & JAR_SCENE_RHAND) == (JAR_SCENE_SCEPTER << 3))
			JAR_SceneVisual(ent, JAR_SCENE_RHAND, 0);
	}
	if (wp < WP_NONE || wp >= WP_NUM_WEAPONS)
		return;
	if (ent->NPC) {
		// Handing an actor a saber does not ignite it. The director
		// sends a distinct activation cue when the blade should appear.
		if (wp == WP_SABER && !(ent->client->ps.stats[STAT_WEAPONS] & (1 << WP_SABER)) &&
			JAR_SceneActive() && JAR_ScenePerformer(ent))
			ent->client->ps.saberHolstered = ent->s.saberHolstered = 2;
		ent->client->ps.stats[STAT_WEAPONS] = 1 << wp;
		ChangeWeapon(ent, wp);
	} else {
		// Switching the protagonist during a scene must not erase their
		// custom campaign loadout.
		if (wp != WP_NONE)
			ent->client->ps.stats[STAT_WEAPONS] |= 1 << wp;
		ent->client->pers.cmd.weapon = (byte)wp;
		ent->client->ps.weapon = wp;
		ent->client->ps.weaponstate = WEAPON_READY;
		JAR_LoadoutScriptWeapon(ent,wp);
	}
	ent->s.weapon = wp;
}

// Like SP, aim from the actor's view height to the target's animated
// eyes. A cinematic clip can move the skeleton far beyond its origin.
static void JAR_SceneViewPoint(gentity_t *target, vec3_t point)
{
	VectorCopy(target->r.currentOrigin, point);
	if (!target->client)
		return;
	point[2] += target->client->ps.viewheight;
	if (!JAR_SceneActive() || !JAR_ScenePerformer(target) || !target->ghoul2 ||
		target->localAnimIndex > 1 || target->client->renderInfo.lastG2 != target->ghoul2)
		return;
	const int bolt = target->client->renderInfo.headBolt;
	mdxaBone_t matrix;
	vec3_t angles = {0, target->r.currentAngles[YAW], 0};
	if (bolt >= 0 && trap->G2API_GetBoltMatrix(target->ghoul2, 0, bolt, &matrix,
		angles, target->r.currentOrigin, level.time, NULL, target->modelScale))
		BG_GiveMeVectorFromMatrix(&matrix, ORIGIN, point);
}

static qboolean JAR_CampaignFacing(gentity_t *ent, int taskID, const char *key,
	const char *data, qboolean *complete)
{
	int n = ent->s.number;
	vec3_t angles;
	if (!Q_stricmp(key, "SET_ANGLES")) {
		if (sscanf(data, "%f %f %f", angles, angles + 1, angles + 2) != 3)
			return qtrue;
	} else if (!Q_stricmp(key, "SET_COPY_ORIGIN")) {
		gentity_t *source = JAR_SceneTarget(data);
		if (!source)
			return qtrue;
		Q3_SetOrigin(n, source->r.currentOrigin);
		if (source->client)
			VectorCopy(source->client->ps.viewangles, angles);
		else
			VectorCopy(source->r.currentAngles, angles);
		if (n < level.maxclients && ent == JAR_CampaignLeader()) {
			char origin[100];
			Com_sprintf(origin, sizeof(origin), "%.9g %.9g %.9g", ent->r.currentOrigin[0],
				ent->r.currentOrigin[1], ent->r.currentOrigin[2]);
			JAR_CampaignScriptEvent("SET_PLAYER_ORIGIN", origin);
		}
	} else {
		if (Q_stricmp(key, "SET_VIEWTARGET") && Q_stricmp(key, "SET_DPITCH") && Q_stricmp(key, "SET_DYAW"))
			return qfalse;
		if (!ent->client)
			return qtrue;
		VectorCopy(ent->client->ps.viewangles, angles);
		if (!Q_stricmp(key, "SET_VIEWTARGET")) {
			gentity_t *target = JAR_SceneTarget(data);
			vec3_t dir;
			// A NULL target releases a previous face command. Never
			// enqueue an angle wait for a non-existent actor.
			if (!target) {
				if (ent->taskID[TID_ANGLE_FACE] >= 0)
					trap->ICARUS_TaskIDComplete((sharedEntity_t *)ent, TID_ANGLE_FACE);
				return qtrue;
			}
			vec3_t point;
			JAR_SceneViewPoint(target, point);
			VectorSubtract(point, ent->r.currentOrigin, dir);
			dir[2] -= ent->client->ps.viewheight;
			vectoangles(dir, angles);
		} else {
			angles[!Q_stricmp(key, "SET_DPITCH") ? PITCH : YAW] = (float)atof(data);
		}
		if (ent->NPC) {
			if (ent->enemy && ent->NPC->behaviorState != BS_CINEMATIC)
				return qtrue;
			if (Q_stricmp(key, "SET_DPITCH"))
				ent->NPC->lockedDesiredYaw = ent->NPC->desiredYaw = ent->s.angles[YAW] = angles[YAW];
			if (Q_stricmp(key, "SET_DYAW"))
				Q3_SetDPitch(n, angles[PITCH]);
			trap->ICARUS_TaskIDSet((sharedEntity_t *)ent, TID_ANGLE_FACE, taskID);
			*complete = qfalse;
			return qtrue;
		}
	}
	if (!ent->client) {
		VectorCopy(angles, ent->s.apos.trBase);
		VectorClear(ent->s.apos.trDelta);
		ent->s.apos.trType = TR_STATIONARY;
		ent->s.apos.trTime = level.time;
	}
	VectorCopy(angles, ent->r.currentAngles);
	Q3_SetAngles(n, angles);
	if (JAR_ScenePerformer(ent)) {
		// The next AI update must not undo a scripted cut to a new mark.
		ent->NPC->lockedDesiredYaw = ent->NPC->desiredYaw = angles[YAW];
		ent->NPC->lockedDesiredPitch = ent->NPC->desiredPitch = angles[PITCH];
		VectorCopy(angles, ent->s.angles);
		VectorCopy(angles, ent->s.apos.trBase);
	}
	return qtrue;
}

static qboolean JAR_CampaignAction(gentity_t *ent, int taskID, const char *key, const char *data, qboolean *complete)
{
	int n = ent->s.number;
	qboolean on = !Q_stricmp(data, "true") || atoi(data) != 0 ? qtrue : qfalse;
	jarSceneActor_t *actor;
	if (n < 0 || n >= MAX_GENTITIES)
		return qfalse;
	// The retail rooftop finale repeats the already completed ascent.
	// Its trigger is the four-charge counter, which completes the second task.
	if (!Q_stricmp(key, "SET_OBJECTIVE_SUCCEEDED") && !Q_stricmp(data, "T3_HEVIL_OBJ1") &&
		!Q_stricmp(level.mapname, "maps/t3_hevil.bsp") && VALIDSTRING(ent->behaviorSet[BSET_USE]) &&
		!Q_stricmp(ent->behaviorSet[BSET_USE], "t3_hevil/finishObjective1"))
		data = "T3_HEVIL_OBJ2";
	if (JAR_CampaignEvent(key, data) || JAR_CampaignSceneAction(n, key, data, on) ||
		JAR_CampaignForce(ent, key, data, on) || JAR_CampaignAppearance(ent, key, data, on) ||
		JAR_CampaignFacing(ent, taskID, key, data, complete))
		return qtrue;
	actor = &jarActor[n];
	if (!Q_stricmp(key, "SET_ORIGIN") && ent->client) {
		vec3_t origin;
		if (sscanf(data, "%f %f %f", origin, origin+1, origin+2) == 3) {
			qboolean lead = n < level.maxclients && ent == JAR_CampaignLeader();
			// Zonju's retail skip places the player in a sealed side room.
			// Match the watched scene and enter its one-shot bike trigger.
			if (lead && !Q_stricmp(level.mapname, "maps/t2_trip.bsp") &&
				origin[0] == -17664 && origin[1] == -5888 && origin[2] == 1696) {
				// The skip also leaves a second stand-in waiting forever
				// for a signal from the cinematic it just removed.
				gentity_t *standIn = G_Find(NULL, FOFS(targetname), "midjaden2");
				if (standIn && standIn->s.eType == ET_NPC) Q3_RemoveEnt(standIn);
				origin[0] = -18240;
				data = "-18240 -5888 1696";
			}
			Q3_SetOrigin(n, origin);
			if (lead) JAR_CampaignScriptEvent("SET_PLAYER_ORIGIN", data);
		}
	} else if (!Q_stricmp(key, "SET_WEAPON")) {
		JAR_CampaignWeapon(ent, data);
	} else if (!Q_stricmp(key, "SET_SABERACTIVE") || !Q_stricmp(key, "SET_SABER1BLADEON") ||
		!Q_stricmp(key, "SET_SABER1BLADEOFF") || !Q_stricmp(key, "SET_SABER2BLADEON") ||
		!Q_stricmp(key, "SET_SABER2BLADEOFF")) {
		if (ent->client) {
			int state = !Q_stricmp(key, "SET_SABERACTIVE") ? (on ? 0 : 2) :
				!Q_stricmp(key, "SET_SABER1BLADEOFF") ? 2 :
				!Q_stricmp(key, "SET_SABER2BLADEOFF") ? 1 : 0;
			if (!Q_stricmp(key, "SET_SABERACTIVE"))
				JAR_SceneSaberSwitch(ent, state);
			ent->client->ps.saberHolstered = ent->s.saberHolstered = state;
			if (on && !Q_stricmp(key, "SET_SABERACTIVE"))
				JAR_CampaignDecisionActor(ent, qtrue);
		}
	} else if (!Q_stricmp(key, "SET_SABER1") || !Q_stricmp(key, "SET_SABER2")) {
		int slot = !Q_stricmp(key, "SET_SABER2");
		if (ent->client && G_SetSaber(ent, slot, (char *)data, qtrue)) {
			if (ent->NPC) {
				const saberInfo_t *saber = &ent->client->saber[slot];
				int model = saber->model[0] ? G_ModelIndex(va("@%s", saber->name)) : 0;
				if (slot)
					ent->s.npcSaber2 = model;
				else
					ent->s.npcSaber1 = model;
			}
			G_SaberModelSetup(ent);
		}
	} else if (!Q_stricmp(key, "SET_SABER_ORIGIN")) {
		int saber = ent->client ? ent->client->ps.saberEntityNum : 0;
		vec3_t origin;
		if (saber >= MAX_CLIENTS && saber < level.num_entities && g_entities[saber].inuse &&
			g_entities[saber].r.ownerNum == n && sscanf(data, "%f %f %f", origin, origin+1, origin+2) == 3) {
			G_SetOrigin(&g_entities[saber], origin);
			trap->LinkEntity((sharedEntity_t *)&g_entities[saber]);
		}
	} else if (!Q_stricmp(key, "SET_WIDTH")) {
		if (ent->NPC) {
			float width = Com_Clamp(1.0f, 1024.0f, (float)atof(data));
			ent->r.mins[0] = ent->r.mins[1] = -width;
			ent->r.maxs[0] = ent->r.maxs[1] = width;
			trap->LinkEntity((sharedEntity_t *)ent);
		}
	} else if (!Q_stricmp(key, "SET_NO_IMPACT_DAMAGE")) {
		actor->noImpact = on;
	} else if (!Q_stricmp(key, "SET_NO_PVS_CULL") || !Q_stricmp(key, "SET_RENDER_CULL_RADIUS")) {
		// Broadcasting keeps the actor in the snapshot. The renderer also
		// needs the full reach of animations that travel away from the root.
		if (!Q_stricmp(key, "SET_RENDER_CULL_RADIUS"))
			JAR_SceneVisual(ent, JAR_SCENE_RADIUS, JAR_SceneRadiusFlags((float)atof(data)));
		if (on && !(ent->r.svFlags & SVF_BROADCAST)) {
			ent->r.svFlags |= SVF_BROADCAST;
			actor->scriptBroadcast = qtrue;
		} else if (!on && actor->scriptBroadcast) {
			ent->r.svFlags &= ~SVF_BROADCAST;
			actor->scriptBroadcast = qfalse;
		}
	} else if (!Q_stricmp(key, "SET_BEHAVIOR_STATE") && !Q_stricmp(data, "BS_REMOVE")) {
		// Stock multiplayer checks only the first local player.
		actor->safeRemove = qtrue;
	} else if (!Q_stricmp(key, "SET_SAFE_REMOVE")) {
		actor->safeRemove = on;
	} else if (!Q_stricmp(key, "SET_FORWARDMOVE")) {
		actor->forward = Com_Clampi(-127, 127, atoi(data));
	} else if (!Q_stricmp(key, "SET_RIGHTMOVE")) {
		actor->right = Com_Clampi(-127, 127, atoi(data));
	} else if (!Q_stricmp(key, "SET_NO_MINDTRICK") || !Q_stricmp(key, "SET_NO_GROUPS") ||
		!Q_stricmp(key, "SET_USE_SUBTITLES") || !Q_stricmp(key, "SET_FIRE_WEAPON_NO_ANIM")) {
		int flag = !Q_stricmp(key, "SET_NO_MINDTRICK") ? SCF_NO_MIND_TRICK :
			!Q_stricmp(key, "SET_NO_GROUPS") ? SCF_NO_GROUPS :
			!Q_stricmp(key, "SET_USE_SUBTITLES") ? SCF_USE_SUBTITLES : SCF_FIRE_WEAPON_NO_ANIM;
		if (ent->NPC) {
			// A fresh firing cue is consumed on the next SP tick,
			// independent of the actor's earlier patrol schedule.
			if (on && flag == SCF_FIRE_WEAPON_NO_ANIM && !(ent->NPC->scriptFlags & flag) &&
				ent->NPC->behaviorState == BS_CINEMATIC)
				ent->NPC->nextBStateThink = level.time + FRAMETIME / 2;
			if (on)
				ent->NPC->scriptFlags |= flag;
			else
				ent->NPC->scriptFlags &= ~flag;
		}
	} else if (!Q_stricmp(key, "SET_IGNOREENEMIES")) {
		if (ent->NPC) {
			if (on) {
				ent->enemy = NULL;
				ent->NPC->scriptFlags &= ~SCF_LOOK_FOR_ENEMIES;
				ent->NPC->scriptFlags |= SCF_DONT_FIRE;
			} else {
				ent->NPC->scriptFlags |= SCF_LOOK_FOR_ENEMIES;
				ent->NPC->scriptFlags &= ~SCF_DONT_FIRE;
			}
		}
	} else if (!Q_stricmp(key, "SET_PLAYER_TEAM") || !Q_stricmp(key, "SET_ENEMY_TEAM")) {
		if (ent->NPC && ent->client) {
			npcteam_t team = !Q_stricmp(data, "TEAM_ENEMY") ? NPCTEAM_ENEMY :
				!Q_stricmp(data, "TEAM_PLAYER") ? NPCTEAM_PLAYER :
				!Q_stricmp(data, "TEAM_NEUTRAL") ? NPCTEAM_NEUTRAL : NPCTEAM_FREE;
			if (!Q_stricmp(key, "SET_PLAYER_TEAM"))
				ent->client->playerTeam = team;
			else
				ent->client->enemyTeam = team;
			ent->enemy = NULL;
		}
	} else if (!Q_stricmp(key, "SET_DAMAGEENTITY")) {
		if (ent->takedamage && atoi(data) > 0)
			G_Damage(ent, ent, ent, NULL, NULL, atoi(data), DAMAGE_NO_ARMOR, MOD_UNKNOWN);
	} else if (!Q_stricmp(key, "SET_FORCE_INVINCIBLE")) {
		if (ent->client)
			Q3_SetInvincible(n, on);
	} else if (!Q_stricmp(key, "SET_CLOAK")) {
		if (ent->client) {
			if (on) Jedi_Cloak(ent);
			else Jedi_Decloak(ent);
		}
	} else if (!Q_stricmp(key, "SET_BOBA_JET_PACK")) {
		if (ent->NPC && ent->client) {
			if (on) Boba_FlyStart(ent);
			else Boba_FlyStop(ent);
		}
	} else if (!Q_stricmp(key, "SET_STARTFRAME")) {
		if (!ent->client)
			actor->startFrame = ent->s.frame = Com_Clampi(0, 65535, atoi(data));
	} else if (!Q_stricmp(key, "SET_ENDFRAME")) {
		if (!ent->client) {
			actor->endFrame = Com_Clampi(0, 65535, atoi(data));
			actor->nextFrame = level.time + 100;
			actor->frameTask = taskID;
			trap->ICARUS_TaskIDSet((sharedEntity_t *)ent, TID_ANIM_BOTH, taskID);
			*complete = qfalse;
		}
	} else if (!Q_stricmp(key, "SET_ANIMFRAME")) {
		if (!ent->client) {
			ent->s.frame = Com_Clampi(0, 65535, atoi(data));
			actor->nextFrame = 0;
			trap->ICARUS_TaskIDComplete((sharedEntity_t *)ent, TID_ANIM_BOTH);
		}
	} else if (!Q_stricmp(key, "SET_LOOP_ANIM")) {
		actor->loop = on;
	} else {
		return qfalse;
	}
	return qtrue;
}
