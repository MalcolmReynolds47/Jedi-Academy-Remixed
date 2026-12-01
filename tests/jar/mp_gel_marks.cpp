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

// A converted brick wall faces +X in the BSP and is visible from either side.
// The player's trace approaches it from -X, against the reverse of the render normal.
static void CheckTwoSidedWall(msurface_t& surface, shader_t& material) {
	const vec3_t vertices[4] = {{384,-64,-64},{384,64,-64},{384,64,64},{384,-64,64}};
	const int indices[] = {0,1,2,0,2,3};
#ifdef JAR_TEST_REND2_MARKS
	srfBspSurface_t face{};
	srfVert_t verts[4]{};
	std::remove_pointer_t<decltype(face.indexes)> elements[6]{};
	std::copy(indices, indices + 6, elements);
	face.verts = verts;
	face.indexes = elements;
	face.numVerts = 4;
	face.numIndexes = 6;
	for (int i = 0; i < 4; ++i) VectorCopy(vertices[i], verts[i].xyz);
	cplane_t& plane = surface.cullinfo.plane;
#else
	struct {
		srfSurfaceFace_t face;
		float morePoints[3][VERTEXSIZE];
		int elements[6];
	} storage{};
	auto& face = storage.face;
	face.numPoints = 4;
	face.numIndices = 6;
	face.ofsIndices = (int)((byte*)storage.elements - (byte*)&face);
	std::copy(indices, indices + 6, storage.elements);
	VectorCopy(vertices[0], face.points[0]);
	for (int i = 1; i < 4; ++i) VectorCopy(vertices[i], storage.morePoints[i-1]);
	cplane_t& plane = face.plane;
#endif
	face.surfaceType = SF_FACE;
	surface.data = &face.surfaceType;
	VectorSet(plane.normal, 1, 0, 0);
	plane.dist = 384;
	plane.type = PlaneTypeForNormal(plane.normal);
	SetPlaneSignbits(&plane);
#ifdef JAR_TEST_REND2_MARKS
	face.cullPlane = plane;
#endif
	const vec3_t corners[4] = {{384,-32,-32},{384,32,-32},{384,32,32},{384,-32,32}};
	const vec3_t projection = {2,0,0};
	vec3_t points[JAR_MP_GEL_MARK_POINTS]{};
	markFragment_t fragments[4]{};
	auto project = [&](int request) {
		return R_MarkFragments(4, corners, projection, request, points[0], 4, fragments);
	};
	material.contentFlags = 0;
	material.surfaceFlags = 0;
	material.cullType = CT_FRONT_SIDED;
	CHECK(project(JAR_MP_GEL_MARK_REQUEST) == 0);
	material.cullType = CT_TWO_SIDED;
	CHECK(project(JAR_MP_GEL_MARK_POINTS) == 0);
	CHECK(project(JAR_MP_GEL_MARK_REQUEST) == 2);
	for (const auto& fragment : fragments) {
		for (int j = 0; j < fragment.numPoints; ++j) {
			const float* p = points[fragment.firstPoint + j];
			CHECK(p[0] == 384 && std::fabs(p[1]) <= 32.01f && std::fabs(p[2]) <= 32.01f);
		}
	}
	for (int flag : {SURF_NOMARKS, SURF_NOIMPACT}) {
		material.surfaceFlags = flag;
		CHECK(project(JAR_MP_GEL_MARK_REQUEST) == 0);
	}
}

int main() {
	return RunTests("multiplayer gel projection onto clipped floors and two-sided walls", [] {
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
		CheckTwoSidedWall(surface, material);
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
