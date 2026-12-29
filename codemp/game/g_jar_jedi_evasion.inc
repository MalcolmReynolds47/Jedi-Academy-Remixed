// SPDX-License-Identifier: GPL-2.0-only
// Special attack responses shared with the native Jedi decision tests.

// A low block can accompany a jump. Check the trajectory before charging
// jump recovery. Combat checks it again after the final steering decision.
static evasionType_t Jedi_LowParry(gentity_t *self, usercmd_t *cmd, evasionType_t jump, qboolean duel)
{
	if (!duel || self != NPCS.NPC || cmd != &NPCS.ucmd ||
		(jump != EVASION_JUMP && jump != EVASION_FJUMP))
		return EVASION_PARRY;

	playerState_t *ps = &self->client->ps;
	if (ps->groundEntityNum == ENTITYNUM_NONE || ps->forceHandExtend != HANDEXTEND_NONE ||
		(ps->pm_flags & PMF_RESPAWNED) || PM_InKnockDown(ps) || BG_InRoll(ps, ps->legsAnim))
		return EVASION_PARRY;
	// Releasing the button still launches a charged Force jump.
	if ((ps->pm_flags & PMF_JUMP_HELD) && cmd->upmove >= 10)
		return EVASION_PARRY;
	// PMove suppresses jump input through the end of a lunge or leap.
	if (jump == EVASION_JUMP && (cmd->upmove < 10 || ps->fd.forceJumpCharge ||
		ps->saberMove == LS_A_LUNGE || ps->saberMove == LS_A_JUMP_T__B_))
		return EVASION_PARRY;
	if (jump == EVASION_FJUMP && (!ps->fd.forceJumpCharge || self->s.groundEntityNum == ENTITYNUM_NONE ||
		ps->fd.forcePowerDuration[FP_LEVITATION] > level.time || !WP_ForcePowerUsable(self, FP_LEVITATION)))
		return EVASION_PARRY;

	const float vertical = ps->velocity[2];
	Jedi_CheckJumps();
	if (jump == EVASION_FJUMP && ps->fd.forceJumpCharge)
		return EVASION_FJUMP;
	if (jump == EVASION_JUMP && cmd->upmove >= 10)
		return EVASION_JUMP_PARRY;
	ps->velocity[2] = vertical;
	return EVASION_PARRY;
}

static void Jedi_BackOff(int duration)
{
	gentity_t *self = NPCS.NPC;
	static const char *const cancel[] = {
		"roamTime", "strafeLeft", "strafeRight", "walking", "moveforward",
		"movenone", "moveright", "moveleft", "movecenter", "noRetreat"
	};
	for (int i = 0; i < ARRAY_LEN(cancel); ++i)
		TIMER_Set(self, cancel[i], -1);
	TIMER_Set(self, "moveback", duration);
	NPCS.ucmd.forwardmove = -127;
	NPCS.ucmd.rightmove = NPCS.ucmd.upmove = 0;
	NPCS.ucmd.buttons &= ~BUTTON_WALKING;
	VectorClear(self->client->ps.moveDir);
}

// SP picks the side assuming we're facing the attacker. With a roll
// coming from directly behind, that can carry us back into its path.
static int Jedi_RollSide(gentity_t *self, const vec3_t toSelf, const vec3_t enemyRight, int side)
{
	const playerState_t *ps = &self->client->ps;
	if (!JAR_JediCampaignGuard(self) || (ps->fd.forcePowersActive & (1 << FP_SPEED)) ||
		NPCS.ucmd.upmove > 0 || ps->fd.forceJumpCharge ||
		fabsf(DotProduct(toSelf, enemyRight)) < self->r.maxs[0] + 2.0f)
		return side;

	vec3_t yaw = {0, ps->viewangles[YAW], 0}, right;
	AngleVectors(yaw, NULL, right, NULL);
	// Keep oblique approaches and turns already carrying us away.
	if (DotProduct(right, enemyRight) <= 0.9f || DotProduct(toSelf, right) * side >= 0)
		return side;

	// The roll arcs forward as we turn. Check the immediate step and
	// room for a 192-unit roll. Fast turns can curl past straight ahead.
	// NPC_MoveDirClear halves its arguments.
	const int reach = 2 * 192;
	const int outward = side < 0 ? reach : -reach;
	if (!NPC_MoveDirClear(0, -side, qfalse) || !NPC_MoveDirClear(0, outward, qfalse) ||
		!NPC_MoveDirClear(reach, 0, qfalse) || !NPC_MoveDirClear(reach, outward, qfalse) ||
		!NPC_MoveDirClear(reach, -outward / 4, qfalse))
		return side;
	return -side;
}

