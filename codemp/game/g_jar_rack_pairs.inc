// Stock triggers keep their world-axis touch boxes as the rack turns. These
// sweeps use the same native boxes for both racks on the same 120 Hz clock.
#include <float.h>
#include "box3d/collision.h"

enum { RACK_NEIGHBORS = 24, RACK_CONTACT_PASSES = 8 };
typedef struct { vec3_t lo, hi; } rackBox_t;
typedef struct { rackBox_t root, slots[JAR_MP_AMMO_RACK_SLOTS]; } rackBoxes_t;
typedef struct {
 int number;
 unsigned epoch;
 vec3_t origin, angles;
 jarMPPose_t goal;
 qboolean live, moving, solid, hide, crowded, corrected, rollback, restCached;
 int count, group, neighbors[RACK_NEIGHBORS], neighborsCount;
 const jarRackSlot_t *shelves[JAR_MP_AMMO_RACK_SLOTS];
 const gentity_t *items[JAR_MP_AMMO_RACK_SLOTS];
 vec3_t half, localCenter, center, travel, spin, axis;
 matrix3_t basis;
 float radians, radius, limit, next;
 b3AABB swept[2]; // native frame, union of live pickup boxes
} jarMovingRack_t;

// PhysicsPrepare enrolls bodies that passed the rigid world's admission cap.
static jarMovingRack_t movingRacks[JAR_MP_PROP_LIMIT];
static int movingRackCount;
static qboolean movingStock, rackCorrectionFailed;
// Box3D filters categories at the leaves. Separate trees let an empty frame
// query just populated shelves, even in a crowd of other empty frames.
static b3DynamicTree rackTrees[2];
static int rackProxies[2][JAR_MP_PROP_LIMIT], rackIndexSize;
static b3AABB rackProxyBoxes[2][JAR_MP_PROP_LIMIT];

static void RackPairTreeReset(void) {
 for (int shape = 0; shape < 2; ++shape)
  if (rackTrees[shape].nodes) b3DynamicTree_Destroy(&rackTrees[shape]);
 memset(rackTrees, 0, sizeof(rackTrees));
 memset(rackProxies, 0, sizeof(rackProxies));
 rackIndexSize = 0;
}

static void RackPairProxy(int i, int shape, const b3AABB *box) {
 b3DynamicTree *tree = &rackTrees[shape];
 int *proxy = &rackProxies[shape][i]; // zero means no shape
 if (!box) {
  if (*proxy) { b3DynamicTree_DestroyProxy(tree, *proxy - 1); *proxy = 0; }
  return;
 }
 if (!*proxy) {
  if (!tree->nodes) *tree = b3DynamicTree_Create(movingRackCount);
  *proxy = 1 + b3DynamicTree_CreateProxy(tree, *box, 1, i);
 } else if (memcmp(box, &rackProxyBoxes[shape][i], sizeof(*box))) {
  b3DynamicTree_MoveProxy(tree, *proxy - 1, *box);
 }
 rackProxyBoxes[shape][i] = *box;
}

static void RackPairPose(const jarMovingRack_t *r, float t, vec3_t origin, vec3_t angles, matrix3_t basis) {
 if (t <= 0 || !r->moving) {
  VectorCopy(r->origin, origin); VectorCopy(r->angles, angles);
  memcpy(basis, r->basis, sizeof(matrix3_t));
 } else if (t >= 1) {
  VectorCopy(r->goal.position, origin); VectorCopy(r->goal.angles, angles);
  AnglesToAxis(angles, basis);
 } else if (r->radians == 0) {
  VectorMA(r->origin, t, r->travel, origin); VectorCopy(r->angles, angles);
  memcpy(basis, r->basis, sizeof(matrix3_t));
 } else {
  JAR_AdvanceAngles(r->angles, r->spin, t, angles);
  AnglesToAxis(angles, basis);
  VectorMA(r->center, t, r->travel, origin);
  for (int a = 0; a < 3; ++a) VectorMA(origin, -r->localCenter[a], basis[a], origin);
 }
}

