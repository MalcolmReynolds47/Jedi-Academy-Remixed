// SPDX-License-Identifier: GPL-2.0-only
#ifndef G_JAR_LOCK_ROLES_H
#define G_JAR_LOCK_ROLES_H

// SP NPC_spawn assigns these roles before a lock. MP shares classes
// between several distinct characters, so keep the named exceptions.
static inline qboolean JAR_LockBoss(const gentity_t *actor)
{
	if (!actor || actor->s.eType != ET_NPC || !actor->NPC || !actor->client)
		return qfalse;
	switch (actor->client->NPC_class) {
	case CLASS_DESANN:
	case CLASS_TAVION:
	case CLASS_LUKE:
	case CLASS_KYLE:
		return qtrue;
	default:
		return actor->NPC_type && (!Q_stricmp(actor->NPC_type, "yoda") ||
			!Q_stricmp(actor->NPC_type, "tavion_scepter") || !Q_stricmp(actor->NPC_type, "alora_dual"));
	}
}

static inline qboolean JAR_LockSubboss(const gentity_t *actor)
{
	return actor && actor->s.eType == ET_NPC && actor->NPC && actor->client && actor->NPC_type &&
		(!Q_stricmp(actor->NPC_type, "alora") || !Q_stricmp(actor->NPC_type, "rosh_dark")) &&
		!JAR_LockBoss(actor);
}

#endif
