// Shared charge accounting for native player and NPC weapon movement.
#pragma once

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
