// On-demand walkable space for maps without complete authored NPC routes.
// Keep the authored navigator intact. Only stationary BSP data goes to disk.
// GPL-2.0-only.
#include "g_local.h"
#include "g_jar_navigation.h"
#include "g_jar_campaign.h"

extern qboolean G_EntIsUnlockedDoor(int entityNum);

enum {
    NAV_GRID = 64, NAV_COUNT = 49152, NAV_BACKGROUND = 24576,
    NAV_BUCKETS = 16384, NAV_MOTIONS = 256, NAV_ROUTE = 128, NAV_AGENTS = 512,
    NAV_MASK = MASK_NPCSOLID & ~CONTENTS_BODY,
    NAV_WALK = 0, NAV_JUMP = 1, NAV_RIDE = 2
};
static const int offsets[8][2] = {{1,0},{0,1},{-1,0},{0,-1},{1,1},{-1,1},{-1,-1},{1,-1}};
static const vec3_t feet = {-15,-15,0}, head = {15,15,63}, stride = {-15,-15,STEPSIZE};
static const vec3_t sole = {15,15,2};

typedef struct {
    vec3_t p; // bottom of the hull
    unsigned short link[8]; // 0 means no edge
    byte jump, cover, expanded, reserved;
} cell_t;

typedef struct {
    int next, blocked[8], transit;
    int search, parent, heap;
    float cost, total;
    int action;
} runtime_t;

typedef struct {
    int next, to, mover;
    unsigned epoch;
    vec3_t origin, dest;
} motion_t;

typedef struct {
    int entity, expires, cursor, count, stopAt;
    unsigned epoch;
    vec3_t goal;
    int cells[NAV_ROUTE], actions[NAV_ROUTE];
} route_t;

typedef struct {
    unsigned format, checksum, count, digest;
} cache_t;

static cell_t cells[NAV_COUNT];
static runtime_t state[NAV_COUNT];
static int buckets[NAV_BUCKETS], queue[NAV_COUNT], count, queued, cursor, searches;
static int motions, readyAt, cached, budget, plans, replans, finds;
static unsigned checksum;
static motion_t motion[NAV_MOTIONS];
static route_t routes[NAV_AGENTS];
static char cacheName[MAX_QPATH];

static qboolean WithinMap(const vec3_t p)
{
    for (int i = 0; i < 3; ++i)
        if (!isfinite(p[i]) || p[i] < MIN_WORLD_COORD || p[i] > MAX_WORLD_COORD) return qfalse;
    return qtrue;
}

static unsigned Bucket(int x, int y)
{
    return ((unsigned)x * 2654435761u ^ (unsigned)y * 2246822519u) & (NAV_BUCKETS-1);
}

static void Index(int id)
{
    const float *p = cells[id].p;
    unsigned hash = Bucket((int)p[0]/NAV_GRID, (int)p[1]/NAV_GRID);
    state[id].next = buckets[hash];
    buckets[hash] = id;
}

static int Cell(const vec3_t p, qboolean add)
{
    int hash = Bucket((int)p[0]/NAV_GRID, (int)p[1]/NAV_GRID);
    for (int i = buckets[hash]; i; i = state[i].next)
        if (DistanceSquared(cells[i].p, p) < 9) return i;
    if (!add || count >= NAV_COUNT-1 || !WithinMap(p)) return 0;
    int id = ++count;
    memset(&cells[id], 0, sizeof(cell_t));
    VectorCopy(p, cells[id].p);
    Index(id);
    return id;
}

static qboolean Clear(const vec3_t a, const vec3_t b, const vec3_t mins, const vec3_t maxs,
                      int flags, int ignore, trace_t *tr)
{
    trap->Trace(tr, a, mins, maxs, b, ignore, NAV_MASK, qfalse, flags, 0);
    return !tr->startsolid && !tr->allsolid && tr->fraction >= 1;
}

