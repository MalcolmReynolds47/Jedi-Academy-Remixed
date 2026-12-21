// SPDX-License-Identifier: GPL-2.0-only
// A restored party may have different seats. Release the temporary
// two-body lock while preserving the damage already dealt.
static void ReleasePartyGrapple(gclient_t *client) {
    playerState_t *ps = &client->ps;
    client->grappleState = 0;
    client->grappleIndex = ENTITYNUM_NONE;
    if (ps->eFlags2 & EF2_HELD_BY_MONSTER) {
        ps->eFlags2 &= ~EF2_HELD_BY_MONSTER;
        ps->hasLookTarget = qfalse;
        ps->lookTarget = ENTITYNUM_NONE;
        ps->viewangles[ROLL] = 0;
        if (ps->legsAnim == BOTH_SWIM_IDLE1 && ps->torsoAnim == BOTH_FALLDEATH1) {
            ps->legsAnim = ps->torsoAnim = BOTH_STAND1;
            ps->legsTimer = ps->torsoTimer = ps->weaponTime = 0;
        }
    }
    if (BG_InGrappleMove(ps->torsoAnim) || BG_InGrappleMove(ps->legsAnim) ||
        ps->legsAnim == BOTH_GRABBED || ps->legsAnim == BOTH_HANG_IDLE ||
        ps->legsAnim == BOTH_HANG_ATTACK || ps->legsAnim == BOTH_HANG_PAIN) {
        ps->torsoAnim = ps->legsAnim = BOTH_STAND1;
        ps->torsoTimer = ps->legsTimer = ps->weaponTime = 0;
    }
}
