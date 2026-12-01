// Native Box3D and rack snapshots with the engine's box trace against linked peers.
#include <float.h>
enum { RACK_TEST_PEERS = 28 };
typedef struct {
 vec3_t origin, velocity;
 int removed;
 qboolean frozen;
} rackPeerSetup_t;

typedef struct {
 vec3_t position[RACK_TEST_PEERS], velocity[RACK_TEST_PEERS];
} rackPeerResult_t;

static int rackPeerCount, rackItemLinks[MAX_GENTITIES];
static gentity_t *rackPeers[RACK_TEST_PEERS];

static void RackPeerLink(sharedEntity_t *entity) {
 RigidLink(entity);
 for (int i = 0; i < rackPeerCount; ++i) {
  gentity_t *parent = rackPeers[i];
  if (JAR_MP_RackParent(&g_entities[entity->s.number]) == parent->s.number) {
   // Server collision links may move within a tick; clients see only the final shelf.
   assert(VectorCompare(parent->r.currentOrigin, parent->s.pos.trBase));
   ++rackItemLinks[entity->s.number];
  }
 }
}

static void RackPeerTrace(trace_t *tr, const vec3_t start, const vec3_t mins,
                          const vec3_t maxs, const vec3_t end, int pass,
                          int mask, int capsule, int flags, int lod) {
 RigidTrace(tr, start, mins, maxs, end, pass, mask, capsule, flags, lod);
 if (!mins || !(mask & CONTENTS_SOLID)) return;
 for (int i = 0; i < rackPeerCount; ++i) {
  const gentity_t *other = rackPeers[i];
  if (!other->r.linked || !(other->r.contents & mask) || other->s.number == pass) continue;
  vec3_t center, half;
  for (int axis = 0; axis < 3; ++axis) {
   half[axis] = .5f * (other->r.maxs[axis] - other->r.mins[axis]);
   center[axis] = other->r.currentOrigin[axis] + other->r.mins[axis] + half[axis];
  }
  RackTraceBox(tr, start, mins, maxs, end, center, half, other->s.number);
 }
}

static void RackVerifyShelf(const gentity_t *rack, int removed, qboolean moved) {
 RackFixturePose(rack, removed);
 for (int slot = 0; slot < JAR_MP_GUN_RACK_SLOTS; ++slot) {
  const gentity_t *stock = RackFixtureChild(rack->s.number, slot);
  if (!stock) continue;
  assert(rackItemLinks[stock->s.number] == (moved ? 1 : 0));
  assert(VectorCompare(stock->r.currentOrigin, stock->s.pos.trBase));
  for (int i = 0; i < rackPeerCount; ++i) {
   const gentity_t *other = rackPeers[i];
   if (rack == other) continue;
   float depth = FLT_MAX;
   for (int axis = 0; axis < 3; ++axis)
    depth = fminf(depth, fminf(stock->r.absmax[axis], other->r.absmax[axis]) -
                         fmaxf(stock->r.absmin[axis], other->r.absmin[axis]));
   if (depth >= .01f)
    fprintf(stderr, "Rack %d slot %d intersects frame %d by %.3f at (%.3f, %.3f, %.3f)\n",
            rack->s.number, slot, other->s.number, depth, other->r.currentOrigin[0],
            other->r.currentOrigin[1], other->r.currentOrigin[2]);
   assert(depth < .01f);
  }
 }
}