static void RackPairBoxes(const jarMovingRack_t *r, float t, rackBoxes_t *boxes) {
 matrix3_t basis;
 vec3_t origin, angles;
 RackPairPose(r, t, origin, angles, basis);
 for (int a = 0; a < 3; ++a) {
  float half = 0;
  for (int k = 0; k < 3; ++k) half += fabsf(basis[k][a]) * r->half[k];
  const float center = r->center[a] + t * r->travel[a];
  boxes->root.lo[a] = center - half; boxes->root.hi[a] = center + half;
 }
 for (int i = 0; i < r->count; ++i) {
  vec3_t point;
  RackSlotOrigin(r->shelves[i], origin, basis, point);
  VectorAdd(point, r->items[i]->r.mins, boxes->slots[i].lo);
  VectorAdd(point, r->items[i]->r.maxs, boxes->slots[i].hi);
 }
}

static b3AABB RackPairSweepBox(const rackBox_t *start, const rackBox_t *end, const vec3_t pad) {
 vec3_t lo, hi;
 for (int a = 0; a < 3; ++a) {
  lo[a] = fminf(start->lo[a], end->lo[a]) - pad[a];
  hi[a] = fmaxf(start->hi[a], end->hi[a]) + pad[a];
 }
 return (b3AABB){{lo[0],lo[1],lo[2]}, {hi[0],hi[1],hi[2]}};
}

static void RackPairPrepare(jarMovingRack_t *r) {
 const jarRack_t *rack = &racks[r->number];
 vec3_t lo, hi, end;
 matrix3_t finalBasis;
 PhysicsLocalBounds(r->number, lo, hi);
 AnglesToAxis(r->angles, r->basis); AnglesToAxis(r->goal.angles, finalBasis);
 VectorCopy(r->origin, r->center); VectorCopy(r->goal.position, end);
 for (int a = 0; a < 3; ++a) {
  r->localCenter[a] = .5f * (lo[a] + hi[a]);
  r->half[a] = fmaxf(.25f, .5f * (hi[a] - lo[a]));
  VectorMA(r->center, r->localCenter[a], r->basis[a], r->center);
  VectorMA(end, r->localCenter[a], finalBasis[a], end);
 }
 VectorSubtract(end, r->center, r->travel);
 VectorClear(r->spin);
 if (r->moving && !VectorCompare(r->angles, r->goal.angles))
  JAR_AngularVelocity(r->angles, r->goal.angles, 1, r->spin);
 VectorCopy(r->spin, r->axis); r->radians = VectorNormalize(r->axis);
 r->radius = VectorLength(r->half); r->count = 0;
 const gentity_t *root = &g_entities[r->number];
 r->solid = root->r.linked && (root->r.contents & MASK_PLAYERSOLID);
 const jarRackSlot_t *slots = rack->kind == JAR_AMMO_RACK_CONTROLLER ? ammoRackSlots : gunRackSlots;
 for (int s = 0; s < JAR_MP_RackSlotCount(rack->kind); ++s) {
  const int child = rack->item[s] - 1;
  if (child < MAX_CLIENTS || child >= ENTITYNUM_WORLD || JAR_MP_RackParent(&g_entities[child]) != r->number) continue;
  const vec3_t local = {0, -slots[s].right, slots[s].up};
  r->radius = fmaxf(r->radius, Distance(r->localCenter, local));
  r->shelves[r->count] = &slots[s]; r->items[r->count++] = &g_entities[child];
 }
 rackBoxes_t start, finish;
 RackPairBoxes(r, 0, &start); RackPairBoxes(r, 1, &finish);
 vec3_t pad;
 JAR_RotationPadding(r->axis, r->radians, r->radius, pad);
 r->swept[0] = RackPairSweepBox(&start.root, &finish.root, pad);
 r->swept[1] = r->swept[0];
 for (int s = 0; s < r->count; ++s) {
  const b3AABB box = RackPairSweepBox(&start.slots[s], &finish.slots[s], pad);
  r->swept[1] = s ? b3AABB_Union(r->swept[1], box) : box;
 }
}

static bool RackPairNeighbor(int proxy, uint64_t candidate, void *context) {
 jarMovingRack_t *a = context, *b = &movingRacks[candidate];
 if (a == b) return true;
 for (int k = 0; k < a->neighborsCount; ++k) if (a->neighbors[k] == candidate) return true;
 if (a->neighborsCount == RACK_NEIGHBORS) { a->crowded = qtrue; return false; }
 a->neighbors[a->neighborsCount++] = (int)candidate;
 a->hide = b->hide = qtrue;
 return true;
}

