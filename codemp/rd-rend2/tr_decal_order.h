// Preserve equal-key decal order across tessellation or fog batch boundaries.
#pragma once
static inline bool RB_DrawItemBefore(const uint32_t* keys, uint32_t a, uint32_t b) {
	if (keys[a] != keys[b])
		return keys[a] < keys[b];
	return (keys[a] >> 28) == SS_DECAL && a < b;
}