static rackPeerResult_t RackRunPeers(const rackPeerSetup_t *setup, int count, qboolean reverse, int ms) {
 assert(count <= RACK_TEST_PEERS);
 rackPeerCount = 0;
 RackFixture();
 imports.EntitiesInBox = RigidNearbyBoxes;
 for (int index = 0; index < count; ++index) {
  const int i = reverse ? count - 1 - index : index;
  gentity_t *owner = &g_entities[i % ARRAY_LEN(clients)];
  gentity_t *rack = SpawnWithController(owner, JAR_MP_GUN_RACK_ID, setup[i].origin, vec3_origin);
  assert(rack);
  const int n = rack->s.number;
  rackPeers[i] = rack;
  objects[n].frozen = setup[i].frozen;
  objects[n].noGravity = qtrue;
  VectorCopy(setup[i].velocity, objects[n].velocity);
  for (int slot = 0; slot < JAR_MP_GUN_RACK_SLOTS; ++slot)
   if (setup[i].removed & (1 << slot)) Touch_Item(RackFixtureChild(n, slot), &g_entities[1], NULL);
 }
 memset(rackItemLinks, 0, sizeof(rackItemLinks));
 rackPeerCount = count;
 imports.LinkEntity = RackPeerLink;
 imports.Trace = RackPeerTrace;
 level.previousTime = level.time;
 level.time += ms;
 JAR_MP_Frame();
 assert(JAR_RigidSteps() == (ms == 50 ? 6 : 1));
 rackPeerResult_t result = {0};
 for (int i = 0; i < count; ++i) {
  gentity_t *rack = rackPeers[i];
  const int n = rack->s.number;
  assert(rack->r.linked && VectorCompare(rack->s.pos.trBase, rack->r.currentOrigin));
  assert(VectorCompare(racks[n].origin, rack->r.currentOrigin) && VectorCompare(racks[n].angles, rack->r.currentAngles));
  vec3_t low, high;
  jarMPPose_t pose;
  assert(JAR_RigidRead(n, &pose, low, high) && Distance(pose.position, rack->r.currentOrigin) < .001f);
  for (int axis = 0; axis < 3; ++axis) {
   assert(fabsf(rack->r.absmin[axis] - rack->r.currentOrigin[axis] - rack->r.mins[axis]) < .001f);
   assert(fabsf(rack->r.absmax[axis] - rack->r.currentOrigin[axis] - rack->r.maxs[axis]) < .001f);
  }
  VectorCopy(rack->r.currentOrigin, result.position[i]);
  VectorCopy(pose.linear, result.velocity[i]);
  RackVerifyShelf(rack, setup[i].removed, !VectorCompare(setup[i].origin, rack->r.currentOrigin));
 }
 rackPeerCount = 0;
 PhysicsReset();
 return result;
}

static void RackCrowdedPeers(void) {
 // Overlapping frozen empty frames are legal Sandbox spawns. Their bodies
 // are clear of the moving body, but its outer blaster would enter every frame.
 rackPeerSetup_t setup[RACK_TEST_PEERS] = {{{300,0,100}, {480,0,0}}, {{1000,0,100}, {480,0,0}}};
 for (int i = 2; i < RACK_TEST_PEERS; ++i) {
  VectorSet(setup[i].origin, 318.5f + .01f * i, 34.75f, 125);
  setup[i].removed = 7;
  setup[i].frozen = qtrue;
 }
 const rackPeerResult_t sparse = RackRunPeers(setup, 3, qfalse, 9);
 assert(sparse.position[0][0] > 302.5f && sparse.position[0][0] < 303.5f);
 const rackPeerResult_t dense = RackRunPeers(setup, RACK_TEST_PEERS, qtrue, 9);
 assert(VectorCompare(dense.position[0], setup[0].origin) && VectorLength(dense.velocity[0]) < .001f);
 assert(dense.position[1][0] > 1003.9f);

 // Raising the crowd puts it above the pickup. Only a box combining the
 // rack's height with the pickup's sideways reach would register a neighbor.
 for (int i = 2; i < RACK_TEST_PEERS; ++i) setup[i].origin[2] = 146;
 const rackPeerResult_t high = RackRunPeers(setup, RACK_TEST_PEERS, qfalse, 9);
 assert(high.position[0][0] > 303.9f && high.position[1][0] > 1003.9f);

 // At the original height, consuming the moving rack's stock also clears it.
 for (int i = 2; i < RACK_TEST_PEERS; ++i) setup[i].origin[2] = 125;
 setup[0].removed = 7;
 const rackPeerResult_t empty = RackRunPeers(setup, RACK_TEST_PEERS, qfalse, 9);
 assert(empty.position[0][0] > 303.9f && empty.position[1][0] > 1003.9f);

 // Closely spaced empty racks can travel together with all stock elsewhere.
 for (int i = 0; i < RACK_TEST_PEERS - 1; ++i) {
  VectorSet(setup[i].origin, 300 + 15 * (i % 6), 34 * (i / 6), 100);
  VectorSet(setup[i].velocity, 480, 0, 0);
  setup[i].removed = 7;
  setup[i].frozen = qfalse;
 }
 const int distant = RACK_TEST_PEERS - 1;
 VectorSet(setup[distant].origin, 1300, 0, 100);
 setup[distant].removed = 0;
 const rackPeerResult_t convoy = RackRunPeers(setup, RACK_TEST_PEERS, qfalse, 9);
 for (int i = 0; i < distant; ++i)
  assert(fabsf(convoy.position[i][0] - setup[i].origin[0] - 4) < .01f);
}

