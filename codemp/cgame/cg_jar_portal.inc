// A stationary aperture uses the same pose for rendering and server collision.
static void PortalGunQuad(const jarPortablePortalView_t* view,qhandle_t shader,
                          float left,float right,float bottom,float top,const byte color[4]){
 const float x[]={left,left,right,right},y[]={bottom,top,top,bottom};
 polyVert_t vertices[4]={0};
 for(int i=0;i<4;++i){
  VectorMA(view->origin,x[i],view->axis[1],vertices[i].xyz);
  VectorMA(vertices[i].xyz,y[i],view->axis[2],vertices[i].xyz);
  memcpy(vertices[i].modulate,color,4);
 }
 trap->R_AddPolysToScene(shader,4,vertices,1);
}

static void PortalGunDraw(const entityState_t* state){
 const float w=JAR_MP_PORTALGUN_HALF_WIDTH,h=JAR_MP_PORTALGUN_HALF_HEIGHT,edge=2.f;
 const byte blue[]={45,165,255,255},orange[]={255,132,25,255};
 const byte* color=state->bolt2==JAR_MP_PORTALGUN_BLUE?blue:orange;
 jarPortablePortalView_t view={0};
 view.width=w*2;
 view.height=h*2;
 VectorCopy(state->pos.trBase,view.origin);
 AnglesToAxis(state->apos.trBase,view.axis);
 qhandle_t shader=trap->R_RegisterShader("gfx/jar/portal_gun_frame");
 if(shader){
  PortalGunQuad(&view,shader,-w-edge,-w,-h-edge,h+edge,color);
  PortalGunQuad(&view,shader,w,w+edge,-h-edge,h+edge,color);
  PortalGunQuad(&view,shader,-w,w,-h-edge,-h,color);
  PortalGunQuad(&view,shader,-w,w,h,h+edge,color);
  // One tick for primary and two for alternate, independent of color.
  if(state->bolt2==JAR_MP_PORTALGUN_BLUE)
   PortalGunQuad(&view,shader,-3,3,h+edge,h+edge+5,color);
  else for(int side=-1;side<=1;side+=2)
   PortalGunQuad(&view,shader,side*7-3,side*7+3,h+edge,h+edge+5,color);
 }
 if(state->otherEntityNum>=MAX_CLIENTS&&state->otherEntityNum<ENTITYNUM_WORLD&&trap->R_AddPortalToScene){
  view.mirror=JAR_PORTABLE_LINKED;
  VectorCopy(state->origin2,view.cameraOrigin);
  AnglesToAxis(state->angles2,view.cameraAxis);
  trap->R_AddPortalToScene(&view);
 }else if(shader){
  const byte closed[]={color[0]/6,color[1]/6,color[2]/6,255};
  PortalGunQuad(&view,shader,-w,w,-h,h,closed);
 }
}

// Submit the authoritative portal pose and its separately linked camera view.
static void PortalDraw(const centity_t* cent) {
 const entityState_t* state=&cent->currentState;
 jarPortablePortalView_t view={0};
 view.width=state->speed;
 view.height=state->eventParm;
 if(!JAR_MP_PortalSizeValid(view.width,view.height))return;
 VectorCopy(cent->lerpOrigin,view.origin);
 AnglesToAxis(cent->lerpAngles,view.axis);
 if(state->time==JAR_PORTAL_VIEW_CAMERA||state->time==JAR_PORTAL_VIEW_MIRROR){
  view.mirror=state->time==JAR_PORTAL_VIEW_MIRROR;
  VectorCopy(view.mirror?cent->lerpOrigin:state->origin,view.cameraOrigin);
  AnglesToAxis(view.mirror?cent->lerpAngles:state->angles,view.cameraAxis);
  if(trap->R_AddPortalToScene)trap->R_AddPortalToScene(&view);
  return;
 }
 const qhandle_t shader=trap->R_RegisterShader(JAR_MP_PORTAL_INACTIVE_SHADER);
 polyVert_t verts[4]={0};
 const int x[]={-1,-1,1,1}, y[]={-1,1,1,-1};
 for(int i=0;i<4;++i){
  VectorMA(view.origin,x[i]*view.width*.5f,view.axis[1],verts[i].xyz);
  VectorMA(verts[i].xyz,y[i]*view.height*.5f,view.axis[2],verts[i].xyz);
  memset(verts[i].modulate,255,4);
 }
 if(shader)trap->R_AddPolysToScene(shader,4,verts,1);
}