static void RackPairCandidates(void) {
 while (rackIndexSize > movingRackCount) {
  --rackIndexSize;
  RackPairProxy(rackIndexSize, 0, NULL); RackPairProxy(rackIndexSize, 1, NULL);
 }
 rackIndexSize = movingRackCount;
 for (int i = 0; i < movingRackCount; ++i) {
  jarMovingRack_t *r = &movingRacks[i];
  r->group = i; r->neighborsCount = 0; r->crowded = r->corrected = r->hide = r->rollback = qfalse;
  r->limit = r->moving ? 1 : 0;
  if (r->live) {
   if (r->moving || !r->restCached) RackPairPrepare(r);
   r->restCached = !r->moving;
  }
  RackPairProxy(i, 0, r->live && r->solid ? &r->swept[0] : NULL);
  RackPairProxy(i, 1, r->live && r->count ? &r->swept[1] : NULL);
 }
 // MoveProxy does not rotate the tree during reinsertion. Rebalance a
 // degraded tree before querying it; normal updates keep its existing nodes.
 for (int shape = 0; shape < 2; ++shape) {
  b3DynamicTree *tree = &rackTrees[shape];
  if (tree->nodes && b3DynamicTree_GetHeight(tree) > 48) b3DynamicTree_Rebuild(tree, true);
 }
 for (int i = 0; i < movingRackCount; ++i) {
  jarMovingRack_t *r = &movingRacks[i];
  if (!r->moving) continue;
  if (r->count) b3DynamicTree_Query(&rackTrees[0], r->swept[1], 1, false, RackPairNeighbor, r);
  if (r->solid && !r->crowded) b3DynamicTree_Query(&rackTrees[1], r->swept[0], 1, false, RackPairNeighbor, r);
 }
}

typedef struct { float time; unsigned faces; qboolean paddedStart; } rackHit_t;

// Each face gap is linear over this interval. Positive overlap requires all
// six gaps to be positive at the same time. This also catches a full crossing.
static void RackPairSlab(const rackBox_t *sa, const rackBox_t *ea,
                         const rackBox_t *sb, const rackBox_t *eb, const vec3_t pad,
                         float start, float end, int reverse, rackHit_t *hit) {
 float enter = 0, leave = 1, depth = FLT_MAX, closing = 0, depthChange = 0;
 float nativeDepth = FLT_MAX;
 unsigned faces = 0, depthFaces = 0;
 for (int k = 0; k < 6; ++k) {
  const int a = k / 2;
  const unsigned face = 1u << (k ^ reverse);
  const float gap = (k & 1 ? sb->hi[a] - sa->lo[a] : sa->hi[a] - sb->lo[a]) + pad[a];
  const float last = (k & 1 ? eb->hi[a] - ea->lo[a] : ea->hi[a] - eb->lo[a]) + pad[a];
  const float change = last - gap;
  nativeDepth = fminf(nativeDepth, gap - pad[a]);
  if (gap <= 0 && last <= 0) return;
  if (gap < depth) { depth = gap; depthFaces = face; depthChange = change; }
  else if (gap == depth) { depthFaces |= face; depthChange = fminf(depthChange, change); }
  if (change > 0 && gap <= 0) {
   const float t = -gap / change;
   if (t > enter) { enter = t; faces = face; closing = change; }
   else if (t == enter) { faces |= face; closing = fmaxf(closing, change); }
  } else if (change < 0 && last <= 0) leave = fminf(leave, -gap / change);
 }
 if (enter >= leave) return;
 const qboolean paddedStart = !faces && nativeDepth <= 0;
 if (!faces) {
  // Only an actual overlap may slide out. A chord's angular padding can
  // overlap at the start while the real pickup first hits partway through.
  if (!paddedStart && depthChange <= .00001f) return;
  faces = depthFaces; closing = paddedStart ? 1 : depthChange;
 }
 // Leave a small geometric skin so a stopped pair can slide next step.
 const float t = start + (end - start) * fmaxf(0, enter - .002f / closing);
 if (t < hit->time - .000001f) { hit->faces = 0; hit->paddedStart = qfalse; }
 if (t <= hit->time + .000001f) {
  hit->time = fminf(t, hit->time);
  hit->faces |= faces;
  if (paddedStart) hit->paddedStart = qtrue;
 }
}

