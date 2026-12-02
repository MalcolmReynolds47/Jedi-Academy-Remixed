// Shared charge accounting for native player and NPC weapon movement.
#pragma once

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
