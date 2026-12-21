// Both weapons share the SP strike animations. Their model origins
// and axes differ. Sweep the actual shaft during the contact frames.
extern void G_Knockdown(gentity_t *victim);

static void NPC_StaffContact(gentity_t *npc)
{
	const playerState_t *ps = &npc->client->ps;
	const renderInfo_t *rig = &npc->client->renderInfo;
	const qboolean noghri = npc->client->NPC_class == CLASS_NOGHRI;
	if (ps->torsoTimer <= 0 || ps->weapon != (noghri ? WP_BLASTER : WP_MELEE) ||
		TIMER_Done(npc, "staffStrike") || !npc->ghoul2 || rig->lastG2 != npc->ghoul2 ||
		!rig->staffBolt || !trap->G2API_HasGhoul2ModelOnIndex(&npc->ghoul2, 1) ||
		(npc->NPC->scriptFlags & SCF_DONT_FIRE))
		return;

	float begin, end, frame, speed;
	int first, last, flags;
	switch (ps->torsoAnim)
	{
	case BOTH_TUSKENATTACK1:
	case BOTH_TUSKENATTACK2: begin = .3f; end = .7f; break;
	case BOTH_TUSKENATTACK3: begin = .1f; end = .5f; break;
	case BOTH_TUSKENLUNGE1: begin = .3f; end = .5f; break;
	default: return;
	}
	if (!trap->G2API_GetBoneAnim(npc->ghoul2, "lower_lumbar", level.time, &frame, &first,
		&last, &flags, &speed, NULL, 0) || last == first)
		return;
	const float progress = (frame - first) / (last - first);
	if (progress <= begin || progress >= end)
		return;

	vec3_t angles = {0, ps->viewangles[YAW], 0};
	vec3_t mins = {-2, -2, -2}, maxs = {2, 2, 2};
	mdxaBone_t matrix;
	vec3_t base, dir, tip;
	trace_t trace;
	if (!trap->G2API_GetBoltMatrix(npc->ghoul2, 1, rig->staffBolt - 1, &matrix,
		angles, npc->r.currentOrigin, level.time, NULL, npc->modelScale))
		return;
	BG_GiveMeVectorFromMatrix(&matrix, ORIGIN, base);
	BG_GiveMeVectorFromMatrix(&matrix, noghri ? POSITIVE_Y : NEGATIVE_Y, dir);
	if (!noghri)
		VectorMA(base, -20, dir, base);
	VectorMA(base, noghri ? 48 : 78, dir, tip);
	trap->Trace(&trace, base, mins, maxs, tip, npc->s.number, MASK_SHOT, qfalse, 0, 0);
	if (trace.entityNum >= ENTITYNUM_WORLD)
		return;
	gentity_t *victim = &g_entities[trace.entityNum];
	if (!victim->takedamage || !victim->client || !NPC_ValidEnemy(victim) ||
		(victim->flags & FL_DONT_SHOOT) || !NPC_ClearLOS4(victim))
		return;
	TIMER_Remove(npc, "staffStrike");
	const int damage = noghri ? Q_irand(12, 20) :
		Q_irand(5, 10) * (1 + Com_Clampi(0, 3, g_npcspskill.integer));
	G_Sound(victim, CHAN_WEAPON, G_SoundIndex(va("sound/weapons/tusken_staff/stickhit%d.mp3", Q_irand(1, 4))));
	G_Damage(victim, npc, npc, dir, trace.endpos, damage, DAMAGE_NO_KNOCKBACK, MOD_MELEE);
	if (victim->inuse && victim->health > 0 && victim->client &&
		(damage > (noghri ? 17 : 19) ||
		 (!noghri && victim->client->NPC_class == CLASS_JAWA && !Q_irand(0, 1))))
		G_Knockdown(victim);
}

static qboolean NPC_NoghriStaff(gentity_t *npc)
{
	playerState_t *ps = &npc->client->ps;
	if (ps->weapon != WP_BLASTER || !JAR_MP_AutonomousNPC(npc) ||
		npc->painDebounceTime > level.time || PM_InKnockDown(ps) ||
		(npc->NPC->scriptFlags & (SCF_DONT_FIRE | SCF_FORCED_MARCH | SCF_FIRE_WEAPON)) ||
		npc->NPC->surrenderTime > level.time || ps->fd.forceGripBeingGripped > level.time)
		return qfalse;
	if (ps->torsoTimer > 0 && ps->torsoAnim >= BOTH_TUSKENATTACK1 && ps->torsoAnim <= BOTH_TUSKENATTACK3)
		return qtrue;
	gentity_t *enemy = npc->enemy;
	if (!enemy || !NPC_ValidEnemy(enemy) || !NPC_Noticeable(enemy) ||
		(enemy->flags & FL_DONT_SHOOT) || ps->weaponTime > 0 ||
		DistanceSquared(enemy->r.currentOrigin, npc->r.currentOrigin) >= 48*48 ||
		!NPC_ClearLOS4(enemy) || !TIMER_Done(npc, "staffRecovery"))
		return qfalse;
	NPC_FaceEnemy(qtrue);
	if (!InFront(enemy->r.currentOrigin, npc->r.currentOrigin, ps->viewangles, .55f))
		return qtrue;
	npc->NPC->attackHoldTime = 0;
	const int anim = Q_irand(BOTH_TUSKENATTACK1, BOTH_TUSKENATTACK3);
	NPC_SetAnim(npc, SETANIM_BOTH, anim, SETANIM_FLAG_HOLD | SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_RESTART);
	ps->weaponTime = ps->torsoTimer;
	TIMER_Set(npc, "staffStrike", ps->weaponTime);
	TIMER_Set(npc, "staffRecovery", Q_irand(1500, 2000));
	G_Sound(npc, CHAN_WEAPON, G_SoundIndex(va("sound/weapons/tusken_staff/swing%d.mp3", Q_irand(1, 4))));
	return qtrue;
}
