// Portal Gun equipment and snapshot fields shared by MP game and cgame. GPL-2.0-only.
#pragma once

enum {
    JAR_MP_PORTALGUN_MODE = 13,
    JAR_MP_PORTALGUN_BLUE = 70,
    JAR_MP_PORTALGUN_ORANGE = 71,
    JAR_MP_PORTALGUN_HALF_WIDTH = 32,
    JAR_MP_PORTALGUN_HALF_HEIGHT = 52
};

static inline int JAR_MP_PortalGunEndpoint(const entityState_t *state) {
    return state->eType == ET_GENERAL && state->generic1 == 250 &&
        (state->bolt2 == JAR_MP_PORTALGUN_BLUE || state->bolt2 == JAR_MP_PORTALGUN_ORANGE);
}
