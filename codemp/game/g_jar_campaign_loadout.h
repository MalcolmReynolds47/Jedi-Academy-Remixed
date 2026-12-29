// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_CAMPAIGN_LOADOUT_H
#define G_JAR_CAMPAIGN_LOADOUT_H
#include "g_jar_campaign_save.h"

// Include after g_local.h. The campaign controller owns party membership,
// identity, mission selection, checkpoint storage and permission to commit.
enum { JAR_REGROUP_HEALTH = 25 };

uint32_t JAR_CampaignArsenal(int destination);
uint32_t JAR_CampaignArsenalFor(int destination, const jarCampaignRandom_t *rules);
// Pass the mission-entry copy before assigning its new randomizer settings.
void JAR_LoadoutRestartArsenal(jarCampaignSave_t *entry, const jarCampaignRandom_t *rules);
void JAR_LoadoutInit(int mapId);
void JAR_LoadoutProgress(const jarCampaignProgress_t *progress);
qboolean JAR_LoadoutImport(int slot, const jarCampaignCharacter_t *profile);
qboolean JAR_LoadoutExport(int slot, jarCampaignCharacter_t *profile);
qboolean JAR_LoadoutTransition(jarCampaignCharacter_t *profile, int destination);
void JAR_LoadoutDisconnect(int slot);
void JAR_LoadoutHoldChoice(int slot, int record);
void JAR_LoadoutResumeChoice(int slot, int record);
void JAR_LoadoutSaveChoices(jarCampaignSave_t *party, int destination);
qboolean JAR_LoadoutKeepsWeapon(const gentity_t *ent);
void JAR_LoadoutDowned(const gentity_t *ent);
void JAR_LoadoutSpawn(gentity_t *ent);
void JAR_LoadoutRestoreHolster(gentity_t *ent, int holster);
void JAR_LoadoutUserinfo(int slot, char *userinfo);
qboolean JAR_LoadoutManaged(int slot);
qboolean JAR_LoadoutCommand(gentity_t *ent, const char *command);
qboolean JAR_LoadoutOffer(int destination);
qboolean JAR_LoadoutReady(int slot);
qboolean JAR_LoadoutCommit(int destination, qboolean allowDefaults);
void JAR_LoadoutAbortTravel(void);
void JAR_LoadoutCancel(void);
int JAR_LoadoutNextStyle(gentity_t *ent, int current);
void JAR_LoadoutForceReward(gentity_t *actor, int power, int rank);
void JAR_LoadoutScriptWeapon(gentity_t *actor, int weapon);
#endif
