// Transform the player's view through the native portal pass. Both renderers
// consume this pose and keep geometry on the facing side of the exit plane.
static void R_ClippedPortalView(const orientation_t& surface, const orientation_t& camera,
                                const viewParms_t& player, viewParms_t& portal) {
	const auto transformVector = [&](const float* in, float* out) {
		VectorClear(out);
		for (int i = 0; i < 3; ++i) {
			const float component = DotProduct(in, surface.axis[i]);
			VectorMA(out, component, camera.axis[i], out);
		}
	};
	vec3_t offset;
	VectorSubtract(player.ori.origin, surface.origin, offset);
	transformVector(offset, portal.ori.origin);
	VectorAdd(portal.ori.origin, camera.origin, portal.ori.origin);
	for (int i = 0; i < 3; ++i)
		transformVector(player.ori.axis[i], portal.ori.axis[i]);

	VectorSubtract(vec3_origin, camera.axis[0], portal.portalPlane.normal);
	portal.portalPlane.dist = DotProduct(camera.origin, portal.portalPlane.normal);
}
