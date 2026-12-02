// Translate a human multiplayer session team into the faction used by native NPC AI.
#pragma once
#include "teams.h"

static inline npcteam_t JAR_MP_PlayerFaction(int gameType, int sessionTeam)
{
 if (sessionTeam == TEAM_SPECTATOR) return NPCTEAM_NEUTRAL;
 if (gameType < GT_TEAM || sessionTeam == TEAM_BLUE) return NPCTEAM_PLAYER;
 return sessionTeam == TEAM_RED ? NPCTEAM_ENEMY : NPCTEAM_NEUTRAL;
}
