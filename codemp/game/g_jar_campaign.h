// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_CAMPAIGN_H
#define G_JAR_CAMPAIGN_H

#include "g_jar_campaign_actors.h"
#include "g_jar_campaign_entities.h"
#include "g_jar_scenes.h"
#include "g_jar_campaign_loadout.h"
#include "jar_campaign_random.h"

qboolean JAR_CampaignMember(int slot);
int JAR_CampaignRecord(const gentity_t *player);
qboolean JAR_CampaignConsole(const char *command);
void JAR_CampaignPrepareShots(void);
void JAR_CampaignPrepareMovement(void);
qboolean JAR_CampaignMovementSupported(void);
qboolean JAR_CampaignDepartedShot(const gentity_t *target, const gentity_t *attacker,
    const gentity_t *shot, int mod, qboolean splash);

void JAR_CampaignBegin(const char *map);
void JAR_CampaignReleaseCheckpoint(void);
qboolean JAR_CampaignActive(void);
const jarCampaignRandom_t *JAR_CampaignRandom(void);
const jarCampaignRandom_t *JAR_CampaignLiveRules(void);
const char *JAR_CampaignMapName(void);
uint32_t JAR_CampaignNextShot(void);
qboolean JAR_CampaignWaiting(void);
qboolean JAR_CampaignBetweenMissions(void);
qboolean JAR_CampaignRestoring(void);
qboolean JAR_CampaignHoldFrame(void);
void JAR_CampaignVoteInput(gentity_t *player, usercmd_t *cmd, qboolean fresh);
qboolean JAR_CampaignReviveInput(gentity_t *player, usercmd_t *cmd);
qboolean JAR_CampaignProtect(gentity_t *target,gentity_t *attacker,int mod,int flags);
qboolean JAR_CampaignProtectAllySplash(const gentity_t *target, int mod);
int JAR_CampaignScaleHit(gentity_t *target,gentity_t *attacker,int damage,int flags);
gentity_t *JAR_CampaignDecisionActor(gentity_t *actor, qboolean ignite);
gentity_t *JAR_CampaignScriptEnemy(gentity_t *actor, gentity_t *enemy);
gentity_t *JAR_CampaignLeader(void);
qboolean JAR_CampaignController(gentity_t *ent);
qboolean JAR_CampaignTriggerTouch(const gentity_t *trigger, const gentity_t *other);
void JAR_CampaignSpawnPoint(gentity_t *player, gentity_t *start);
void JAR_CampaignJoin(gentity_t *player);
void JAR_CampaignPlace(gentity_t *player, const vec3_t at, const vec3_t angles);
qboolean JAR_CampaignFollow(gentity_t *player, gentity_t *lead);
qboolean JAR_CampaignRestoreBody(gentity_t *player);
void JAR_CampaignLeave(int slot);
void JAR_CampaignFrame(void);
void JAR_CampaignExit(const char *target);
qboolean JAR_CampaignCommand(gentity_t *player, const char *command);
int JAR_CampaignObjectiveStatus(const char *name);
void JAR_CampaignScriptEvent(const char *key, const char *value);
qboolean JAR_CampaignKey(const char *name, int delta);

#endif