static qboolean Ground(vec3_t p, float rise, float fall)
{
    vec3_t a, b;
    trace_t hit;
    VectorCopy(p, a);
    VectorCopy(p, b);
    a[2] += rise;
    b[2] -= fall;
    if (Clear(a,b,feet,sole,JAR_TRACE_STATIC_WORLD,ENTITYNUM_NONE,&hit) ||
        hit.startsolid || hit.allsolid || hit.plane.normal[2] < .7f) return qfalse;
    p[2] = hit.endpos[2] + .25f;
    return Clear(p,p,feet,head,JAR_TRACE_STATIC_WORLD,ENTITYNUM_NONE,&hit);
}

// Sample each tread. A single sweep between the ends would reject stairs or
// allow walking across an unsupported gap. A jump needs room for the whole arc.
static qboolean Step(const vec3_t a, int dir, vec3_t result, qboolean jump)
{
    vec3_t p, previous;
    trace_t hit;
    int samples = dir < 4 ? 4 : 6;
    VectorCopy(a, previous);
    for (int i = 1; i <= samples; ++i) {
        float f = (float)i / samples;
        VectorSet(p,a[0]+offsets[dir][0]*NAV_GRID*f,a[1]+offsets[dir][1]*NAV_GRID*f,previous[2]);
        if (jump) {
            p[2] = a[2] + 4 * 31 * f * (1-f);
            if (i == samples && !Ground(p, 18, 33)) return qfalse;
        } else if (!Ground(p, STEPSIZE+1, 24)) return qfalse;
        if (!Clear(previous,p,jump ? feet : stride,head,JAR_TRACE_STATIC_WORLD,ENTITYNUM_NONE,&hit)) return qfalse;
        VectorCopy(p,previous);
    }
    VectorCopy(p,result);
    return qtrue;
}

static void Expand(int id)
{
    cell_t *c = &cells[id];
    if (c->expanded || count >= NAV_COUNT-1) return;
    c->expanded = 1;
    for (int d = 0; d < 8; ++d) {
        vec3_t p;
        qboolean jump = !Step(c->p,d,p,qfalse);
        if (jump && !Step(c->p,d,p,qtrue)) {
            vec3_t a,b;
            trace_t hit;
            VectorCopy(c->p,a);
            a[2] += 36;
            VectorSet(b,a[0]+offsets[d][0]*NAV_GRID,a[1]+offsets[d][1]*NAV_GRID,a[2]);
            if (!Clear(a,b,NULL,NULL,JAR_TRACE_STATIC_WORLD,ENTITYNUM_NONE,&hit))
                c->cover |= 1u << d;
            continue;
        }
        c->link[d] = Cell(p,qtrue);
        if (jump && c->link[d]) c->jump |= 1u << d;
    }
}

// Keep stacked floors apart. A point on the other side of a thin wall is
// never a valid entry into the graph even if it is geometrically closer.
static int Anchor(const vec3_t point, qboolean add)
{
    if (!WithinMap(point)) return 0;
    int x = (int)roundf(point[0]/NAV_GRID), y = (int)roundf(point[1]/NAV_GRID);
    float best = 112*112;
    int choice = 0;
    for (int k = -1; k < 8; ++k) {
        vec3_t p = {(float)x*NAV_GRID,(float)y*NAV_GRID,point[2]};
        trace_t tr;
        if (k >= 0) {
            p[0] += offsets[k][0]*NAV_GRID;
            p[1] += offsets[k][1]*NAV_GRID;
        }
        if (DistanceSquared(p,point) >= best || !Ground(p,19,80)) continue;
        float score = DistanceSquared(p,point);
        if (score >= best || !Clear(point,p,stride,head,JAR_TRACE_STATIC_WORLD,ENTITYNUM_NONE,&tr)) continue;
        int match = Cell(p,add);
        if (match) { choice = match; best = score; }
    }
    return choice;
}

static unsigned Digest(unsigned n)
{
    unsigned hash = 2166136261u;
    const byte *data = (const byte *)&cells[1];
    for (size_t i = 0; i < n*sizeof(cell_t); ++i) hash = (hash ^ data[i]) * 16777619u;
    return hash;
}

