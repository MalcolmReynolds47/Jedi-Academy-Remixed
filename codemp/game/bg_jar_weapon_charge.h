// Shared charge accounting for native player and NPC weapon movement.
#pragma once

typedef enum { JAR_EMPTY_TRANSITION, JAR_EMPTY_WAIT, JAR_EMPTY_NOTIFY } jarEmptyWeapon_t;

// An idle player still needs EV_NOAMMO for automatic weapon selection.
// Reserve the dry-fire delay for an actual attempt to shoot.
static inline jarEmptyWeapon_t BG_EmptyWeapon(pmove_t *move, int msec, qboolean campaignPlayer)
{
    playerState_t *ps = move->ps;
    if (campaignPlayer && move->gametype == GT_FFA && !ps->duelInProgress &&
        !ps->m_iVehicleNum && !ps->emplacedIndex) {
        // Let PM_Weapon finish its normal lowering and raising animations.
        if (ps->weaponstate == WEAPON_DROPPING || ps->weaponstate == WEAPON_RAISING)
            return JAR_EMPTY_TRANSITION;
        if (ps->weaponstate == WEAPON_READY || ps->weaponstate == WEAPON_FIRING) {
            if (ps->weaponTime > 0) return JAR_EMPTY_WAIT;
            if (move->cmd.buttons & (BUTTON_ATTACK | BUTTON_ALT_ATTACK)) {
                ps->weaponTime += 500;
                return JAR_EMPTY_NOTIFY;
            }
            // Match normal idle movement, including a shot whose recovery
            // expired partway through this command.
            ps->weaponTime = 0;
            ps->weaponstate = WEAPON_READY;
            // Notify on the first empty command. While waiting for the
            // new selection, retry at half-second command boundaries.
            const int last = (ps->eventSequence - 1) & (MAX_PS_EVENTS - 1);
            if (ps->eventSequence && ps->events[last] == EV_NOAMMO &&
                ps->eventParms[last] == WP_NUM_WEAPONS + ps->weapon &&
                (unsigned)ps->commandTime % 500u >= (unsigned)msec)
                return JAR_EMPTY_WAIT;
            return JAR_EMPTY_NOTIFY;
        }
    }
    if (ps->weaponTime < 500) ps->weaponTime += 500;
    return JAR_EMPTY_NOTIFY;
}

// Releasing a charge normally synthesizes an attack even when the buttons
// are clear. Cancel it before the usual release check at mission results.
// Earlier charge ticks remain paid. Never change a switch or cooldown.
static inline void BG_CancelMissionCharge(playerState_t *ps)
{
    if (ps->weapon == WP_DISRUPTOR && ps->zoomMode == 1) {
        ps->zoomMode = 0;
        ps->zoomTime = ps->commandTime;
        ps->zoomLocked = qfalse;
    }
    if (ps->weaponstate != WEAPON_CHARGING && ps->weaponstate != WEAPON_CHARGING_ALT) return;
    ps->weaponstate = WEAPON_READY;
    ps->weaponChargeTime = ps->weaponChargeSubtractTime = 0;
    ps->eFlags &= ~(EF_FIRING | EF_ALT_FIRING);
    if (ps->weapon == WP_ROCKET_LAUNCHER) BG_ClearRocketLock(ps);
}

static inline qboolean BG_HoldWeaponCharge(pmove_t *move, qboolean alternate)
{
    playerState_t *ps = move->ps;
    const weaponData_t *gun = &weaponData[ps->weapon];
    const int base = alternate ? gun->altEnergyPerShot : gun->energyPerShot;
    const int tick = alternate ? gun->altChargeSub : gun->chargeSub;
    const int limit = alternate ? gun->altMaxCharge : gun->maxCharge;
    int *balance = &ps->ammo[gun->ammoIndex];

    if (move->jarManualNPCAmmo && *balance == -1) return qtrue;
    if (*balance < base + tick) return qfalse;
    const int now = move->cmd.serverTime;
    if (now - ps->weaponChargeTime < limit && ps->weaponChargeSubtractTime < now) {
        *balance -= tick;
        ps->weaponChargeSubtractTime = now + (alternate ? gun->altChargeSubTime : gun->chargeSubTime);
    }
    return qtrue;
}