static rackHit_t RackPairSegment(const jarMovingRack_t *a, const jarMovingRack_t *b, float start, float end,
                                 const rackBoxes_t *a0, const rackBoxes_t *a1,
                                 const rackBoxes_t *b0, const rackBoxes_t *b1, int depth) {
 rackHit_t hit = {1};
 vec3_t padA, padB, pad;
 JAR_RotationPadding(a->axis, start < a->limit ? a->radians * (end - start) : 0, a->radius, padA);
 JAR_RotationPadding(b->axis, start < b->limit ? b->radians * (end - start) : 0, b->radius, padB);
 VectorAdd(padA, padB, pad);
 // At native coordinate precision the chord suffices. Cap refinement in
 // case an exactly grazing pair follows a face for the whole interval.
 if (depth >= 6 || fmaxf(pad[0], fmaxf(pad[1], pad[2])) <= .0001f) VectorClear(pad);
 for (int i = 0; b->solid && i < a->count; ++i)
  RackPairSlab(&a0->slots[i], &a1->slots[i], &b0->root, &b1->root, pad, start, end, 0, &hit);
 for (int i = 0; a->solid && i < b->count; ++i)
  RackPairSlab(&b0->slots[i], &b1->slots[i], &a0->root, &a1->root, pad, start, end, 1, &hit);
 if (hit.paddedStart && depth < 6) {
  const float mid = (start + end) * .5f;
  rackBoxes_t am, bm;
  RackPairBoxes(a, fminf(mid, a->limit), &am); RackPairBoxes(b, fminf(mid, b->limit), &bm);
  hit = RackPairSegment(a, b, start, mid, a0, &am, b0, &bm, depth + 1);
  if (hit.time >= 1) hit = RackPairSegment(a, b, mid, end, &am, a1, &bm, b1, depth + 1);
 }
 return hit;
}

static rackHit_t RackPairImpact(const jarMovingRack_t *a, const jarMovingRack_t *b) {
 rackHit_t hit = {1};
 const int slices = JAR_RotationSlices(fmaxf(a->radians, b->radians));
 const float finish = fmaxf(a->limit, b->limit);
 float start = 0;
 rackBoxes_t a0, b0, a1, b1;
 RackPairBoxes(a, 0, &a0); RackPairBoxes(b, 0, &b0);
 for (int s = 1; s <= slices && start < finish; ++s) {
  const float boundary = fminf(finish, (float)s / slices);
  while (start < boundary) {
   float end = boundary;
   if (a->limit > start) end = fminf(end, a->limit);
   if (b->limit > start) end = fminf(end, b->limit);
   RackPairBoxes(a, fminf(end, a->limit), &a1);
   RackPairBoxes(b, fminf(end, b->limit), &b1);
   hit = RackPairSegment(a, b, start, end, &a0, &a1, &b0, &b1, 0);
   if (hit.time < 1) return hit;
   a0 = a1; b0 = b1; start = end;
  }
 }
 return hit;
}

// Keep processing order out of each contact pass. Time limits only shorten;
// shortening a trajectory creates a stationary tail that must be swept again.
typedef struct { vec3_t plus, minus; } rackImpulse_t;
static rackImpulse_t rackImpulses[JAR_MP_PROP_LIMIT];
static int RackPairGroup(int i) {
 while (i != movingRacks[i].group) {
  movingRacks[i].group = movingRacks[movingRacks[i].group].group;
  i = movingRacks[i].group;
 }
 return i;
}

static void RackPairImpulse(int i, int axis, float impulse) {
 rackImpulse_t *v = &rackImpulses[i];
 v->plus[axis] = fmaxf(v->plus[axis], impulse);
 v->minus[axis] = fminf(v->minus[axis], impulse);
}