static qboolean ReadCache(void)
{
    fileHandle_t f = 0;
    int length = trap->FS_Open(cacheName,&f,FS_READ);
    if (!f) return qfalse;
    cache_t h;
    qboolean ok = length >= (int)sizeof(h) && trap->FS_Read(&h,sizeof(h),f) == sizeof(h) &&
        h.format == 1 && h.checksum == checksum && h.count > 0 && h.count < NAV_COUNT &&
        length == sizeof(h)+h.count*sizeof(cell_t) &&
        trap->FS_Read(&cells[1],h.count*sizeof(cell_t),f) == h.count*sizeof(cell_t) &&
        h.digest == Digest(h.count);
    trap->FS_Close(f);
    if (!ok) return qfalse;
    for (unsigned i = 1; i <= h.count; ++i) {
        const cell_t *c = &cells[i];
        if (!WithinMap(c->p) || c->expanded > 1) return qfalse;
        for (int d = 0; d < 8; ++d)
            if (c->link[d] > h.count) return qfalse;
    }
    cached = count = (int)h.count;
    for (int i = 1; i <= count; ++i) Index(i);
    return qtrue;
}

void JAR_NavEnd(void)
{
    if (!count || count == cached || !cacheName[0]) return;
    fileHandle_t f = 0;
    cache_t h = {1, checksum, (unsigned)count, Digest(count)};
    trap->FS_Open(cacheName,&f,FS_WRITE);
    if (f) {
        trap->FS_Write(&h,sizeof(h),f);
        trap->FS_Write(&cells[1],count*sizeof(cell_t),f);
        trap->FS_Close(f);
    }
}

void JAR_NavBegin(int mapChecksum)
{
    memset(buckets,0,sizeof(buckets));
    memset(state,0,sizeof(state));
    memset(routes,0,sizeof(routes));
    searches = count = motions = cached = plans = replans = finds = 0;
    cursor = 1;
    readyAt = level.time + 500;
    checksum = (unsigned)mapChecksum;
    Com_sprintf(cacheName,sizeof(cacheName),"jar/nav/%08x.walk",checksum);
    if (ReadCache()) {
        while (cursor <= count && cells[cursor].expanded) ++cursor;
    }
}

// Connect the walkable landings beside each stop. A live rider waits for the
// actual platform before boarding. Never remote-activate a scripted mover.
static int Dock(gentity_t *mover, const vec3_t stop)
{
    vec3_t p;
    for (int i = 0; i < 2; ++i) p[i] = stop[i] + (mover->r.mins[i]+mover->r.maxs[i])*.5f;
    p[2] = stop[2]+mover->r.maxs[2]+.25f;
    int best = 0;
    float score = 1e9f;
    for (int i = 0; i < 4; ++i) {
        int axis = i&1;
        vec3_t landing;
        VectorCopy(p,landing);
        landing[axis] = stop[axis] + (i < 2 ? mover->r.maxs[axis]+36 : mover->r.mins[axis]-36);
        int id = Anchor(landing,qtrue);
        if (!id || fabsf(cells[id].p[2]-p[2]) > STEPSIZE) continue;
        float d = DistanceSquared(cells[id].p,landing);
        trace_t tr;
        if (d < score && Clear(cells[id].p,p,stride,head,JAR_TRACE_STATIC_WORLD,ENTITYNUM_NONE,&tr)) {
            score = d;
            best = id;
        }
    }
    return best;
}

static void Ride(gentity_t *mover, const vec3_t start, const vec3_t finish)
{
    if (motions >= NAV_MOTIONS-1 || DistanceSquared(start,finish) < NAV_GRID*NAV_GRID) return;
    int a = Dock(mover,start), b = Dock(mover,finish);
    if (!a || !b || a == b) return;
    motion_t *m = &motion[++motions];
    m->to = b;
    m->mover = mover->s.number;
    m->epoch = JAR_MP_EntityEpoch(m->mover);
    m->next = state[a].transit;
    state[a].transit = motions;
    VectorCopy(start,m->origin);
    VectorCopy(finish,m->dest);
}

