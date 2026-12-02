// Multiplayer Arc Sling and Gravity Pulse. GPL-2.0-only.
static qboolean PlayToolBody(gentity_t *player,int n){
 if(n<0||n>=ENTITYNUM_WORLD||!g_entities[n].inuse||!Manipulate(player,n)||ForceMass(n)<=0)return qfalse;
 const gentity_t *body=&g_entities[n];
 if(body->client)return !body->client->noclip;
 return PhysicsSolid(n)&&!SectionRoot(n)&&!JAR_MP_NativeEmplacedOccupied(body);
}

static void PlayToolVelocity(int n,vec3_t velocity){
 ForceSetVelocity(n,velocity);
 if(g_entities[n].client&&velocity[2]>1)ActorStartThrow(&g_entities[n]);
}

static void PlayToolRing(const trace_t *hit){
 if(!Room())return;
 int effect=G_EffectIndex("concussion/alt_ring");
 if(!effect)return;
 vec3_t point;
 VectorCopy(hit->endpos,point);
 gentity_t *event=G_TempEntity(point,EV_PLAY_EFFECT_ID);
 if(event){
  event->s.eventParm=effect;
  VectorCopy(hit->plane.normal,event->s.angles);
 }
}

static void ArcSling(gentity_t *player,qboolean alternate,const trace_t *hit){
 jarPlayer_t *user=&players[player->s.number];
 if(user->firstTool!=JAR_MP_ARC_SLING_MODE||alternate)user->first=ENTITYNUM_NONE;
 user->firstTool=JAR_MP_ARC_SLING_MODE;
 if(alternate){Tell(player,"Arc Sling mark cleared.");return;}
 if(hit->startsolid||hit->allsolid||hit->fraction>=1){Tell(player,"Aim at a body or a landing surface.");return;}
 if(user->first==ENTITYNUM_NONE){
  if(!PlayToolBody(player,hit->entityNum)){Tell(player,"Mark an editable, unfrozen prop or actor.");return;}
  user->first=hit->entityNum;
  Anchor(user->first,hit->endpos,user->firstAnchor);
  Tell(player,"Body marked. Shoot a landing surface to launch it.");
  return;
 }
 const int n=user->first;
 if(!PlayToolBody(player,n)){user->first=ENTITYNUM_NONE;Tell(player,"Marked body is no longer available.");return;}
 if(hit->entityNum==n){Tell(player,"Aim beyond the marked body.");return;}
 vec3_t contact,velocity;
 Endpoint(n,user->firstAnchor,contact);
 VectorSubtract(hit->endpos,contact,velocity);
 // Match the clicked point to the landing point under the live server gravity.
 const float horizontal=sqrtf(velocity[0]*velocity[0]+velocity[1]*velocity[1]);
 const float travel=Com_Clamp(.55f,2.f,horizontal/560.f);
 float gravity=g_entities[n].client?g_entities[n].client->ps.gravity:g_gravity.value;
 if(!g_entities[n].client&&objects[n].noGravity)gravity=0;
 VectorScale(velocity,1.f/travel,velocity);
 velocity[2]+=.5f*gravity*travel;
 if(!isfinite(VectorLengthSquared(velocity))||VectorLengthSquared(velocity)>1500.f*1500.f){
  Tell(player,"That landing is out of range. Aim closer.");return;
 }
 PlayToolVelocity(n,velocity);
 user->first=ENTITYNUM_NONE;
 PlayToolRing(hit);
 Tell(player,"Launched.");
}

static void GravityPulse(gentity_t *player,qboolean pull,const trace_t *hit){
 const float radius=320.f;
 if(hit->startsolid||hit->allsolid||hit->fraction>=1){Tell(player,"Shoot a surface near loose bodies.");return;}
 vec3_t center;
 VectorMA(hit->endpos,2.f,hit->plane.normal,center);
 int moved=0;
 for(int n=0;n<level.num_entities;++n){
  gentity_t *body=&g_entities[n];
  if(!body->inuse||DistanceSquared(body->r.currentOrigin,center)>=radius*radius||!PlayToolBody(player,n))continue;
  vec3_t outward,velocity;
  VectorSubtract(body->r.currentOrigin,center,outward);
  float distance=VectorNormalize(outward);
  if(n!=hit->entityNum&&distance>1.f){
   trace_t sight;
   trap->Trace(&sight,center,NULL,NULL,body->r.currentOrigin,ENTITYNUM_NONE,MASK_SOLID,qfalse,0,0);
   if(sight.startsolid||sight.allsolid||(sight.fraction<1&&sight.entityNum!=n))continue;
  }
  if(distance<1.f)VectorCopy(hit->plane.normal,outward);
  ForceVelocity(n,velocity);
  const float impulse=(1.f-distance/radius)*650.f;
  VectorMA(velocity,pull?-impulse:impulse,outward,velocity);
  // Lift bodies off the ground so the pulse can scatter or gather a pile.
  velocity[2]+=impulse*.32f;
  PlayToolVelocity(n,velocity);
  ++moved;
 }
 PlayToolRing(hit);
 if(!moved)Tell(player,"No loose, editable bodies in reach.");
}
