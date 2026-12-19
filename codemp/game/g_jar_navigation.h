// Supplemental server navigation. GPL-2.0-only.
#pragma once

void JAR_NavBegin(int checksum);
void JAR_NavFrame(void);
void JAR_NavEnd(void);
void JAR_NavReport(void);
qboolean JAR_NavDirection(gentity_t *npc, const vec3_t goal, vec3_t heading, usercmd_t *cmd);
qboolean JAR_NavCover(gentity_t *npc, const vec3_t threat, vec3_t point);
