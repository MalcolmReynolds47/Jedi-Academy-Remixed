// JA:R campaign scene protocol, shared by the multiplayer engine and VMs.
// Keep the existing VM ABI and entity delta format.
#ifndef JAR_CINEMATICS_H
#define JAR_CINEMATICS_H

// CIN_system, CIN_loop, CIN_hold, CIN_silent and CIN_shader use bits 0..4.
#define CIN_JAR_SCENE 32
#define JAR_ROQ_OFFSET_SHIFT 6
#define JAR_ROQ_MAX_MS 300000

// The opening RoQ ends on a held star field. The scrolling overlay
// and its separate score continue until the end of the title sequence.
#define JAR_TITLE_MOVIE 1
#define JAR_TITLE_ASSET "jk0101_sw"
#define JAR_TITLE_DELAY_MS 9000
#define JAR_TITLE_END_MS 81000
#if ((CIN_system | CIN_loop | CIN_hold | CIN_silent | CIN_shader) & CIN_JAR_SCENE)
#error Cinematic flag collision
#endif

// A helper with this tag is a camera PVS origin, never a rendered portal.
#define JAR_SCENE_CAMERA_TAG 0x4a53434d
#define JAR_SCENE_VISUAL_TAG 0x4a53564d
#define JAR_SCENE_CAMERA_OP "__jar_camera"
#define JAR_SCENE_FILMING "jar_sceneFilming"
#define JAR_SCENE_PAUSED "jar_scenePaused"

// A timed ICARUS wait completes on the first single-player tick strictly
// past its duration. Only the cue waits for that edge. NPCs and snapshots
// continue at the server rate between cues.
static inline int JAR_SceneWaitComplete(unsigned start, unsigned now, float milliseconds)
{
	// Count boundaries on the same timeline. At 30 and 60 Hz the server
	// may cross a boundary between updates. Carry that remainder into
	// the next wait instead of adding a partial tick for each cue.
	const unsigned elapsed = now - start;
	const unsigned ticks = elapsed + start % 50u;
	return elapsed > milliseconds && ticks - ticks % 50u > milliseconds;
}
#define JAR_SCENE_PAUSE_MS "jar_scenePauseMsec"
#define JAR_SCENE_FAST "jar_sceneFastForward"
#define JAR_SCENE_VIEW 1
#define JAR_SCENE_LOCK 2
#define JAR_SCENE_NOGUNS 4
#define JAR_SCENE_NOHUD 8
#define JAR_SCENE_VIDEO_IN 16
#define JAR_SCENE_VIDEO_OUT 32
#define JAR_SCENE_MASK 63

// Interpolated NPC angles use only trBase. A negative trTime (legs)
// or trDuration (torso) supplies the animation start on the scene clock.
// Keep the low 31 bits so a restored pose can predate server time zero.
#define JAR_POSE_TIME(t) ((int)(0x80000000u | (unsigned)(t)))
#define JAR_POSE_ELAPSED(now, stamp) (((unsigned)(now) - (unsigned)(stamp)) & 0x7fffffffu)

// Pass the playback offset through the existing sound import. Only local
// cgame packs these bits after validating the server's voice cue.
#define JAR_ACTOR_VOICE 0x40000000
#define JAR_VOICE_CHANNEL(ch, ms) (JAR_ACTOR_VOICE | ((ms) << 8) | (ch))
#define JAR_VOICE_OFFSET(value) (((value) & (JAR_ACTOR_VOICE - 1)) >> 8)

#if defined(_GAME) || defined(_CGAME)
// Prediction and the authoritative simulation apply identical input masks.
// Keep serverTime and talk so a player can chat in a scene.
static inline void JAR_MaskSceneInput(usercmd_t *cmd, const playerState_t *ps, int flags, int movie)
{
	int i;
	if ((flags & (JAR_SCENE_VIEW | JAR_SCENE_LOCK)) || movie) {
		cmd->buttons &= BUTTON_TALK;
		cmd->forwardmove = cmd->rightmove = cmd->upmove = 0;
		cmd->generic_cmd = 0;
		for (i = 0; i < 3; ++i)
			cmd->angles[i] = ANGLE2SHORT(ps->viewangles[i]) - ps->delta_angles[i];
	} else if (flags & JAR_SCENE_NOGUNS) {
		cmd->buttons &= ~(BUTTON_ATTACK | BUTTON_ALT_ATTACK);
	} else {
		return;
	}
	cmd->weapon = (byte)ps->weapon;
}

// Compact visual state lives on tagged ET_INVISIBLE snapshots, without
// reusing playerState fields used for multiplayer combat or prediction.
#define JAR_SCENE_LHAND 7
#define JAR_SCENE_RHAND (7 << 3)
#define JAR_SCENE_SKIN (3 << 6)
#define JAR_SCENE_DEFAULT (1 << 6)
#define JAR_SCENE_POSSESSED (2 << 6)
#define JAR_SCENE_WINTER (3 << 6)
#define JAR_SCENE_BRIGHT (1 << 8)
#define JAR_SCENE_LEFT_ARM (1 << 9)
#define JAR_SCENE_SCEPTER 3
// The original g2radius field is only eight bits. Pack a radius index
// alongside the actor's visual flags so saves and late arrivals retain it.
// Indices are stable checkpoint values. Round custom requests up.
#define JAR_SCENE_RADIUS_SHIFT 10
#define JAR_SCENE_RADIUS (31 << JAR_SCENE_RADIUS_SHIFT)
static const unsigned short jarSceneRadii[] = {
	0, 32, 48, 64, 80, 96, 128, 192, 256, 384, 500, 512, 768,
	1000, 1024, 1200, 1500, 1700, 2000, 2048, 3000, 4000, 4096,
	6000, 8000, 8192, 10000, 16384
};

static inline int JAR_SceneRadiusFlags(float radius)
{
	unsigned int i = 0;
	while (i + 1 < sizeof(jarSceneRadii) / sizeof(jarSceneRadii[0]) && radius > jarSceneRadii[i])
		++i;
	return (int)i << JAR_SCENE_RADIUS_SHIFT;
}

static inline float JAR_SceneRadiusValue(int flags, float fallback)
{
	const unsigned int i = (flags & JAR_SCENE_RADIUS) >> JAR_SCENE_RADIUS_SHIFT;
	return i && i < sizeof(jarSceneRadii) / sizeof(jarSceneRadii[0]) ? jarSceneRadii[i] : fallback;
}

static const char *const jarSceneProp[] = {
	"", "models/map_objects/cinematics/comlink.glm", "models/items/datapad.glm",
	"models/weapons2/sith_scepter/sith_scepter_w.glm",
	"models/weapons2/sith_scepter/sith_scepter_only.glm"
};
#define JAR_SCENE_PROPS ((int)(sizeof(jarSceneProp) / sizeof(jarSceneProp[0])))

// Only these stock RoQs can be selected over the wire. The client builds
// the video path locally. Do not forward arbitrary script paths or commands.
static const char *const jarSceneMovie[] = {
	"", JAR_TITLE_ASSET, "ja01", "ja02", "ja03", "ja04", "ja05", "ja06",
	"ja07", "ja08", "ja09", "ja10", "ja11", "ja12"
};
#define JAR_SCENE_MOVIES ((int)(sizeof(jarSceneMovie) / sizeof(jarSceneMovie[0])))
#endif

#endif