static void RackCornerTies(void) {
 // An empty frame approaches a frozen blaster with two exact two-unit
 // face gaps. A single 120 Hz step would enter both faces by two units.
 rackPeerSetup_t setup[] = {{{300,0,100}, {0,0,0}, 0, qtrue},
                            {{317.515625f,37.015625f,125}, {-480,-480,0}, 7}};
 for (int reverse = 0; reverse <= 1; ++reverse) {
  const rackPeerResult_t stop = RackRunPeers(setup, 2, reverse, 9);
  assert(fabsf(stop.position[1][0] - 315.515625f) < .02f && fabsf(stop.position[1][1] - 35.015625f) < .02f);
  assert(fabsf(stop.velocity[1][0]) < .01f && fabsf(stop.velocity[1][1]) < .01f);
 }
 setup[0].removed = 1;
 const rackPeerResult_t clear = RackRunPeers(setup, 2, qfalse, 9);
 assert(clear.velocity[1][0] < -479 && clear.velocity[1][1] < -479);

 // A stationary unfrozen rack can receive momentum from a moving empty peer.
 setup[0].frozen = qfalse;
 setup[0].removed = 0;
 VectorSet(setup[1].origin, 300, 37, 125);
 VectorSet(setup[1].velocity, 0, -480, 0);
 const rackPeerResult_t pushed = RackRunPeers(setup, 2, qtrue, 50);
 assert(pushed.position[0][1] < -5 && pushed.velocity[0][1] < -50);
 assert(pushed.position[1][1] - pushed.position[0][1] >= 35.01f);
}

static void RackArcOrigin(const vec3_t center, const vec3_t local, const vec3_t angles, vec3_t origin) {
 matrix3_t axis;
 AnglesToAxis(angles, axis);
 VectorCopy(center, origin);
 for (int k = 0; k < 3; ++k) VectorMA(origin, -local[k], axis[k], origin);
}

static void RackPeerArc(int control) {
 RackFixture();
 const md3Frame_t *frame = (const md3Frame_t *)(rigidModel + sizeof(md3Header_t));
 const vec3_t center = {300, 0, 124};
 vec3_t local;
 for (int k = 0; k < 3; ++k) local[k] = .5f * (frame->bounds[0][k] + frame->bounds[1][k]);
 // At this yaw the outer blaster reaches its maximum Y around the rigid COM.
 const float dx = -local[0], dy = -gunRackSlots[0].right - local[1];
 const float apex = atan2f(dx, dy) * 180.f / M_PI;
 vec3_t startAngles = {0, apex - (control == 2 ? 0 : 3), 0}, endAngles = {0, startAngles[YAW] + 6, 0};
 vec3_t start, end;
 RackArcOrigin(center, local, startAngles, start);
 RackArcOrigin(center, local, endAngles, end);
 gentity_t *a = SpawnWithController(&g_entities[0], JAR_MP_GUN_RACK_ID, start, startAngles);
 assert(a);
 const gentity_t *stock = RackFixtureChild(a->s.number, 0);
 const float peak = center[1] + hypotf(dx, dy) + stock->r.maxs[1];
 // In the first run both endpoints are clear by .006 but the midpoint penetrates.
 const float face = peak + (control == 0 ? -.006f : control == 1 ? .02f : 0);
 vec3_t peerOrigin = {300, face - frame->bounds[0][1], 125};
 gentity_t *b = SpawnWithController(&g_entities[1], JAR_MP_GUN_RACK_ID, peerOrigin, vec3_origin);
 assert(b);
 objects[a->s.number].frozen = qfalse;
 objects[b->s.number].frozen = qtrue;
 for (int s = 0; s < JAR_MP_GUN_RACK_SLOTS; ++s) Touch_Item(RackFixtureChild(b->s.number, s), &g_entities[1], NULL);
 assert(PhysicsPrepare());
 if (!control) {
  matrix3_t basis;
  vec3_t point;
  AnglesToAxis(endAngles, basis); RackSlotOrigin(&gunRackSlots[0], end, basis, point);
  assert(stock->r.currentOrigin[1] + stock->r.maxs[1] < face - .005f);
  assert(point[1] + stock->r.maxs[1] < face - .005f && peak > face + .005f);
 }
 jarMPPose_t pose = PhysicsPose(a->s.number);
 VectorCopy(end, pose.position); VectorCopy(endAngles, pose.angles);
 assert(JAR_RigidCorrect(a->s.number, &pose));
 PhysicsRackFixedStep();
 vec3_t lo, hi;
 assert(!rackCorrectionFailed && JAR_RigidRead(a->s.number, &pose, lo, hi));
 const float moved = AngleSubtract(pose.angles[YAW], startAngles[YAW]);
 if (!control) assert(moved > .1f && moved < 3);
 else assert(fabsf(moved - 6) < .01f);
 PhysicsReset();
}


