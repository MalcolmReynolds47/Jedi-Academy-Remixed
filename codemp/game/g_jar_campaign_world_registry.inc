// SPDX-License-Identifier: GPL-2.0-only
// These tables are defined with the functions they whitelist.
extern const jarCWCallback_t JAR_CW_Callbacks_g_spawn[];
extern const jarCWCallback_t JAR_CW_Callbacks_g_jar_campaign[];
extern const jarCWCallback_t JAR_CW_Callbacks_g_target[];
extern const jarCWCallback_t JAR_CW_Callbacks_g_trigger[];
extern const jarCWCallback_t JAR_CW_Callbacks_g_mover[];
extern const jarCWCallback_t JAR_CW_Callbacks_g_misc[];
extern const jarCWCallback_t JAR_CW_Callbacks_g_items[];
extern const jarCWCallback_t JAR_CW_Callbacks_g_weapon[];
extern const jarCWCallback_t JAR_CW_Callbacks_g_ICARUScb[];
extern const jarCWCallback_t JAR_CW_Callbacks_g_turret[];
extern const jarCWCallback_t JAR_CW_Callbacks_g_turret_G2[];
extern const jarCWCallback_t JAR_CW_Callbacks_NPC_spawn[];
extern const jarCWCallback_t JAR_CW_Callbacks_NPC[];
extern const jarCWCallback_t JAR_CW_Callbacks_NPC_AI_Sentry[];
extern const jarCWCallback_t JAR_CW_Callbacks_NPC_behavior[];
extern const jarCWCallback_t JAR_CW_Callbacks_g_combat[];
extern const jarCWCallback_t JAR_CW_Callbacks_g_object[];

static const jarCWCallback_t *const jarCWCallbacks[] = {
	JAR_CW_Callbacks_g_spawn,
	JAR_CW_Callbacks_g_jar_campaign,
	JAR_CW_Callbacks_g_target,
	JAR_CW_Callbacks_g_trigger,
	JAR_CW_Callbacks_g_mover,
	JAR_CW_Callbacks_g_misc,
	JAR_CW_Callbacks_g_items,
	JAR_CW_Callbacks_g_weapon,
	JAR_CW_Callbacks_g_ICARUScb,
	JAR_CW_Callbacks_g_turret,
	JAR_CW_Callbacks_g_turret_G2,
	JAR_CW_Callbacks_NPC_spawn,
	JAR_CW_Callbacks_NPC,
	JAR_CW_Callbacks_NPC_AI_Sentry,
	JAR_CW_Callbacks_NPC_behavior,
	JAR_CW_Callbacks_g_combat,
	JAR_CW_Callbacks_g_object,
};
