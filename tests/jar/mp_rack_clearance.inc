// A world brush or player-sized collision box outside the rack body.
static vec3_t rackObstacle;
static qboolean rackObstacleActor;

static qboolean RackTraceBox(trace_t *tr, const vec3_t start, const vec3_t mins,
                             const vec3_t maxs, const vec3_t end, const vec3_t center,
                             const vec3_t half, int entity) {
 float enter = -1, leave = 1;
 int axis = 0;
 for (int i = 0; i < 3; ++i) {
  const float low = center[i] - half[i] - maxs[i] - start[i];
  const float high = center[i] + half[i] - mins[i] - start[i];
  const float travel = end[i] - start[i];
  if (travel == 0) {
   if (low > 0 || high < 0) return qfalse;
  } else {
   const float first = (travel > 0 ? low : high) / travel;
   const float last = (travel > 0 ? high : low) / travel;
   if (first > enter) { enter = first; axis = i; }
   leave = fminf(leave, last);
  }
 }
 if (enter > leave || leave < 0 || enter >= tr->fraction) return qfalse;
 tr->startsolid = enter <= 0;
 tr->allsolid = tr->startsolid && leave >= 1;
 // BSP sweeps leave a small gap at impact so motion can reverse from contact.
 tr->fraction = enter > 0 ? fmaxf(0, enter - .125f / fabsf(end[axis] - start[axis])) : 0;
 tr->entityNum = entity;
 VectorClear(tr->plane.normal);
 tr->plane.normal[axis] = end[axis] > start[axis] ? -1 : 1;
 for (int i = 0; i < 3; ++i) tr->endpos[i] = start[i] + tr->fraction * (end[i] - start[i]);
 return qtrue;
}

static void RackObstacleTrace(trace_t *tr, const vec3_t start, const vec3_t mins,
                              const vec3_t maxs, const vec3_t end, int pass,
                              int mask, int capsule, int flags, int lod) {
 RigidTrace(tr, start, mins, maxs, end, pass, mask, capsule, flags, lod);
 if (!mins || !(mask & (rackObstacleActor ? CONTENTS_BODY : CONTENTS_SOLID))) return;
 const vec3_t actorHalf = {15, 15, 28}, brushHalf = {.125f, .125f, .125f};
 RackTraceBox(tr, start, mins, maxs, end, rackObstacle, rackObstacleActor ? actorHalf : brushHalf,
              rackObstacleActor ? 2 : ENTITYNUM_WORLD);
}

static void RackLiftClearanceCase(void) {
 RackFixture();
 imports.EntitiesInBox = RigidNearbyBoxes;
 gentity_t *owner = &g_entities[0];
 const vec3_t deckOrigin = {300, 0, 80};
 gentity_t *deck = SpawnWithController(owner, JAR_LIFT_ID, deckOrigin, vec3_origin);
 assert(deck);
 const vec3_t rackOrigin = {300, 0, deckOrigin[2] + deck->r.maxs[2] + .015625f};
 gentity_t *rack = SpawnWithController(owner, JAR_MP_GUN_RACK_ID, rackOrigin, vec3_origin);
 assert(rack);
 rack->s.groundEntityNum = deck->s.number;
 objects[rack->s.number].frozen = qfalse;
 // A ledge catches the outer gun above the deck, outside the rack frame.
 VectorSet(rackObstacle, 309, 18.5f, rackOrigin[2] + 42);
 imports.Trace = RackObstacleTrace;
 assert(!LiftTranslate(deck, 10));
 assert(deck->r.linked && rack->r.linked);
 assert(VectorCompare(deck->r.currentOrigin, deckOrigin) && VectorCompare(rack->r.currentOrigin, rackOrigin));
 RackFixturePose(rack, 0);

 Touch_Item(RackFixtureChild(rack->s.number, 0), &g_entities[1], NULL);
 assert(LiftTranslate(deck, 10));
 assert(deck->r.currentOrigin[2] == deckOrigin[2] + 10 && rack->r.currentOrigin[2] == rackOrigin[2] + 10);
 RackFixturePose(rack, 1);
 PhysicsReset();
}

static void RackRotationClearanceCase(void) {
 RackFixture();
 const vec3_t origin = {300, 0, 100}, contact = {300, -14, 100}, turn = {0, 170, 0};
 gentity_t *rack = SpawnWithController(&g_entities[0], JAR_MP_GUN_RACK_ID, origin, vec3_origin);
 assert(rack && VectorCompare(rack->r.currentOrigin, origin));
 const int n = rack->s.number;
 // The grabbed point is 14 units off center. Near 90 degrees the blaster
 // passes X=277, reaching a brush both the end poses and the body clear.
 VectorSet(rackObstacle, 267.25f, -14, 129);
 imports.Trace = RackObstacleTrace;
 entityState_t stock[JAR_MP_GUN_RACK_SLOTS];
 for (int slot = 0; slot < JAR_MP_GUN_RACK_SLOTS; ++slot) stock[slot] = RackFixtureChild(n, slot)->s;
 assert(!ToolRotate(n, turn, contact));
 assert(VectorCompare(rack->r.currentAngles, vec3_origin) && VectorCompare(rack->r.currentOrigin, origin) && rack->r.linked);
 for (int slot = 0; slot < JAR_MP_GUN_RACK_SLOTS; ++slot) {
  const gentity_t *item = RackFixtureChild(n, slot);
  assert(item && item->r.linked && !memcmp(&item->s, &stock[slot], sizeof(item->s)));
 }
 Touch_Item(RackFixtureChild(n, 0), &g_entities[1], NULL);
 assert(ToolRotate(n, turn, contact));
 RackFixturePose(rack, 1);
 assert(AngleSubtract(rack->r.currentAngles[YAW], turn[YAW]) == 0);
 PhysicsReset();
}

