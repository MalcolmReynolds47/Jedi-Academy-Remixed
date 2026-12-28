// SPDX-License-Identifier: GPL-2.0-only
// Only the player's predicted movement changes. Keep world gravity, NPCs,
// scripted movers, projectiles, jump pads and Force timing at native values.
#include "g_jar_sandbox.h"

enum { JAR_CAMPAIGN_RUN_SPEED = 250 };
static struct {
	int gravity, speed;
	qboolean supported;
} campaignMovement;

qboolean JAR_CampaignMovementSupported(void)
{
	return campaignMovement.supported;
}

static float JAR_CampaignMoveRoll(const jarCampaignRandom_t *rules, const char *target)
{
	// First SP Apply on each map. No client counters or repeated scaling.
	const uint32_t decision = JAR_CR_Decision(rules, JAR_CampaignMapName(), 0,
		rules->mode ? "live-cvars-reroll-v1" : "live-cvars-v1", target);
	return (decision % 101) / 100.0f;
}

void JAR_CampaignPrepareMovement(void)
{
	const jarCampaignRandom_t *rules = JAR_CampaignLiveRules();
	memset(&campaignMovement, 0, sizeof(campaignMovement));
	if (!rules || level.gametype != GT_FFA ||
		level.maxclients < 2 || level.maxclients > 4 || trap->Cvar_VariableIntegerValue("jar_sandbox"))
		return;

	// A same-named replacement can have completely different traversal.
	// Keep eligibility tied to the audited retail map and checksum together.
	char checksum[48];
	const char *name = JAR_CampaignMapName();
	trap->Cvar_VariableStringBuffer("sv_mapChecksum", checksum, sizeof(checksum));
	if ((!strcmp(name, "t1_fatal") && !strcmp(checksum, "1064867863")) ||
		(!strcmp(name, "t1_sour") && !strcmp(checksum, "-1948688952")) ||
		(!strcmp(name, "hoth3") && !strcmp(checksum, "1744995921")) ||
		(!strcmp(name, "t3_byss") && !strcmp(checksum, "-255305515")) ||
		(!strcmp(name, "t3_bounty") && !strcmp(checksum, "-993458320"))) {
		campaignMovement.supported = qtrue;
		if (rules->flags & JAR_CR_GRAVITY)
			campaignMovement.gravity = (int)(DEFAULT_GRAVITY *
				(0.75f + 0.25f * JAR_CampaignMoveRoll(rules, "g_gravity")) + 0.5f);
		if (rules->flags & JAR_CR_SPEED)
			campaignMovement.speed = (int)(JAR_CAMPAIGN_RUN_SPEED *
				(1.0f + 0.25f * JAR_CampaignMoveRoll(rules, "g_speed")) + 0.5f);
	}
	if ((rules->flags & JAR_CR_MOVEMENT) && trap->Cvar_VariableIntegerValue("developer"))
		trap->Print("Campaign movement %s flags=%d gravity=%d speed=%d (0=native)\n",
			name, rules->flags & JAR_CR_MOVEMENT, campaignMovement.gravity, campaignMovement.speed);
}

void JAR_CampaignPlayerMovement(gentity_t *player)
{
	if ((!campaignMovement.gravity && !campaignMovement.speed) || !JAR_CampaignPlayer(player) ||
		player->NPC || player->s.eType != ET_PLAYER || player->r.svFlags & SVF_BOT ||
		player->client->bodyGrabIndex != ENTITYNUM_NONE || player->client->ewebIndex ||
		jarMonitors[player->s.number].camera || JAR_CampaignWaiting() || JAR_CampaignRestoring() ||
		JAR_SceneTravelLocked() || !JAR_LoadoutManaged(player->s.number) || JAR_MP_ActorControlled(player))
		return;
	playerState_t *ps = &player->client->ps;
	if (ps->clientNum != player->s.number || ps->duelInProgress || ps->m_iVehicleNum ||
		ps->emplacedIndex || ps->fallingToDeath || ps->eFlags2 & (EF2_HELD_BY_MONSTER | EF2_SHIP_DEATH) ||
		ps->pm_flags & (PMF_FOLLOW | PMF_SCOREBOARD) || ps->stats[STAT_JAR_ACTOR_GRAVITY] ||
		ps->stats[STAT_JAR_ACTOR_FRICTION]) return;

	// Called only on the ordinary gravity path after each native baseline
	// was restored. A server override wins. Both peers use the existing
	// gravity and basespeed snapshot fields in Pmove and BG_AdjustClientSpeed.
	if (campaignMovement.gravity && g_gravity.value == DEFAULT_GRAVITY && ps->gravity == DEFAULT_GRAVITY)
		ps->gravity = campaignMovement.gravity;
	if (campaignMovement.speed && g_speed.value == JAR_CAMPAIGN_RUN_SPEED &&
		ps->basespeed == JAR_CAMPAIGN_RUN_SPEED && ps->speed == JAR_CAMPAIGN_RUN_SPEED)
		ps->speed = ps->basespeed = campaignMovement.speed;
}
