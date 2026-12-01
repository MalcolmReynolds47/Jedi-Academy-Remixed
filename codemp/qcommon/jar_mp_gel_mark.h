// Native MP marking query for persistent gel on triangle meshes. The argument
// still describes exactly one fixed-size point buffer. Older renderers reject
// its negative capacity before writing any fragment.
#pragma once
enum { JAR_MP_GEL_MARK_POINTS = 384, JAR_MP_GEL_MARK_REQUEST = -JAR_MP_GEL_MARK_POINTS };

static inline int JAR_MP_DecodeGelMark(int numPoints, int* capacity) {
	if (numPoints != 4 || *capacity != JAR_MP_GEL_MARK_REQUEST)
		return 0;
	*capacity = JAR_MP_GEL_MARK_POINTS;
	return 1;
}

// A two-sided wall can be visible on the opposite side of its BSP face plane.
static inline int JAR_MP_MarkFacingAllowed(float facing, int twoSidedGel) {
	return facing <= -.5f || (twoSidedGel && facing >= .5f);
}