static void RackContextClearanceCase(void) {
 AmmoRackFixture();
 const vec3_t from = {300, 0, 100}, to = {500, 0, 100};
 gentity_t *rack = SpawnWithController(&g_entities[0], JAR_MP_AMMO_RACK_ID, from, vec3_origin);
 assert(rack);
 ControllerSelect(rack);
 const char *transform = "transform_500_0_100_0_0_0";
 // The player's box starts at X=507.75 and Z=139. Only the medpak
 // on the upper shelf sticks out far enough and reaches that height.
 rackObstacleActor = qtrue;
 VectorSet(rackObstacle, 522.75f, 6, 167);
 imports.Trace = RackObstacleTrace;
 const jarPropertyUndo_t oldUndo = players[0].propertyUndo;
 Command(0, "jar_property", transform);
 assert(VectorCompare(rack->r.currentOrigin, from) && rack->r.linked);
 assert(!memcmp(&oldUndo, &players[0].propertyUndo, sizeof(oldUndo)));
 AmmoRackFixturePose(rack, 0);
 rackObstacle[0] = 322.75f;
 Command(0, "jar_property", transform);
 assert(VectorCompare(rack->r.currentOrigin, to) && ContextUndoReady(&g_entities[0], rack->s.number));
 const jarPropertyUndo_t revert = players[0].propertyUndo;
 Command(0, "jar_property", "property_undo");
 assert(VectorCompare(rack->r.currentOrigin, to) && rack->r.linked);
 assert(!memcmp(&revert, &players[0].propertyUndo, sizeof(revert)));
 AmmoRackFixturePose(rack, 0);
 rackObstacle[2] = 200;
 Command(0, "jar_property", "property_undo");
 assert(VectorCompare(rack->r.currentOrigin, from));
 AmmoRackFixturePose(rack, 0);
 // The same obstruction is clear after the actual pickup is consumed.
 Touch_Item(RackFixtureChild(rack->s.number, 4), &g_entities[1], NULL);
 VectorSet(rackObstacle, 522.75f, 6, 167);
 Command(0, "jar_property", transform);
 assert(VectorCompare(rack->r.currentOrigin, to));
 AmmoRackFixturePose(rack, 1 << 4);
 rackObstacleActor = qfalse;
 PhysicsReset();
}

static void RackMovingClearanceCase(qboolean rigid, qboolean depleted, qboolean held) {
 RackFixture();
 rigidEnabled.integer = rigid;
 const vec3_t origin = {300, 0, 100};
 gentity_t *rack = SpawnWithController(&g_entities[0], JAR_MP_GUN_RACK_ID, origin, vec3_origin);
 assert(rack);
 const int n = rack->s.number;
 objects[n].noGravity = qtrue;
 objects[n].frozen = qfalse;
 if (depleted) Touch_Item(RackFixtureChild(n, 0), &g_entities[1], NULL);
 if (held) {
  VectorSet(clients[0].ps.origin, 0, 0, 76);
  VectorSet(physgunFixtureHit, 295, 0, 100);
  imports.Trace = PhysgunFixtureTrace;
  ActorArm(0, n);
  assert(players[0].held == n);
  clients[0].ps.origin[0] += 140;
 } else {
  VectorSet(objects[n].velocity, 1200, 0, 0);
 }
 VectorSet(rackObstacle, 348, 18.5f, 129);
 imports.Trace = RackObstacleTrace;
 for (int i = 0; i < 10; ++i) {
  ActorTick();
  assert(!!JAR_RigidActive() == !!rigid);
  if (!depleted && rack->r.currentOrigin[0] > 338.01f) {
   fprintf(stderr, "Rack crossed contact at X %.3f on tick %d (Box3D %d, held %d)\n",
           rack->r.currentOrigin[0], i, rigid, held);
   assert(rack->r.currentOrigin[0] <= 338.01f);
  }
  RackFixturePose(rack, depleted ? 1 : 0);
 }
 if (!depleted && rack->r.currentOrigin[0] < 335)
  fprintf(stderr, "Rack stopped at X %.3f before contact at 337.875 (Box3D %d, held %d)\n",
          rack->r.currentOrigin[0], rigid, held);
 if (depleted) assert(rack->r.currentOrigin[0] > 385);
 else assert(rack->r.currentOrigin[0] >= 335);
 if (held) {
  assert(players[0].held == n);
  clients[0].ps.origin[0] -= 200;
  for (int i = 0; i < 10; ++i) ActorTick();
  assert(rack->r.currentOrigin[0] < 310 && players[0].held == n);
  RackFixturePose(rack, depleted ? 1 : 0);
 }
 PhysicsReset();
}