static void RackPeerCases(void) {
 for (int arc = 0; arc < 3; ++arc) RackPeerArc(arc);
 RackCrowdedPeers();
 RackCornerTies();
 // B travels sideways into A's outer blaster while their frames stay clear.
 // C approaches from the opposite side in the three-rack run.
 rackPeerSetup_t crossing[] = {
  {{300,0,100}, {1200,0,0}}, {{357,58,125}, {0,-480,0}}, {{357,-58,127}, {0,480,0}}
 };
 for (int count = 2; count <= 3; ++count) {
  crossing[0].removed = count == 2 ? 1 : 5;
  const rackPeerResult_t clear = RackRunPeers(crossing, count, qfalse, 50);
  if (clear.position[0][0] <= 358 || clear.position[1][1] >= 34.1f)
   fprintf(stderr, "Depleted crossing (%d racks): A.X %.3f B.Y %.3f C.Y %.3f\n",
           count, clear.position[0][0], clear.position[1][1], clear.position[2][1]);
  assert(clear.position[0][0] > 358 && clear.position[1][1] < 34.1f);
  if (count == 3) assert(clear.position[2][1] > -34.1f);
  crossing[0].removed = 0;
  const rackPeerResult_t loaded = RackRunPeers(crossing, count, qfalse, 50);
  const rackPeerResult_t reversed = RackRunPeers(crossing, count, qtrue, 50);
  assert(loaded.position[0][0] > 340 && loaded.position[1][1] < 40);
  if (count == 3) assert(loaded.position[2][1] > -40);
  assert(Distance(loaded.position[0], clear.position[0]) + Distance(loaded.position[1], clear.position[1]) > .5f);
  for (int i = 0; i < count; ++i)
   assert(Distance(loaded.position[i], reversed.position[i]) < .3f);
 }

 // Both endpoint boxes are clear in the unrestricted 120 Hz step: B's
 // lower corner enters the blaster on Y before it exits on X.
 rackPeerSetup_t corner[] = {{{300,0,100}, {960,0,0}, 1}, {{287,36,125}, {0,-360,0}}};
 const rackPeerResult_t clear = RackRunPeers(corner, 2, qfalse, 9);
 assert(clear.position[0][0] > 307.9f && clear.position[1][1] < 33.1f);
 corner[0].removed = 0;
 const rackPeerResult_t loaded = RackRunPeers(corner, 2, qfalse, 9);
 assert(Distance(clear.position[0], loaded.position[0]) + Distance(clear.position[1], loaded.position[1]) > .1f);

 // After an edge contact, both tangential and separating motion remain free.
 rackPeerSetup_t grazing[] = {{{300,0,100}, {500,0,0}}, {{312,35.015625f,125}, {500,0,0}}};
 for (int separating = 0; separating <= 1; ++separating) {
  grazing[1].velocity[1] = separating * 240.f;
  const rackPeerResult_t run = RackRunPeers(grazing, 2, qfalse, 50);
  if (run.position[0][0] <= 324.9f || run.position[1][0] <= 336.9f)
   fprintf(stderr, "Grazing (%d): A.X %.3f B.X %.3f B.Y %.3f\n", separating,
           run.position[0][0], run.position[1][0], run.position[1][1]);
  assert(run.position[0][0] > 324.9f && run.position[1][0] > 336.9f);
  assert(fabsf(run.position[1][1] - (35.015625f + separating * 12)) < .1f);
 }

 // The moving root has no pickups. A frozen rack's live blaster is the
 // only obstruction. Removing it permits the full approach.
 rackPeerSetup_t parked[] = {{{300,0,100}, {0,0,0}, 0, qtrue}, {{300,58,125}, {0,-480,0}, 7}};
 const rackPeerResult_t stop = RackRunPeers(parked, 2, qfalse, 50);
 parked[0].removed = 1;
 const rackPeerResult_t free = RackRunPeers(parked, 2, qtrue, 50);
 assert(VectorCompare(parked[0].origin, stop.position[0]) && VectorCompare(parked[0].origin, free.position[0]));
 assert(stop.position[1][1] > free.position[1][1] + .8f && stop.position[1][1] < 40);

 // Same-direction pursuit stops at a moving frame and can pass after pickup.
 rackPeerSetup_t following[] = {{{300,0,100}, {1200,0,0}}, {{340,34,125}, {240,0,0}}};
 const rackPeerResult_t caught = RackRunPeers(following, 2, qfalse, 50);
 following[0].removed = 1;
 const rackPeerResult_t passed = RackRunPeers(following, 2, qfalse, 50);
 assert(caught.position[0][0] > 326 && passed.position[0][0] > caught.position[0][0] + 10);
 puts("MP rack peers: swept crossings, entity order, corner ties, dense and sparse groups, frozen stock, pickup and final snapshots passed.");
}
