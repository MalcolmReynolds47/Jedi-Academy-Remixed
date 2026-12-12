// Transient local guides. Server traces, permissions and placement remain authoritative.
static vec3_t guideA,guideB;
static void ReadGuide(void){
 int source;
 guideSource=ENTITYNUM_NONE;
 if(!SelectionNumber(CG_Argv(3),0,ENTITYNUM_WORLD,&source))return;
 for(int i=0;i<3;++i){
  if(!JAR_ParseFloat(CG_Argv(4+i),guideA+i)||!JAR_ParseFloat(CG_Argv(7+i),guideB+i)||
     fabsf(guideA[i])>131072||fabsf(guideB[i])>131072)return;
 }
 guideSource=source;
}
static void GuideLine(vec3_t a,vec3_t b,vec3_t color){
 trap->FX_AddLine(a,b,.85f,.85f,0,.8f,.8f,0,color,color,1,1,trap->R_RegisterShader("gfx/effects/blueLine"),0);
}
static void GuidePivot(vec3_t point,int held,qboolean turn){
 vec3_t axes[3],a,b,colors[3]={{1,.42f,.22f},{.2f,1,.62f},{.24f,.76f,1}};
 AxisClear(axes);
 if(held>=0&&held<ENTITYNUM_WORLD&&cg_entities[held].currentValid)AnglesToAxis(cg_entities[held].lerpAngles,axes);
 for(int i=0;i<3;++i){
  VectorMA(point,-3,axes[i],a);VectorMA(point,turn?25:3,axes[i],b);
  GuideLine(a,b,colors[i]);
 }
}
static void GuideBounds(vec3_t center,vec3_t low,vec3_t high,vec3_t color){
 vec3_t corners[8];
 for(int i=0;i<8;++i)for(int a=0;a<3;++a)corners[i][a]=center[a]+((i&(1<<a))?high[a]:low[a]);
 for(int i=0;i<8;++i)for(int a=0;a<3;++a)if(!(i&(1<<a)))GuideLine(corners[i],corners[i|(1<<a)],color);
}
static qboolean GuideFace(const trace_t*hit){
 return !hit->startsolid&&!hit->allsolid&&hit->fraction<1&&hit->entityNum==ENTITYNUM_WORLD&&
  (hit->contents&(CONTENTS_SOLID|CONTENTS_TERRAIN))&&!(hit->surfaceFlags&(SURF_SKY|SURF_NODRAW|SURF_NOIMPACT|SURF_NOMARKS));
}
static void GuidePortal(trace_t*hit,vec3_t color){
 vec3_t angles,axis[3],corners[4];
 vectoangles(hit->plane.normal,angles);
 if(fabsf(hit->plane.normal[2])>.99999f)angles[YAW]=cg.predictedPlayerState.viewangles[YAW]+(hit->plane.normal[2]>0?180.f:0.f);
 AnglesToAxis(angles,axis);
 qboolean valid=GuideFace(hit);
 for(int i=0;i<4;++i){
  vec3_t p,from,to;trace_t corner;
  VectorMA(hit->endpos,(i==0||i==3?-1:1)*JAR_MP_PORTALGUN_HALF_WIDTH,axis[1],p);
  VectorMA(p,(i<2?-1:1)*JAR_MP_PORTALGUN_HALF_HEIGHT,axis[2],p);
  VectorMA(p,1,axis[0],corners[i]);
  if(!valid)continue;
  VectorMA(p,3,axis[0],from);VectorMA(p,-3,axis[0],to);
  CG_Trace(&corner,from,NULL,NULL,to,cg.clientNum,MASK_PLAYERSOLID);
  valid=GuideFace(&corner)&&DotProduct(corner.plane.normal,axis[0])>.995f;
 }
 if(!valid){VectorSet(color,1,.35f,.16f);GuideLine(corners[0],corners[2],color);GuideLine(corners[1],corners[3],color);}
 for(int i=0;i<4;++i)GuideLine(corners[i],corners[(i+1)%4],color);
 Q_strncpyz(guideLabel,valid?"Portal preview   |   Left places one tick   |   Right places two":"Portal needs a clear, flat map face",sizeof(guideLabel));
}
static void GuideSelection(vec3_t color){
 if(!contextIdentity||selectedEntity<0||selectedEntity>=ENTITYNUM_WORLD||selectedEntity==cg.clientNum)return;
 centity_t*target=&cg_entities[selectedEntity];
 if(!target->currentValid)return;
 vec3_t low={-14,-14,-20},high={14,14,32};
 for(int i=0;i<JAR_MP_CATALOG_COUNT;++i)if(jarMPCatalog[i].id==contextCatalog){
  const jarMPEntry_t*e=&jarMPCatalog[i];
  VectorSet(low,-e->radius,-e->radius,e->bottom);
  VectorSet(high,e->radius,e->radius,e->bottom+e->height);break;
 }
 GuideBounds(target->lerpOrigin,low,high,color);
}
// Draw wayfinding only near the authored pads and shuttle stops. Keeping it
// client-side leaves existing BSP checksums and saved worlds intact.
static void RouteArrows(void){
 const qboolean relay=!Q_stricmp(cgs.rawmapname,"jar_skyrelay");
 if(!relay&&Q_stricmp(cgs.rawmapname,"jar_switchyard"))return;
 for(int side=-1;side<=1;side+=2)for(int end=0;end<2;++end){
  vec3_t center,tip,tail,color={.28f,.93f,1};
  int axis=relay?0:1;
  if(relay)VectorSet(center,side*(end?830:312),0,13);
  else {VectorSet(center,end?94:-94,side*1220,62);VectorSet(color,1,.69f,.24f);}
  if(DistanceSquared(center,cg.refdef.vieworg)>900.f*900.f)continue;
  int direction=relay&&!end?side:-side;
  for(int step=0;step<2;++step){
   VectorCopy(center,tip);tip[axis]+=direction*(16-17*step);
   for(int sign=-1;sign<=1;sign+=2){
    VectorCopy(tip,tail);tail[axis]-=15*direction;tail[1-axis]+=sign*17;
    GuideLine(tail,tip,color);
   }
  }
 }
}
#include "../game/jar_mp_prop.h"
// Match the prediction envelope. The physics server may have a finer hull.
static void GuideContact(trace_t *hit,vec3_t point){
 vec3_t edge={1,.77f,.25f},tip;
 VectorMA(point,22,hit->plane.normal,tip);GuideLine(point,tip,edge);
 if(hit->entityNum<0||hit->entityNum>=ENTITYNUM_WORLD)return;
 centity_t *cent=&cg_entities[hit->entityNum];
 const entityState_t *ent=&cent->currentState;
 if(!cent->currentValid||!ent->solid||ent->solid==SOLID_BMODEL)return;
 int x=ent->solid&255,down=(ent->solid>>8)&255,up=((ent->solid>>16)&255)-32;
 vec3_t low={-x,-x,-down},high={x,x,up};
 if(!JAR_MP_PropBounds(ent,low,high)&&(!x||up<=-down))return;
 GuideBounds(cent->lerpOrigin,low,high,edge);
}
void CG_JAR_BuildGuides(void){
 vec3_t color={.2f,.9f,1},from,forward,to,p;
 trace_t hit;
 guideLabel[0]=0;
 if(!cg.snap||cg.snap->ps.pm_type!=PM_NORMAL||!trap->FX_AddLine)return;
 RouteArrows();
 if(menu){if(context)GuideSelection(color);return;}
 if(cg.snap->ps.weapon!=WP_TOOLGUN&&!(hullGuide&&cg.snap->ps.weapon==WP_PHYSGUN))return;
 VectorCopy(cg.predictedPlayerState.origin,from);from[2]+=cg.predictedPlayerState.viewheight;
 AngleVectors(cg.predictedPlayerState.viewangles,forward,NULL,NULL);
 VectorMA(from,tool==JAR_MP_DUPLICATE_MODE?2048:JAR_TOOL_AIM_RANGE,forward,to);
 CG_Trace(&hit,from,NULL,NULL,to,cg.clientNum,MASK_PLAYERSOLID);
 if(hit.fraction>=1||hit.allsolid||hit.startsolid)return;
 VectorMA(hit.endpos,1,hit.plane.normal,p);
 if(hullGuide)GuideContact(&hit,p);
 if(cg.snap->ps.weapon==WP_PHYSGUN)return;
 if(tool==JAR_MP_PORTALGUN_MODE){GuidePortal(&hit,color);return;}
 if(tool==JAR_MP_DUPLICATE_MODE&&guideSource==ENTITYNUM_WORLD){
  float offset=2;
  for(int i=0;i<3;++i)offset-=hit.plane.normal[i]*(hit.plane.normal[i]>=0?guideA[i]:guideB[i]);
  VectorMA(hit.endpos,offset,hit.plane.normal,p);
  GuideBounds(p,guideA,guideB,color);
  Q_strncpyz(guideLabel,"Paste preview   |   Server checks clearance   |   Right copies again",sizeof(guideLabel));return;
 }
 if(tool==JAR_MP_GRAVITY_PULSE_MODE||tool==JAR_MP_GEL_MODE){
  vec3_t axis[3],a,b;vec3_t angles;
  vectoangles(hit.plane.normal,angles);AnglesToAxis(angles,axis);
  float radius=tool==JAR_MP_GEL_MODE?JAR_MP_GEL_RADIUS:320.f;
  VectorMA(p,radius,axis[1],a);
  for(int i=1;i<=24;++i){
   float phase=i*(2.f*M_PI/24.f);
   VectorMA(p,radius*cosf(phase),axis[1],b);VectorMA(b,radius*sinf(phase),axis[2],b);
   GuideLine(a,b,color);VectorCopy(b,a);
  }
  if(tool==JAR_MP_GEL_MODE)for(int i=gelPatchCount-1;i>=0;--i){
   if(gelPatchIndices[i]>=cg.snap->numEntities)continue;
   const entityState_t*patch=&cg.snap->entities[gelPatchIndices[i]];
   if(JAR_MP_GelCovers(patch,hit.endpos,hit.plane.normal)){
    Q_strncpyz(guideLabel,patch->bolt2==JAR_MP_GEL_BOUNCE?"Bounce gel   ^   Rebound on impact":"Speed gel   >>   Run across to accelerate",sizeof(guideLabel));break;
   }
  }
  return;
 }
 if(tool==JAR_MP_THRUSTER_MODE){
  vec3_t tip,shaft,side,tail;
  VectorMA(p,thrustReverse?46:-46,hit.plane.normal,tip);GuideLine(p,tip,color);
  VectorMA(tip,thrustReverse?-9:9,hit.plane.normal,shaft);PerpendicularVector(side,hit.plane.normal);
  for(int sign=-1;sign<=1;sign+=2){VectorMA(shaft,sign*6,side,tail);GuideLine(tip,tail,color);}
  Com_sprintf(guideLabel,sizeof(guideLabel),"Force %.5g N   |   %s   |   Jet points opposite",thrustForce,thrustReverse?"Outward":"Inward");return;
 }
 if(tool==JAR_MP_REMOVE_MODE&&hit.entityNum>=0&&hit.entityNum<ENTITYNUM_WORLD){
  const entityState_t*s=&cg_entities[hit.entityNum].currentState;
  const char*kind=s->eType==ET_PLAYER?"player":s->eType==ET_NPC?"NPC":s->generic1==250?"sandbox object":"entity";
  if(s->generic1==250&&s->modelindex>0&&s->modelindex<MAX_MODELS){
   const char*model=CG_ConfigString(CS_MODELS+s->modelindex);
   if(model&&*model)kind=strrchr(model,'/')?strrchr(model,'/')+1:model;
  }
  Com_sprintf(guideLabel,sizeof(guideLabel),"Remove %s #%d   |   Right undoes your last creation",kind,hit.entityNum);
 }
 if(tool==JAR_MP_ARC_SLING_MODE||tool==JAR_MP_ROPE_MODE||tool==JAR_MP_WELD_MODE||tool==JAR_MP_HINGE_MODE||tool==JAR_MP_LINK_MODE){
  GuidePivot(p,ENTITYNUM_NONE,qfalse);
  if(guideSource==ENTITYNUM_NONE)return;
  vec3_t start;
  if(guideSource==ENTITYNUM_WORLD)VectorCopy(guideA,start);
  else{
   centity_t*source=&cg_entities[guideSource];if(!source->currentValid)return;
   vec3_t axes[3];AnglesToAxis(source->lerpAngles,axes);VectorCopy(source->lerpOrigin,start);
   for(int a=0;a<3;++a)VectorMA(start,guideA[a],axes[a],start);
  }
  GuidePivot(start,guideSource,qfalse);GuideLine(start,p,color);
  if(tool==JAR_MP_LINK_MODE)Com_sprintf(guideLabel,sizeof(guideLabel),"Source #%d   |   %s   |   Choose destination",guideSource,linkOutput<2?(linkOutput?"Secondary / outside":"Primary / inside"):distanceRoles[linkOutput]);
  else Com_sprintf(guideLabel,sizeof(guideLabel),"%s   |   %.0f units straight line   |   Right cancels",tool==JAR_MP_ARC_SLING_MODE?"Aim at landing":"First anchor set",Distance(start,p));
 }
}
