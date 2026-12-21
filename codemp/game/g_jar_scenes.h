// Multiplayer campaign script state. Call after g_local.h.
#ifndef G_JAR_SCENES_H
#define G_JAR_SCENES_H

void JAR_SceneInit(void);
void JAR_SceneMissionStart(qboolean touchStart);
qboolean JAR_SceneOpeningAim(void);
void JAR_SceneShutdown(void);
void G_RunScriptTasks(gentity_t *ent);
void JAR_SceneFrame(void);
void JAR_SceneGroup(gentity_t *actor, const char *group);
void JAR_SceneScepter(gentity_t *actor);
void JAR_SceneHandoff(int from, int to);
void JAR_SceneForget(int entityNum);
qboolean JAR_SceneTemporaryPoint(int entityNum);
qboolean JAR_SceneProtected(gentity_t *ent, int mod);
void JAR_SceneJoin(int clientNum);
void JAR_SceneInput(gentity_t *ent, usercmd_t *cmd);
qboolean JAR_SceneActive(void);
qboolean JAR_SceneTravelLocked(void);
qboolean JAR_SceneSkip(void);
qboolean JAR_SceneCanSkip(void);
unsigned JAR_SceneGeneration(void);
qboolean JAR_SceneAdvancing(void);
void JAR_SceneCancelAdvance(void);
int JAR_SceneSave(void *out, int capacity);
qboolean JAR_SceneLoad(const void *src, int bytes, const int *slotMap, int numSlots, qboolean validateOnly);

#endif
