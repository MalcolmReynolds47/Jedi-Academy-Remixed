// Run the native projector against a triangle-only BSP leaf without a GL window.
#include "tr_local.h"
#include "qcommon/jar_mp_gel_mark.h"
#include "test_support.h"
#include <algorithm>
#include <cmath>
#include <type_traits>
#ifdef JAR_TEST_REND2_MARKS
#include "tr_decal_order.h"
#endif

trGlobals_t tr{};
static cvar_t triangleMarks{};
cvar_t* r_marksOnTriangleMeshes = &triangleMarks;

int main() {
	return RunTests("multiplayer gel projection onto a clipped triangle floor", [] {
		static world_t world{};
		mnode_t leaf{};
		msurface_t surface{};
		shader_t material{};
		tr.world = &world;
		world.nodes = &leaf;
		leaf.nummarksurfaces = 1;
		surface.shader = &material;
#ifdef JAR_TEST_REND2_MARKS
		srfBspSurface_t mesh{};
		srfVert_t verts[4]{};
		int markIndex = 0, viewCount = 0;
		world.marksurfaces = &markIndex;
		world.surfaces = &surface;
		world.surfacesViewCount = &viewCount;
#else
		srfTriangles_t mesh{};
		drawVert_t verts[4]{};
		msurface_t* mark = &surface;
		leaf.firstmarksurface = &mark;
#endif
		std::remove_pointer_t<decltype(mesh.indexes)> indices[] = {0,1,2,0,2,3};
		mesh.surfaceType = SF_TRIANGLES;
		mesh.verts = verts;
		mesh.numVerts = 4;
		mesh.indexes = indices;
		mesh.numIndexes = 6;
		surface.data = &mesh.surfaceType;
		const vec3_t floor[4] = {{-256,-256,0},{-256,256,0},{0,256,0},{0,-256,0}};
		for (int i = 0; i < 4; ++i) {
			VectorCopy(floor[i], verts[i].xyz);
			VectorSet(verts[i].normal, 0, 0, 1);
		}
		const vec3_t corners[4] = {{-96,96,0},{96,96,0},{96,-96,0},{-96,-96,0}};
		const vec3_t projection = {0,0,-2};
		vec3_t points[JAR_MP_GEL_MARK_POINTS]{};
		markFragment_t pieces[128]{};
		auto project = [&](int capacity) {
			return R_MarkFragments(4, corners, projection, capacity, points[0], 128, pieces);
		};
		CHECK(project(JAR_MP_GEL_MARK_POINTS) == 0);
		const int count = project(JAR_MP_GEL_MARK_REQUEST);
		CHECK(count == 2);
		float area = 0;
		for (int f = 0; f < count; ++f) {
			float twiceArea = 0;
			const auto& piece = pieces[f];
			CHECK(piece.numPoints >= 3 && piece.firstPoint + piece.numPoints <= JAR_MP_GEL_MARK_POINTS);
			for (int i = 0; i < piece.numPoints; ++i) {
				const float* a = points[piece.firstPoint + i];
				const float* b = points[piece.firstPoint + (i + 1) % piece.numPoints];
				CHECK(a[0] >= -96.01f && a[0] <= .01f && std::fabs(a[1]) <= 96.01f && a[2] == 0);
				twiceArea += a[0]*b[1] - b[0]*a[1];
			}
			area += .5f * std::fabs(twiceArea);
		}
		CHECK(std::fabs(area - 96*192) < 1);
		triangleMarks.integer = 1;
		CHECK(project(JAR_MP_GEL_MARK_POINTS) == count);
		CHECK(project(-7) == 0);
		for (int flag : {SURF_NOIMPACT, SURF_NOMARKS}) {
			material.surfaceFlags = flag;
			CHECK(project(JAR_MP_GEL_MARK_REQUEST) == 0);
		}
		material.surfaceFlags = 0;
		material.contentFlags = CONTENTS_FOG;
		CHECK(project(JAR_MP_GEL_MARK_REQUEST) == 0);
#ifdef JAR_TEST_REND2_MARKS
		// Simulate many tessellation batches with the same translucent decal
		// key interleaved with other shader layers, as in the backend pass.
		uint32_t keys[96], order[96];
		for (uint32_t i = 0; i < 96; ++i) {
			order[i] = i;
			keys[i] = (uint32_t(i % 3 ? SS_DECAL : SS_OPAQUE) << 28) | 17u;
		}
		std::sort(order, order + 96, [&](uint32_t a, uint32_t b) {
			return RB_DrawItemBefore(keys, a, b);
		});
		for (int i = 1; i < 96; ++i) {
			CHECK(keys[order[i-1]] <= keys[order[i]]);
			if ((keys[order[i-1]] >> 28) == SS_DECAL)
				CHECK(order[i-1] < order[i]);
		}
#endif
	});
}
