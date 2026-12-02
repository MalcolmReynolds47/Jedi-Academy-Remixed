// Movement fixes applied to a decoded network command before game dispatch. GPL-2.0-only.
#pragma once

#include "game/bg_jar_physgun_input.h"

static inline void SV_ApplyLegacyUsercmdFixes(usercmd_t& cmd,const playerState_t* player)
{
	if (cmd.forcesel == FP_LEVITATION || cmd.forcesel >= NUM_FORCE_POWERS)
		cmd.forcesel = 0xFFu;

	// During a confirmed Physgun turn, this field carries two mouse deltas.
	// The game consumes them and restores the view roll before running movement.
	if (!(cmd.buttons & BUTTON_JAR_PHYSGUN_TURN) || !JAR_PhysgunHolding(player,cmd.buttons)) {
		cmd.angles[ROLL] = 0;
		cmd.buttons &= ~BUTTON_JAR_PHYSGUN_TURN;
	}
}
