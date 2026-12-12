// Exercise actual card commands and native pose bounds against simple planes.
vehicleInfo_t g_vehicleInfo[MAX_VEHICLES];
static int flightDefinition;
int BG_VehicleGetIndex(const char *name){
 assert(name&&*name);
 return flightDefinition;
}
static float aircraftWall,aircraftCeiling,aircraftEdge,aircraftSlope;
static int aircraftOccupied,aircraftChecks;
static void AircraftTrace(trace_t*t,const vec3_t start,const vec3_t mins,const vec3_t maxs,
                          const vec3_t end,int pass,int mask,int capsule,int flags,int lod){
 memset(t,0,sizeof(*t));t->fraction=1;VectorCopy(end,t->endpos);t->entityNum=ENTITYNUM_NONE;
 assert(mask==MASK_PLAYERSOLID&&flags==JAR_TRACE_SPAWN_OVERLAP);
 if(mins){
  ++aircraftChecks;
  assert(VectorCompare(start,end));
  assert(pass==ENTITYNUM_NONE||pass>=MAX_CLIENTS);
  float high=start[0]+maxs[0],floor=high*aircraftSlope;
  if(start[2]+mins[2]<floor||high>aircraftWall||start[2]+maxs[2]>aircraftCeiling||aircraftOccupied||
     (start[0]+mins[0]<=15&&start[1]+mins[1]<=15&&start[2]+mins[2]<=56))
   t->startsolid=qtrue;
  return;
 }
 assert(pass==0);
 vec3_t diff;
 VectorSubtract(end,start,diff);
 float z=start[2]-aircraftSlope*start[0],dz=diff[2]-aircraftSlope*diff[0];
 if(dz<0&&z>=0&&z<-dz&&start[0]-diff[0]*z/dz<aircraftEdge){
  t->fraction=-z/dz;VectorSet(t->plane.normal,-aircraftSlope,0,1);VectorNormalize(t->plane.normal);
 }
 if(diff[0]>0&&start[0]<aircraftWall&&end[0]>=aircraftWall&&
    (aircraftWall-start[0])/diff[0]<t->fraction){
  t->fraction=(aircraftWall-start[0])/diff[0];VectorSet(t->plane.normal,-1,0,0);
 }
 if(t->fraction<1){VectorMA(start,t->fraction,diff,t->endpos);t->entityNum=ENTITYNUM_WORLD;}
}
static void AircraftFixture(float pitch,float yaw){
 ActorFixture();flightDefinition=1;imports.Trace=AircraftTrace;
 aircraftSlope=0;aircraftWall=aircraftCeiling=aircraftEdge=10000;
 aircraftChecks=aircraftOccupied=0;actorSpawnName[0]=0;
 VectorSet(clients[0].ps.origin,0,0,24);VectorSet(clients[0].ps.viewangles,pitch,yaw,0);
 memset(&copyVehicleInfo,0,sizeof(copyVehicleInfo));
 copyVehicleInfo.type=VH_FIGHTER;
 copyVehicleInfo.length=1280;copyVehicleInfo.width=1024;copyVehicleInfo.height=323;
 g_vehicleInfo[1]=copyVehicleInfo;
}
static void AircraftPlacementCases(void){
 const float pitches[]={0,4,12,55,89};
 for(int i=0;i<ARRAY_LEN(pitches);++i){
  AircraftFixture(pitches[i],0);
  Command(0,"jar_spawn","54684651");
  int n=Last(0);assert(n>=MAX_CLIENTS&&n<ENTITYNUM_WORLD&&aircraftChecks==2);
  gentity_t*e=&g_entities[n];
  assert(e->m_pVehicle&&!strcmp(actorSpawnName,"yt-1300"));
  assert(e->r.currentOrigin[0]+e->r.mins[0]>=63.99f);
  assert(fabsf(e->r.currentOrigin[2]+e->r.mins[2]-4)<.01f);
  assert(e->r.currentOrigin[2]<166);
  assert(JAR_MP_ParkedVehicle(e));
  // Pilot, passenger, handoff and boarding retain the original vehicle policy.
  Vehicle_t *v=e->m_pVehicle;
  v->m_pPilot=(bgEntity_t*)&g_entities[0];
  assert(!JAR_MP_ParkedVehicle(e));
  v->m_pOldPilot=v->m_pPilot;v->m_pPilot=NULL;
  assert(!JAR_MP_ParkedVehicle(e));
  v->m_pOldPilot=NULL;v->m_iBoarding=1;
  assert(!JAR_MP_ParkedVehicle(e));
  v->m_iBoarding=0;v->m_ppPassengers[0]=(bgEntity_t*)&g_entities[0];
  assert(!JAR_MP_ParkedVehicle(e));
  v->m_ppPassengers[0]=NULL;assert(JAR_MP_ParkedVehicle(e));
  const int owner=objects[n].owner;
  objects[n].owner=0;assert(!JAR_MP_ParkedVehicle(e));
  objects[n].owner=owner;
  sandbox.integer=0;assert(!JAR_MP_ParkedVehicle(e));
  sandbox.integer=1;assert(JAR_MP_ParkedVehicle(e));
  Command(0,"jar_undo","");assert(!e->inuse&&Last(0)==-1);
 }
 AircraftFixture(32,90);
 gentity_t*e=Spawn(&g_entities[0],54684651);
 assert(e&&e->r.currentOrigin[1]>700&&fabsf(e->r.mins[1]+640)<.01f);
 AircraftFixture(30,0);aircraftSlope=.05f;
 e=Spawn(&g_entities[0],54684651);
 assert(e&&e->r.currentOrigin[2]+e->r.mins[2]>(e->r.currentOrigin[0]+e->r.maxs[0])*aircraftSlope);
 AircraftFixture(0,0);clients[0].ps.origin[2]=800;
 e=Spawn(&g_entities[0],54684651);assert(e&&fabsf(e->r.currentOrigin[2]-824)<.01f);
 // A close surface must never redirect placement through a wall, over a drop,
 // into another player, or into a low roof. No failed preflight allocates.
 for(int mode=0;mode<6;++mode){
  AircraftFixture(55,0);
  if(mode==0)aircraftWall=200;
  if(mode==1)aircraftEdge=200;
  if(mode==2)aircraftOccupied=1;
  if(mode==3)aircraftCeiling=300;
  if(mode==4)flightDefinition=VEHICLE_NONE;
  if(mode==5)g_vehicleInfo[1].height=0;
  assert(!Spawn(&g_entities[0],54684651)&&!actorSpawnName[0]&&Last(0)==-1);
 }
 // Exact world/clipboard placement never invokes menu reach adjustment.
 AircraftFixture(0,0);
 vec3_t pos={1500,10,503},angles={0,15,0};
 e=SpawnAt(&g_entities[0],54684651,pos,angles);
 assert(e&&VectorCompare(e->r.currentOrigin,pos)&&aircraftChecks==1);
 imports.Trace=Trace;flightDefinition=0;
 memset(&copyVehicleInfo,0,sizeof(copyVehicleInfo));ActorFixture();
}
