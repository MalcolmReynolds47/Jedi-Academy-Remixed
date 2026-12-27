// Client presentation for multiplayer campaign scripts.
#ifndef CG_JAR_SCENES_H
#define CG_JAR_SCENES_H

void CG_JARSceneReset(void);
void CG_JARMissionReset(void);
qboolean CG_JARMissionActive(void);
qboolean CG_JARBetweenMissions(void);
void CG_JARMissionDraw(void);
qboolean CG_JARMissionCommand(const char *cmd);
float CG_JARViewFov(void);
void CG_JARViewLight(const vec3_t origin, float radius, float red, float green, float blue);
void CG_JARViewOverlay(void);
qboolean CG_JARSceneCommand(const char *cmd);
qboolean CG_JARSceneView(void);
qboolean CG_JARSceneFilming(void);
qboolean CG_JARSceneHidePlayer(int type);
int CG_JARSceneModelFlags(int type, int number);
float CG_JARSceneRadius(int number, float fallback);
qboolean CG_JARSceneDraw(void);
void CG_JARSceneVisuals(void);
void CG_JARSceneInput(usercmd_t *cmd, const playerState_t *ps);

#endif
