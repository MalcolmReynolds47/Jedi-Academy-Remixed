// A linked aperture uses the player's projection. Its color target is independent
// of the persistent square camera feeds and is allocated only on authored-sky maps.
namespace {
struct {
	image_t* color;
	GLuint framebuffer, depthStencil;
	int width, height;
} linkedPortalTarget;
}

void R_ShutdownLinkedPortalTarget() {
	if (linkedPortalTarget.framebuffer)
		deleteMonitorFramebuffers(1, &linkedPortalTarget.framebuffer);
	if (linkedPortalTarget.depthStencil)
		deleteMonitorRenderbuffers(1, &linkedPortalTarget.depthStencil);
	linkedPortalTarget = {}; // The renderer image cache owns the color texture.
}

bool R_LinkedPortalTargetReady() {
	auto& target = linkedPortalTarget;
	const int width = glConfig.vidWidth, height = glConfig.vidHeight;
	if (target.width == width && target.height == height)
		return target.framebuffer != 0;
	R_ShutdownLinkedPortalTarget();
	target.width = width;
	target.height = height;
	if (!bindMonitorFramebuffer || !deleteMonitorFramebuffers || !deleteMonitorRenderbuffers ||
		width <= 0 || height <= 0 || width > glConfig.maxTextureSize || height > glConfig.maxTextureSize)
		return false;

	const auto genFbo = reinterpret_cast<PFNGLGENFRAMEBUFFERSPROC>(ri.GL_GetProcAddress("glGenFramebuffers"));
	const auto genDepth = reinterpret_cast<PFNGLGENRENDERBUFFERSPROC>(ri.GL_GetProcAddress("glGenRenderbuffers"));
	const auto bindDepth = reinterpret_cast<PFNGLBINDRENDERBUFFERPROC>(ri.GL_GetProcAddress("glBindRenderbuffer"));
	const auto depthStorage = reinterpret_cast<PFNGLRENDERBUFFERSTORAGEPROC>(ri.GL_GetProcAddress("glRenderbufferStorage"));
	const auto attachDepth = reinterpret_cast<PFNGLFRAMEBUFFERRENDERBUFFERPROC>(ri.GL_GetProcAddress("glFramebufferRenderbuffer"));
	const auto attachColor = reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DPROC>(ri.GL_GetProcAddress("glFramebufferTexture2D"));
	const auto checkFbo = reinterpret_cast<PFNGLCHECKFRAMEBUFFERSTATUSPROC>(ri.GL_GetProcAddress("glCheckFramebufferStatus"));
	if (!genFbo || !genDepth || !bindDepth || !depthStorage || !attachDepth || !attachColor || !checkFbo)
		return false;
	static const byte pixel[4] = {};
	target.color = R_CreateImage("*jarLinkedPortal", pixel, 1, 1, GL_RGBA, qfalse, qfalse, qfalse, GL_CLAMP_TO_EDGE);
	GL_SelectTexture(0);
	qglBindTexture(GL_TEXTURE_2D, target.color->texnum);
	qglTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	qglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	qglTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	qglBindTexture(GL_TEXTURE_2D, glState.currenttextures[0]);
	genFbo(1, &target.framebuffer);
	genDepth(1, &target.depthStencil);
	bindMonitorFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
	bindDepth(GL_RENDERBUFFER, target.depthStencil);
	depthStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
	attachColor(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target.color->texnum, 0);
	attachDepth(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, target.depthStencil);
	const bool complete = target.framebuffer && target.depthStencil &&
		checkFbo(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	bindDepth(GL_RENDERBUFFER, 0);
	bindMonitorFramebuffer(GL_FRAMEBUFFER, 0);
	if (!complete) {
		deleteMonitorFramebuffers(1, &target.framebuffer);
		deleteMonitorRenderbuffers(1, &target.depthStencil);
		target.framebuffer = target.depthStencil = 0;
	}
	return complete;
}

static void RB_DrawLinkedPortal(const drawSurfsCommand_t& command) {
	bindMonitorFramebuffer(GL_FRAMEBUFFER, linkedPortalTarget.framebuffer);
	RB_RenderDrawSurfList(command.drawSurfs, command.numDrawSurfs);
	bindMonitorFramebuffer(GL_FRAMEBUFFER, 0);
	const auto& view = command.viewParms;
	if (view.linkedPass != linkedPortalPass::World) return;

	// Write only the aperture's color. The normal panel material subsequently
	// writes its depth so nearer main-world objects can occlude it.
	GL_SelectTexture(0);
	qglPushAttrib(GL_ENABLE_BIT | GL_TEXTURE_BIT | GL_DEPTH_BUFFER_BIT | GL_COLOR_BUFFER_BIT);
	qglDisable(GL_CLIP_PLANE0);
	qglDisable(GL_CULL_FACE);
	qglDisable(GL_DEPTH_TEST);
	qglDisable(GL_STENCIL_TEST);
	qglDisable(GL_BLEND);
	qglDisable(GL_ALPHA_TEST);
	qglDisable(GL_FOG);
	qglEnable(GL_TEXTURE_2D);
	qglTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
	qglBindTexture(GL_TEXTURE_2D, linkedPortalTarget.color->texnum);
	qglMatrixMode(GL_PROJECTION);
	qglPushMatrix();
	qglLoadIdentity();
	qglMatrixMode(GL_MODELVIEW);
	qglPushMatrix();
	qglLoadIdentity();
	qglBegin(GL_QUADS);
	for (const auto& clip : view.linkedPanelClip) {
		const float w = clip[3];
		const float s = (w * view.viewportX + (w + clip[0]) * 0.5f * view.viewportWidth) / linkedPortalTarget.width;
		const float t = (w * view.viewportY + (w + clip[1]) * 0.5f * view.viewportHeight) / linkedPortalTarget.height;
		qglTexCoord4f(s, t, 0, w);
		qglVertex4fv(clip);
	}
	qglEnd();
	qglPopMatrix();
	qglMatrixMode(GL_PROJECTION);
	qglPopMatrix();
	qglMatrixMode(GL_MODELVIEW);
	qglPopAttrib();
}