// A broad obstacle deflects the rack itself. A second, thin obstacle
// is in the rocket's swept path during that deflection only.
static const vec3_t rackDeflectorCenters[] = {{288, -16, 408}, {286.4965f, -18.0055f, 425.4991f}};
static const vec3_t rackDeflectorHalves[] = {{2, 4, 3}, {.125f, .125f, .125f}};
static int rackDeflectorEntity[2], rackCornerHits;

static qboolean RocketWouldTouchCorner(const gentity_t *rack) {
 vec3_t right, up, center;
 AngleVectors(rack->r.currentAngles, NULL, right, up);
 VectorMA(rack->r.currentOrigin, 9, right, center);
 VectorMA(center, 25.5f, up, center);
 trace_t tr = {0};
 tr.fraction = 1;
 return RackTraceBox(&tr, center, (vec3_t){-10, -10, -2}, (vec3_t){10, 10, 12},
                     center, rackDeflectorCenters[1], rackDeflectorHalves[1], ENTITYNUM_WORLD);
}

static void RackDeflectionTrace(trace_t *tr, const vec3_t start, const vec3_t mins,
                                const vec3_t maxs, const vec3_t end, int pass,
                                int mask, int capsule, int flags, int lod) {
 RigidTrace(tr, start, mins, maxs, end, pass, mask, capsule, flags, lod);
 if (!mins || !(mask & CONTENTS_SOLID)) return;
 for (int i = 0; i < 2; ++i) {
  if (RackTraceBox(tr, start, mins, maxs, end, rackDeflectorCenters[i],
                   rackDeflectorHalves[i], rackDeflectorEntity[i]) && i == 1)
   ++rackCornerHits;
 }
}

static void RackDeflectionCase(qboolean depleted, vec3_t destination) {
 RackFixture();
 imports.EntitiesInBox = FixtureEntitiesInBox;
 const vec3_t origin = {300, 0, 400};
 gentity_t *rack = SpawnWithController(&g_entities[0], JAR_MP_GUN_RACK_ID, origin, vec3_origin);
 assert(rack);
 const int n = rack->s.number;
 objects[n].noGravity = qtrue;
 assert(!RocketWouldTouchCorner(rack));
 if (depleted) Touch_Item(RackFixtureChild(n, 2), &g_entities[1], NULL);
 Command(0, "jar_setting", "force_50000");
 AttachAim(rack, (vec3_t){7.375f, 8, 29}, (vec3_t){1, 0, 0});
 players[0].tool = 2;
 Tool(&g_entities[0], qfalse);
 assert(objects[n].thrustMounted && objects[n].thrustForce == 50000);
 for (int i = 0; i < 2; ++i) {
  gentity_t *obstacle = G_Spawn();
  rackDeflectorEntity[i] = obstacle->s.number;
  obstacle->r.contents = CONTENTS_SOLID;
  VectorNegate(rackDeflectorHalves[i], obstacle->r.mins);
  VectorCopy(rackDeflectorHalves[i], obstacle->r.maxs);
  vec3_t center;
  VectorCopy(rackDeflectorCenters[i], center);
  G_SetOrigin(obstacle, center);
  RigidLink((sharedEntity_t *)obstacle);
 }
 imports.Trace = RackDeflectionTrace;
 rackCornerHits = 0;
 level.previousTime = level.time;
 level.time += 50;
 JAR_MP_Frame();
 assert(JAR_RigidSteps() == 6);
 assert(depleted ? !rackCornerHits : rackCornerHits > 0);
 assert(Distance(origin, rack->r.currentOrigin) > 1);
 if (depleted) {
  vec3_t turn;
  JAR_AngularVelocity(vec3_origin, rack->r.currentAngles, 1, turn);
  assert(VectorLength(turn) > M_PI / 2 && !RocketWouldTouchCorner(rack));
 }
 RackFixturePose(rack, depleted ? 1 << 2 : 0);
 VectorCopy(rack->r.currentOrigin, destination);
 PhysicsReset();
}

static void RackClearanceCases(void) {
 vec3_t stocked, depleted;
 RackDeflectionCase(qtrue, depleted);
 RackDeflectionCase(qfalse, stocked);
 assert(Distance(stocked, depleted) > 1);
 RackLiftClearanceCase();
 for (int rigid = 0; rigid <= 1; ++rigid)
  for (int held = 0; held <= 1; ++held)
   RackMovingClearanceCase(rigid, qtrue, held);
 RackRotationClearanceCase();
 RackContextClearanceCase();
 for (int rigid = 0; rigid <= 1; ++rigid)
  for (int held = 0; held <= 1; ++held)
   RackMovingClearanceCase(rigid, qfalse, held);
}
