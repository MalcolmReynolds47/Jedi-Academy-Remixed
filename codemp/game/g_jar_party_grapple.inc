// SPDX-License-Identifier: GPL-2.0-only
// A restored party may have different seats. Release the temporary
// two-body lock while preserving the damage already dealt.
static void ReleasePartyGrapple(gclient_t *client) {
    playerState_t *ps = &client->ps;
    client->grappleState = 0;
    client->grappleIndex = ENTITYNUM_NONE;
    if (BG_InGrappleMove(ps->torsoAnim) || BG_InGrappleMove(ps->legsAnim)) {
        ps->torsoAnim = ps->legsAnim = BOTH_STAND1;
        ps->torsoTimer = ps->legsTimer = ps->weaponTime = 0;
    }
}