static void RackPairContact(int i, int j) {
 jarMovingRack_t *a = &movingRacks[i], *b = &movingRacks[j];
 const rackHit_t hit = RackPairImpact(a, b);
 if (hit.time >= fmaxf(a->limit, b->limit)) return;
 a->next = fminf(a->next, hit.time); b->next = fminf(b->next, hit.time);
 const float wa = objects[a->number].frozen || a->crowded ? 0 : 1 / fmaxf(.1f, objects[a->number].mass);
 const float wb = objects[b->number].frozen || b->crowded ? 0 : 1 / fmaxf(.1f, objects[b->number].mass);
 if (wa + wb <= 0) return;
 for (int face = 0; face < 6; ++face) if (hit.faces & (1u << face)) {
  const int k = face / 2, sign = face & 1 ? 1 : -1;
  const float speed = a->goal.linear[k] - b->goal.linear[k];
  if (speed * sign >= 0) continue;
  const float impulse = -speed / (wa + wb);
  RackPairImpulse(i, k, impulse * wa); RackPairImpulse(j, k, -impulse * wb);
 }
}

static jarMPRigidPoseUpdate_t rackUpdates[JAR_MP_PROP_LIMIT];
static void RackPairResolve(void) {
 for (int i = 0; i < movingRackCount; ++i) {
  jarMovingRack_t *r = &movingRacks[i];
  if (r->crowded) {
   // Both overloaded movers are held; any other moving peer still tests us.
   r->corrected = qtrue; r->limit = 0;
   VectorClear(r->goal.linear); VectorClear(r->goal.angular);
  }
 }
 for (int pass = 0; pass < RACK_CONTACT_PASSES; ++pass) {
  for (int i = 0; i < movingRackCount; ++i) movingRacks[i].next = movingRacks[i].limit;
  memset(rackImpulses, 0, movingRackCount * sizeof(*rackImpulses));
  for (int i = 0; i < movingRackCount; ++i) {
   jarMovingRack_t *a = &movingRacks[i];
   if (a->crowded) continue;
   for (int k = 0; k < a->neighborsCount; ++k) {
    const int j = a->neighbors[k];
    jarMovingRack_t *b = &movingRacks[j];
    if (j < i && b->moving && !b->crowded) continue;
    if (!pass) movingRacks[RackPairGroup(i)].group = RackPairGroup(j);
    if (a->limit || b->limit) RackPairContact(i, j);
   }
  }
  qboolean changed = qfalse;
  for (int i = 0; i < movingRackCount; ++i) {
   jarMovingRack_t *r = &movingRacks[i];
   if (r->next < r->limit) { changed = r->corrected = qtrue; VectorClear(r->goal.angular); }
   for (int k = 0; k < 3; ++k) {
    const float v = rackImpulses[i].plus[k] + rackImpulses[i].minus[k];
    if (v) { r->goal.linear[k] += v; r->corrected = qtrue; }
   }
   if (pass + 1 == RACK_CONTACT_PASSES && r->next < r->limit)
    movingRacks[RackPairGroup(i)].rollback = qtrue;
   r->limit = r->next;
  }
  if (!changed) break;
  if (pass + 1 == RACK_CONTACT_PASSES) {
   for (int i = 0; i < movingRackCount; ++i) {
    jarMovingRack_t *r = &movingRacks[i];
    if (r->moving && movingRacks[RackPairGroup(i)].rollback) {
     r->limit = 0; r->corrected = qtrue; VectorClear(r->goal.linear); VectorClear(r->goal.angular);
    }
   }
  }
 }
 int count = 0;
 for (int i = 0; i < movingRackCount; ++i) {
  jarMovingRack_t *r = &movingRacks[i];
  if (!r->live) continue;
  if (r->corrected && !objects[r->number].frozen) {
   matrix3_t basis;
   vec3_t origin, angles;
   RackPairPose(r, r->limit, origin, angles, basis);
   VectorCopy(origin, r->goal.position); VectorCopy(angles, r->goal.angles);
   rackUpdates[count++] = (jarMPRigidPoseUpdate_t){r->number, r->goal, 0};
  }
  VectorCopy(r->goal.position, r->origin); VectorCopy(r->goal.angles, r->angles);
 }
 if (count && !JAR_RigidCorrectPoses(rackUpdates, count)) rackCorrectionFailed = qtrue;
}
