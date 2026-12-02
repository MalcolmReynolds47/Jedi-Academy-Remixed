// Exercise the server tools against real sandbox bodies and actor permissions.
static void PulseSight(trace_t *trace,const vec3_t start,const vec3_t mins,const vec3_t maxs,const vec3_t end,
                       int pass,int mask,int capsule,int flags,int lod){
 memset(trace,0,sizeof(*trace));
 trace->fraction=end[1]>50?.25f:1;
 trace->entityNum=ENTITYNUM_WORLD;
}

static void PlayToolCases(void){
 RigidFixture();
 gentity_t *user=&g_entities[0],*box=CopySpawn(1,0,100);
 int n=box->s.number;
 trace_t hit={0};hit.entityNum=n;hit.fraction=.5f;hit.plane.normal[2]=1;
 VectorCopy(box->r.currentOrigin,hit.endpos);
 hit.endpos[1]+=6;
 players[0].tool=JAR_MP_ARC_SLING_MODE;
 objects[n].frozen=0;
 ToolTarget(user,qfalse,&hit);
 assert(players[0].first==n);
 ToolTarget(user,qtrue,&hit);
 assert(players[0].first==ENTITYNUM_NONE);
 ToolTarget(user,qfalse,&hit);
 hit.entityNum=ENTITYNUM_WORLD;
 hit.endpos[0]+=560;hit.endpos[2]+=48;
 unsigned created=order;
 int rings=playToolRings;
 ToolTarget(user,qfalse,&hit);
 assert(players[0].first==ENTITYNUM_NONE&&playToolRings==rings+1&&order==created);
 assert(fabsf(objects[n].velocity[0]-560)<.1f&&fabsf(objects[n].velocity[1])<.1f&&fabsf(objects[n].velocity[2]-448)<.1f);
 hit.entityNum=n;VectorCopy(box->r.currentOrigin,hit.endpos);
 ToolTarget(user,qfalse,&hit);objects[n].frozen=1;
 hit.entityNum=ENTITYNUM_WORLD;ToolTarget(user,qfalse,&hit);
 assert(players[0].first==ENTITYNUM_NONE&&playToolRings==rings+1);

 gentity_t *near=CopySpawn(1,0,180),*screened=CopySpawn(1,0,160),*foreign=CopySpawn(1,1,150);
 screened->r.currentOrigin[1]=100;
 sharedEditing.integer=0;playerTools.integer=0;
 objects[near->s.number].frozen=objects[screened->s.number].frozen=objects[foreign->s.number].frozen=0;
 players[0].tool=JAR_MP_GRAVITY_PULSE_MODE;
 imports.Trace=PulseSight;
 VectorSet(hit.endpos,90,0,box->r.currentOrigin[2]-2);
 ToolTarget(user,qfalse,&hit);
 assert(objects[near->s.number].velocity[0]>0&&objects[near->s.number].velocity[2]>0);
 assert(VectorLengthSquared(objects[screened->s.number].velocity)==0&&VectorLengthSquared(objects[foreign->s.number].velocity)==0&&objects[n].velocity[0]==560);
 VectorClear(objects[near->s.number].velocity);ToolTarget(user,qtrue,&hit);
 assert(objects[near->s.number].velocity[0]<0);
 assert(VectorLengthSquared(clients[1].ps.velocity)==0);
 playerTools.integer=1;players[1].noTools=0;
 VectorSet(g_entities[1].r.currentOrigin,130,0,box->r.currentOrigin[2]);
 ToolTarget(user,qfalse,&hit);
 assert(clients[1].ps.velocity[0]>0&&clients[1].ps.groundEntityNum==ENTITYNUM_NONE);
 players[1].noTools=1;VectorClear(clients[1].ps.velocity);ToolTarget(user,qfalse,&hit);
 assert(VectorLengthSquared(clients[1].ps.velocity)==0);
 puts("Arc Sling contact, cancellation, permission recheck and flight; Gravity Pulse group push/pull, occlusion and consent passed.");
}