static void Seed(void)
{
    for (int i = MAX_CLIENTS; i < level.num_entities; ++i) {
        gentity_t *e = &g_entities[i];
        if (!e->inuse || !e->classname) continue;
        if (!Q_stricmpn(e->classname,"info_player_",12) || !Q_stricmpn(e->classname,"team_CTF_",9)) {
            vec3_t p;
            VectorCopy(e->s.origin,p);
            p[2] -= 18;
            Anchor(p,qtrue);
        } else if (e->r.bmodel && !Q_stricmp(e->classname,"func_plat")) {
            Ride(e,e->pos1,e->pos2);
            Ride(e,e->pos2,e->pos1);
        } else if (e->r.bmodel && !Q_stricmp(e->classname,"func_train")) {
            gentity_t *corner = e->nextTrain;
            for (int j = 0; j < 64 && corner && corner->nextTrain; ++j) {
                Ride(e,corner->s.origin,corner->nextTrain->s.origin);
                corner = corner->nextTrain;
                if (corner == e->nextTrain) break;
            }
        }
    }
}

void JAR_NavFrame(void)
{
    budget = 5;
    if (readyAt) {
        if (level.time < readyAt) return;
        readyAt = 0;
        Seed();
    }
    // Give authored maps their existing navigator. Fill gaps there only
    // when an actor requests a path. Limit background work on open terrain.
    if (trap->Nav_GetNumNodes() || cursor > count || count >= NAV_BACKGROUND) return;
    int started = trap->Milliseconds();
    for (int n = 0; n < 32 && cursor <= count && count < NAV_BACKGROUND; ++n) {
        Expand(cursor++);
        if (trap->Milliseconds()-started >= 2) break;
    }
}

static void Place(int at, int id)
{
    queue[at] = id;
    state[id].heap = at;
}

static void Offer(int id)
{
    int at = state[id].heap;
    if (!at) at = ++queued;
    while (at > 1 && state[queue[at/2]].total > state[id].total) {
        Place(at,queue[at/2]);
        at /= 2;
    }
    Place(at,id);
}

static int Take(void)
{
    int result = queue[1], last = queue[queued--], at = 1;
    while (at*2 <= queued) {
        int child = at*2;
        if (child < queued && state[queue[child+1]].total < state[queue[child]].total) ++child;
        if (state[queue[child]].total >= state[last].total) break;
        Place(at,queue[child]);
        at = child;
    }
    if (queued) Place(at,last);
    state[result].heap = -1;
    return result;
}

static void Visit(int from, int to, int dest, int action)
{
    runtime_t *s = &state[to];
    if (s->search == searches && s->heap < 0) return;
    float cost = from ? state[from].cost + Distance(cells[from].p,cells[to].p) : 0;
    if (action) cost += action == NAV_JUMP ? 48 : 200;
    if (s->search == searches && s->cost <= cost) return;
    if (s->search != searches) s->heap = 0;
    s->search = searches;
    s->parent = from;
    s->action = action;
    s->cost = cost;
    s->total = cost + 1.1f * Distance(cells[to].p,cells[dest].p);
    Offer(to);
}

static qboolean MotionLive(int id)
{
    const motion_t *m = &motion[id];
    return m->mover < level.num_entities && g_entities[m->mover].inuse &&
           !(g_entities[m->mover].flags & FL_INACTIVE) && JAR_MP_EntityEpoch(m->mover) == m->epoch;
}

static qboolean Passable(const vec3_t a, const vec3_t b, qboolean jump, int ignore)
{
    trace_t hit;
    vec3_t top;
    if (jump) {
        VectorAdd(a,b,top);
        VectorScale(top,.5f,top);
        top[2] = a[2]+31;
        if (!Clear(a,top,stride,head,0,ignore,&hit)) return qfalse;
        a = top;
    }
    if (Clear(a,b,stride,head,0,ignore,&hit)) return qtrue;
    // Touch triggers handle opening these. Locked or inactive doors need
    // a different path. Ordinary sandbox props always block this edge.
    return hit.entityNum >= MAX_CLIENTS && hit.entityNum < level.num_entities &&
           g_entities[hit.entityNum].inuse && g_entities[hit.entityNum].classname &&
           !(g_entities[hit.entityNum].flags & FL_INACTIVE) && G_EntIsUnlockedDoor(hit.entityNum);
}

