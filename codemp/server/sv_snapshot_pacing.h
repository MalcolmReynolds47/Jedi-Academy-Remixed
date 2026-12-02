// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <cmath>

// Account for the channel header and network overhead as in SV_RateMsec.
constexpr int SV_RATE_HEADER_BYTES = 48;

inline int SV_NextFragmentTime(int now, int scheduledTime, int tickMsec,
                               int payloadBytes, int rate, float timescale) {
    const double cost = (payloadBytes + SV_RATE_HEADER_BYTES) * 1000.0 * timescale / std::max(1, rate);
    // Keep ordinary tick rounding from accumulating on every fragment.
    // A hitch grants at most one tick of catch-up time.
    return std::max(scheduledTime, now - tickMsec) + std::max(1, static_cast<int>(std::ceil(cost)));
}