// SP reacts to a staff or dual spin by making space. Against a forward
// roll it sidesteps the approach or jumps over the finishing stab.
static qboolean Jedi_EvadeSpecial(void)
{
	gentity_t *self = NPCS.NPC;
	gentity_t *other = self->enemy;
	playerState_t *ps = &self->client->ps;
	if (!JAR_MP_AutonomousNPC(self) || !NPC_PlayerInPlay(other) ||
		ps->weapon != WP_SABER || ps->saberLockTime > level.time ||
		ps->groundEntityNum == ENTITYNUM_NONE || ps->forceHandExtend != HANDEXTEND_NONE ||
		ps->m_iVehicleNum || PM_InKnockDown(ps) || BG_InRoll(ps, ps->legsAnim) ||
		!TIMER_Done(self, "specialEvasion"))
		return qfalse;

	playerState_t *foe = &other->client->ps;
	if (foe->weapon != WP_SABER || foe->saberLockTime > level.time || BG_SabersOff(foe))
		return qfalse;
	const qboolean spin = foe->torsoAnim == BOTH_SPINATTACK6 || foe->torsoAnim == BOTH_SPINATTACK7;
	const qboolean stab = foe->torsoAnim == BOTH_ROLL_STAB;
	if (!spin && !stab && !(foe->torsoAnim == BOTH_ROLL_F &&
		((other->client->pers.cmd.buttons & BUTTON_ATTACK) || (foe->eFlags & EF_FIRING))))
		return qfalse;

	// The roll-stab pose outlasts its damaging frames. Other damage
	// modes can still hit during recovery, as can a spinning saber.
	if (stab && d_saberSPStyleDamage.integer && !g_saberRealisticCombat.integer &&
		!foe->saberInFlight && foe->torsoTimer >= 0 && JAR_JediCampaignGuard(self) &&
		other->localAnimIndex >= 0 && other->localAnimIndex < MAX_ANIM_FILES &&
		bgAllAnims[other->localAnimIndex].anims &&
		BG_AnimLength(other->localAnimIndex, BOTH_ROLL_STAB) - foe->torsoTimer > SABER_ROLL_STAB_DAMAGE_TIME)
		return qfalse;

	const float reach = (self->r.maxs[0] + other->r.maxs[0]) * 1.5f + WP_SaberLength(other) + 24;
	const float distance = DistanceSquared(ps->origin, foe->origin);
	vec3_t yaw = {0, foe->viewangles[YAW], 0};
	if (distance >= reach * reach || !InFront(ps->origin, foe->origin, yaw, spin ? 0.0f : 0.25f) ||
		!NPC_ClearLOS4(other))
		return qfalse;
	// Leading a mission encounter does not grant SP's boss reactions.
	// Single-saber Alora and dark Rosh still have to make the rank roll.
	const qboolean expert = self->client->NPC_class == CLASS_SHADOWTROOPER ||
		(JAR_JediCampaignGuard(self) ? JAR_LockBoss(self) :
			(self->NPC_type && !Q_stricmpn(self->NPC_type, "alora", 5)) || JAR_CampaignIsBoss(self));
	if (!expert && Q_irand(spin ? 0 : -3, self->NPC->rank) <= RANK_LT_JG)
		return qfalse;

	if (spin) {
		if (!NPC_MoveDirClear(-127, 0, qfalse)) return qfalse;
		Jedi_BackOff(1000);
		TIMER_Set(self, "specialEvasion", 1000);
		if (d_JediAI.integer) trap->Print("Jedi evasion %d spin retreat\n", self->s.number);
		return qtrue;
	}
	const qboolean grounded = (self->NPC->scriptFlags & SCF_NO_ACROBATICS) != 0;
	if (grounded || (!stab && distance >= 3000)) {
		vec3_t right, dir;
		AngleVectors(yaw, NULL, right, NULL);
		VectorSubtract(ps->origin, foe->origin, dir);
		int side = DotProduct(dir, right) > 0 ? -127 : 127;
		if (NPC_MoveDirClear(0, side, qfalse)) {
			const qboolean roll = !grounded && ps->weaponTime <= 0;
			// A full roll clears saberMove and postpones PMove's contact
			// response. Let it play before committing to a new roll.
			if (roll && JAR_JediPendingMove(self)) return qfalse;
			if (roll) side = Jedi_RollSide(self, dir, right, side);
			TIMER_Set(self, "duck", Q_irand(500, 1500));
			TIMER_Set(self, side < 0 ? "strafeLeft" : "strafeRight", Q_irand(500, 1500));
			TIMER_Set(self, side < 0 ? "strafeRight" : "strafeLeft", -1);
			NPCS.ucmd.forwardmove = 0;
			NPCS.ucmd.rightmove = side;
			NPCS.ucmd.upmove = -127;
			VectorClear(ps->moveDir);
			if (roll) {
				NPC_SetAnim(self, SETANIM_BOTH, side < 0 ? BOTH_ROLL_L : BOTH_ROLL_R,
					SETANIM_FLAG_OVERRIDE | SETANIM_FLAG_HOLD);
				G_AddEvent(self, EV_ROLL, 0);
				ps->saberMove = LS_NONE;
			}
			TIMER_Set(self, "specialEvasion", 3000);
			if (d_JediAI.integer) trap->Print("Jedi evasion %d roll sidestep\n", self->s.number);
			return qtrue;
		}
		if (grounded) return qfalse;
	}

	// A clear step behind the Jedi does not guarantee a safe landing.
	// Defer the campaign retreat until the full trajectory is checked.
	const qboolean defer = JAR_JediCampaignGuard(self);
	const usercmd_t previous = NPCS.ucmd;
	const float vertical = ps->velocity[2];
	int retreat = 0;
	NPCS.ucmd.forwardmove = NPCS.ucmd.rightmove = NPCS.ucmd.upmove = 0;
	if (!defer) VectorClear(ps->moveDir);
	if (ps->fd.forcePowerLevel[FP_LEVITATION] && WP_ForcePowerUsable(self, FP_LEVITATION) &&
		(expert || Q_irand(-3, self->NPC->rank) > RANK_CREWMAN)) {
		if (Q_irand(0, 2) && NPC_MoveDirClear(-127, 0, qfalse)) {
			retreat = Q_irand(500, 1000);
			if (defer) NPCS.ucmd.forwardmove = -127;
			else Jedi_BackOff(retreat);
		}
		ps->fd.forceJumpCharge = 320;
	} else {
		NPCS.ucmd.upmove = 127;
	}
	Jedi_CheckJumps();
	if (!ps->fd.forceJumpCharge && NPCS.ucmd.upmove <= 0) {
		if (defer) {
			NPCS.ucmd = previous;
			ps->velocity[2] = vertical; // Force jump calculation clamps falls.
		}
		return qfalse;
	}
	if (defer) {
		if (retreat) Jedi_BackOff(retreat);
		else VectorClear(ps->moveDir);
	}
	TIMER_Set(self, "specialEvasion", ps->fd.forceJumpCharge ? 3000 : 2000);
	if (d_JediAI.integer) trap->Print("Jedi evasion %d roll jump\n", self->s.number);
	return qtrue;
}