static qboolean Plan(route_t *r, int start, int dest, int work, int ignore)
{
    r->count = r->cursor = 0;
    if (!start || !dest || start == dest) return qfalse;
    ++plans;
    if (searches == INT_MAX) {
        for (int i = 1; i <= count; ++i) state[i].search = 0;
        searches = 0;
    }
    ++searches;
    queued = 0;
    Visit(0,start,dest,NAV_WALK);
    int generated = 0;
    int best = start;
    while (queued && work-- > 0) {
        int id = Take();
        if (DistanceSquared(cells[id].p,cells[dest].p) < DistanceSquared(cells[best].p,cells[dest].p)) best = id;
        if (id == dest) break;
        if (!cells[id].expanded && ++generated > 36) break;
        Expand(id);
        for (int k = 0; k < 8; ++k) {
            int to = cells[id].link[k];
            if (!to || state[id].blocked[k] > level.time ||
                (state[to].search == searches && state[to].heap < 0)) continue;
            int action = (cells[id].jump & (1u << k)) ? NAV_JUMP : NAV_WALK;
            // Test nearby live obstacles, then validate distant legs as the
            // actor approaches. Distant props may have moved by then.
            if (state[id].cost < 384 && !Passable(cells[id].p,cells[to].p,action == NAV_JUMP,ignore)) {
                state[id].blocked[k] = level.time+600;
                continue;
            }
            Visit(id,to,dest,action);
        }
        for (int k = state[id].transit; k; k = motion[k].next)
            if (MotionLive(k)) Visit(id,motion[k].to,dest,NAV_RIDE+k);
    }
    if (best == start || (best != dest && !queued && work > 0 && generated <= 36)) return qfalse;
    if (best == dest) ++finds;
    int size = 0;
    for (int i = best; i; i = state[i].parent) ++size;
    for (int i = best; i; i = state[i].parent) {
        --size;
        if (size < NAV_ROUTE) {
            r->cells[size] = i;
            r->actions[size] = state[i].action;
            ++r->count;
        }
    }
    return qtrue;
}

static qboolean RideDirection(route_t *r, gentity_t *npc, vec3_t target)
{
    int k = r->actions[r->cursor]-NAV_RIDE;
    if (!MotionLive(k)) return qfalse;
    motion_t *m = &motion[k];
    gentity_t *lift = &g_entities[m->mover];
    qboolean aboard = npc->client->ps.groundEntityNum == m->mover;
    if (aboard && DistanceSquared(lift->r.currentOrigin,m->dest) < 12*12) {
        r->actions[r->cursor] = NAV_WALK;
        return qtrue;
    }
    if (!r->stopAt) r->stopAt = level.time + 15000;
    if (level.time > r->stopAt) return qfalse;
    r->expires = level.time + 1200;
    if (!aboard && DistanceSquared(lift->r.currentOrigin,m->origin) > 12*12) {
        VectorCopy(npc->r.currentOrigin,target);
    } else {
        VectorAdd(lift->r.absmin,lift->r.absmax,target);
        VectorScale(target,.5f,target);
        if (aboard && lift->moverState == MOVER_POS2 && !lift->targetname &&
            !Q_stricmp(lift->classname,"func_plat") && lift->use &&
            DistanceSquared(m->dest,lift->pos1) < 1)
            lift->use(lift,npc,npc);
    }
    return qtrue;
}

static qboolean Straight(const vec3_t a, const vec3_t b, int ignore)
{
    if (fabsf(a[2]-b[2]) > STEPSIZE) return qfalse;
    // Look ahead several strides even for distant goals. When the next lane
    // is clear, keep native steering around nearby actors. Forcing a grid
    // detour just because the goal is distant can pin a guard behind an ally.
    vec3_t d, end;
    VectorSubtract(b,a,d);
    float len = fminf(VectorNormalize(d),512.0f);
    VectorMA(a,len,d,end);
    if (!Passable(a,end,qfalse,ignore)) return qfalse;
    for (float t = 32; t < len; t += 32) {
        vec3_t p;
        trace_t tr;
        VectorMA(a,t,d,p);
        vec3_t down;
        VectorCopy(p,down);
        p[2] += STEPSIZE;
        down[2] -= 24;
        if (Clear(p,down,feet,sole,0,ignore,&tr) || tr.startsolid || tr.plane.normal[2] < .7f) return qfalse;
    }
    return qtrue;
}

