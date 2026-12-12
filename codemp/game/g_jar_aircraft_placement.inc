// Placement for newly requested native aircraft only. Saved, pasted and
// transported vehicles use their recorded transforms. GPL-2.0-only.
static void AircraftRay(gentity_t *player,const vec3_t start,const vec3_t end,trace_t *tr){
 trap->Trace(tr,start,NULL,NULL,end,player->s.number,MASK_PLAYERSOLID,qfalse,JAR_TRACE_SPAWN_OVERLAP,0);
}

static float AircraftSupport(const vec3_t mins,const vec3_t maxs,const vec3_t normal){
 float distance=4;
 for(int i=0;i<3;++i)distance-=normal[i]*(normal[i]>=0?mins[i]:maxs[i]);
 return distance;
}

static gentity_t *PlaceAircraft(gentity_t *player,const jarMPEntry_t *entry,vehicleInfo_t *info,vec3_t angles){
 const playerState_t *ps=&player->client->ps;
 vec3_t eye,forward,mins={0},maxs={0},point,end,origin={0};
 trace_t hit;
 Vehicle_t pose={0};
 pose.m_pVehicleInfo=info;
 pose.m_vOrientation=angles;
 BG_VehicleAdjustBBoxForOrientation(&pose,origin,mins,maxs,ENTITYNUM_NONE,MASK_PLAYERSOLID,NULL);
 for(int i=0;i<3;++i){
  if(!isfinite(mins[i])||!isfinite(maxs[i])||mins[i]>=0||maxs[i]<=0||mins[i]<-8192||maxs[i]>8192){
   Tell(player,"Aircraft dimensions unavailable. Choose another vehicle.");
   return NULL;
  }
 }

 // Use the same yaw-dependent box as native movement. Leave enough space
 // behind it for the builder, including at diagonal headings and steep pitch.
 AngleVectors(angles,forward,NULL,NULL);
 const float clearance=64+fabsf(forward[0])*maxs[0]+fabsf(forward[1])*maxs[1];
 const float nearRange=fmaxf(clearance,2*maxs[2]);
 AimWithFlags(player,&hit,fmaxf(512,nearRange),JAR_TRACE_SPAWN_OVERLAP);
 if(hit.startsolid||hit.allsolid)goto blocked;
 VectorCopy(ps->origin,eye);
 eye[2]+=ps->viewheight;
 VectorCopy(hit.endpos,point);
 const qboolean ground=hit.fraction<1&&hit.plane.normal[2]>=.7f;
 if(ground||hit.fraction==1){
  vec3_t delta;
  VectorSubtract(point,eye,delta);
  if(DotProduct(delta,forward)<nearRange){
   // Do not move through a wall or move the aimed landing spot off a ledge.
   // An upward view into open air may keep the requested altitude.
   VectorMA(eye,nearRange,forward,end);
   if(!ground)end[2]=point[2];
   AircraftRay(player,eye,end,&hit);
   if(hit.startsolid||hit.allsolid||hit.fraction<1)goto blocked;
   VectorCopy(end,point);
   if(ground){
    end[2]=eye[2]+delta[2]-32;
    AircraftRay(player,point,end,&hit);
    if(hit.startsolid||hit.allsolid||hit.fraction==1||hit.plane.normal[2]<.7f||
       fabsf(hit.endpos[2]-(eye[2]+delta[2]))>32)goto blocked;
    VectorCopy(hit.endpos,point);
   }
  }
 }
 if(ground){
  point[2]+=AircraftSupport(mins,maxs,hit.plane.normal)/hit.plane.normal[2];
 }else{
  if(hit.fraction<1){
   // Back away from walls or ceilings along their actual surface normal.
   VectorMA(hit.endpos,AircraftSupport(mins,maxs,hit.plane.normal),hit.plane.normal,point);
  }
  // A level view often ends just above the ground. Raise the hull only
  // enough to clear that surface. Do not pull airborne placements down.
  VectorCopy(point,end);
  end[2]+=mins[2]-4;
  AircraftRay(player,point,end,&hit);
  if(hit.startsolid||hit.allsolid)goto blocked;
  if(hit.fraction<1){
   if(hit.plane.normal[2]<.7f)goto blocked;
   point[2]=hit.endpos[2]+AircraftSupport(mins,maxs,hit.plane.normal)/hit.plane.normal[2];
  }
 }
 AircraftRay(player,eye,point,&hit);
 if(hit.startsolid||hit.allsolid||hit.fraction<1)goto blocked;
 // Check all players, including the requester, before allocating an NPC.
 // SpawnAtPoseState independently validates the actual resulting hull.
 trap->Trace(&hit,point,mins,maxs,point,ENTITYNUM_NONE,MASK_PLAYERSOLID,qfalse,JAR_TRACE_SPAWN_OVERLAP,0);
 if(hit.startsolid||hit.allsolid)goto blocked;
 gentity_t *vehicle=SpawnWithController(player,entry->id,point,angles);
 if(vehicle)Tell(player,va("Aircraft placed %.0f units away.",Distance(eye,point)));
 return vehicle;
blocked:
 Tell(player,"Aircraft needs more room. Aim across open ground or into clear air.");
 return NULL;
}