// A diagonal past a tight corner can be clear from the waypoint but
// blocked a few units earlier. Skipping that waypoint would make a
// scripted walker plan the same blocked leg on every frame.
static qboolean ReachedStep(gentity_t *npc, const route_t *r, int index, const vec3_t at)
{
    const float *target = cells[r->cells[index]].p;
    if (DistanceSquared(at,target) >= 22*22) return qfalse;
    if (index+1 >= r->count || r->actions[index] != NAV_WALK || r->actions[index+1] != NAV_WALK ||
        !JAR_CampaignActor(npc) || !npc->NPC->goalEntity || !(npc->NPC->goalEntity->flags & FL_NAVGOAL) ||
        !trap->ICARUS_TaskIDPending((sharedEntity_t *)npc,TID_MOVE_NAV)) return qtrue;
    // Below eight horizontal units steering already returns zero.
    float x = at[0]-target[0], y = at[1]-target[1];
    if (x*x+y*y < 8*8) return qtrue;
    return Passable(at,cells[r->cells[index+1]].p,qfalse,npc->s.number);
}

qboolean JAR_NavDirection(gentity_t *npc, const vec3_t goal, vec3_t heading, usercmd_t *cmd)
{
    if (!npc->client || !npc->NPC || !WithinMap(goal) || npc->r.maxs[0] > 20 ||
        npc->client->ps.groundEntityNum == ENTITYNUM_NONE || npc->waterlevel > 1) return qfalse;
    const float maxStepSquared = 160*160;
    int n = npc->s.number;
    route_t *r = &routes[n % NAV_AGENTS];
    vec3_t a, b;
    VectorCopy(npc->r.currentOrigin,a);
    VectorCopy(goal,b);
    a[2] += npc->r.mins[2]+.25f;
    b[2] += DEFAULT_MINS_2+.25f;
    // Approach a cinematic mark through its linked waypoint if the native
    // navigator failed and a narrow passage blocks the direct route.
    // ICARUS still completes the task at the original destination.
    if (JAR_SceneActive() && JAR_CampaignActor(npc) && npc->NPC->behaviorState == BS_CINEMATIC &&
        npc->NPC->goalEntity && (npc->NPC->goalEntity->flags & FL_NAVGOAL) &&
        VectorCompare(npc->NPC->goalEntity->r.currentOrigin,goal) &&
        trap->ICARUS_TaskIDPending((sharedEntity_t *)npc,TID_MOVE_NAV)) {
        vec3_t via;
        if (JAR_CampaignApproach(goal,via)) {
            via[2] += DEFAULT_MINS_2+.25f;
            float lengthSquared = DistanceSquared(a,via);
            if (lengthSquared > 16*16 && lengthSquared <= 512*512 && Straight(a,via,n) && !Straight(a,b,n)) {
                VectorSubtract(via,a,heading);
                heading[2] = 0;
                if (VectorNormalize(heading) > 0) return qtrue;
            }
        }
    }
    unsigned epoch = JAR_MP_EntityEpoch(n);
    if (r->entity != n || r->epoch != epoch || r->expires <= level.time ||
        DistanceSquared(r->goal,b) > 128*128) {
        if (Straight(a,b,n)) { r->count = 0; return qfalse; }
        if (budget <= 0) return qfalse;
        --budget;
        r->entity = n;
        r->epoch = epoch;
        r->stopAt = 0;
        r->expires = level.time + 400;
        VectorCopy(b,r->goal);
        int start = Anchor(a,qtrue), dest = Anchor(b,qtrue);
        if (!Plan(r,start,dest,1600,n)) return qfalse;
        r->expires = level.time + 2200;
        // Skipping the first anchor must leave a step we can actually
        // take. A longer shortcut would immediately expire this plan.
        if (r->count > 1 && r->actions[1] == NAV_WALK &&
            DistanceSquared(a,cells[r->cells[1]].p) <= maxStepSquared &&
            Passable(a,cells[r->cells[1]].p,qfalse,n))
            r->cursor = 1;
    }
    while (r->cursor < r->count) {
        vec3_t target, dir;
        int index = r->cursor;
        VectorCopy(cells[r->cells[index]].p,target);
        if (r->actions[index] > NAV_RIDE) {
            if (!RideDirection(r,npc,target)) { r->expires = 0; return qfalse; }
        } else if (ReachedStep(npc,r,index,a)) {
            ++r->cursor;
            r->stopAt = 0;
            continue;
        } else if (DistanceSquared(a,target) > maxStepSquared ||
                   !Passable(a,target,r->actions[index] == NAV_JUMP,n)) {
            r->expires = 0;
            ++replans;
            return qfalse;
        }
        VectorSubtract(target,a,dir);
        dir[2] = 0;
        float range = VectorNormalize(dir);
        if (range < 8) VectorClear(dir);
        if (r->actions[index] == NAV_JUMP && range > 24) cmd->upmove = 127;
        VectorCopy(dir,heading);
        return qtrue;
    }
    if (r->count) r->expires = 0;
    return qfalse;
}

// Prefer a protected position that still permits an unobstructed peek from
// one side. Validate the actual threat line against current props and doors.
qboolean JAR_NavCover(gentity_t *npc, const vec3_t threat, vec3_t point)
{
    vec3_t p;
    VectorCopy(npc->r.currentOrigin,p);
    p[2] += npc->r.mins[2]+.25f;
    int anchor = Anchor(p,qtrue);
    if (!anchor) return qfalse;
    float best = 384*384;
    qboolean found = qfalse;
    int x = (int)cells[anchor].p[0]/NAV_GRID, y = (int)cells[anchor].p[1]/NAV_GRID;
    for (int i = x-5; i <= x+5; ++i) for (int j = y-5; j <= y+5; ++j) {
        for (int id = buckets[Bucket(i,j)]; id; id = state[id].next) {
            cell_t *c = &cells[id];
            float cost = DistanceSquared(c->p,p);
            if (cost >= best || cost < 32*32 || fabsf(c->p[2]-p[2]) > 64) continue;
            vec3_t eye;
            trace_t tr;
            VectorCopy(c->p,eye);
            eye[2] += 36;
            if (Clear(eye,threat,NULL,NULL,0,npc->s.number,&tr)) continue;
            for (int d = 0; d < 8; ++d) {
                if (!c->link[d]) continue;
                VectorCopy(cells[c->link[d]].p,eye);
                eye[2] += 48;
                if (!Clear(eye,threat,NULL,NULL,0,npc->s.number,&tr)) continue;
                VectorCopy(c->p,point);
                point[2] -= DEFAULT_MINS_2;
                best = cost;
                found = qtrue;
                break;
            }
        }
    }
    return found;
}

void JAR_NavReport(void)
{
    int edges = 0, cover = 0, jumps = 0, floors = 0;
    for (int i = 1; i <= count; ++i) {
        if (cells[i].cover) ++cover;
        for (int d = 0; d < 8; ++d) {
            if (!cells[i].link[d]) continue;
            ++edges;
            if (cells[i].jump & (1u << d)) ++jumps;
            if (fabsf(cells[i].p[2]-cells[cells[i].link[d]].p[2]) > 1) ++floors;
        }
    }
    trap->Print("JA:R navigation authored=%d cells=%d cached=%d edges=%d grades=%d jumps=%d cover=%d rides=%d plans=%d found=%d blocked=%d\n",
        trap->Nav_GetNumNodes(),count,cached,edges,floors,jumps,cover,motions,plans,finds,replans);
    if (trap->Argc() == 7) {
        vec3_t points[2];
        char token[32], *end;
        for (int i = 0; i < 6; ++i) {
            trap->Argv(i+1,token,sizeof(token));
            points[i/3][i%3] = strtof(token,&end);
            if (!*token || *end) return;
        }
        route_t test = {0};
        int first = Anchor(points[0],qtrue), last = Anchor(points[1],qtrue);
        int before = finds;
        Plan(&test,first,last,8192,ENTITYNUM_NONE);
        trap->Print("JA:R path start=%d end=%d reachable=%d steps=%d\n",
            first,last,finds > before || (first && first == last),test.count);
    }
}
