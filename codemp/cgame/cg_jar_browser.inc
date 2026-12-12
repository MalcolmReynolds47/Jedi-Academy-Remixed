// Local MP browser state. Only stock catalog IDs cross the network. GPL-2.0-only.
#include "../../shared/qcommon/jar_vehicle_variants.h"
enum { BROWSER_TAB, BROWSER_ALL, BROWSER_FAVORITES, BROWSER_RECENT };
typedef struct { char title[80],detail[48],search[80]; } cardFace_t;
static cardFace_t faces[JAR_MP_CATALOG_COUNT];
static int shortlist[JAR_MP_CATALOG_COUNT],browserMode,cachedMode,cachedTab;
static char cachedQuery[sizeof(searchText)];
static unsigned favorites[64],recent[12];
static const char*const filterNames[]={"All tabs","Favorites","Recent"};
static void ShortText(char*text,float scale,int width){
 int n=(int)strlen(text);
 if(!trap->R_Font_StrLenPixels)return;
 // Preserve the variant suffix. The full identifier stays available on hover.
 while(n>8&&trap->R_Font_StrLenPixels(text,jarMenuFont,scale)>width){
  int middle=n/2;
  memmove(text+middle-1,text+middle,n-middle+1);
  memcpy(text+middle-2,"...",3);
  --n;
 }
}
static void Friendly(char *s){
 for(char *p=s;*p;++p)if(*p=='_')*p=' ';
 if(*s>='a'&&*s<='z')*s+='A'-'a';
}
// The cached label and its measured cut-off must use the same font size.
static float CardTitleSize(void){return largeCards?.84f:.66f;}
static float CardDetailSize(void){return largeCards?.68f:.55f;}
static float IconWidth(float height){
 if(cgs.screenXScale<=0||cgs.screenYScale<=0)return height;
 return height*fminf(cgs.screenXScale,cgs.screenYScale)/cgs.screenXScale;
}
static void MakeFaces(void){
 memset(faces,0,sizeof(faces));
 for(unsigned i=0;i<JAR_MP_CATALOG_COUNT;++i){
  const jarMPEntry_t*entry=&jarMPCatalog[i];if(!JAR_MPCatalogVisible(entry))continue;
  cardFace_t*f=&faces[i];char path[128];
  Q_strncpyz(path,JAR_MPCatalogName(entry),sizeof(path));
  char*slash=strrchr(path,'/');
  if(slash&&!strcmp(slash+1,"model.glm")){*slash=0;slash=strrchr(path,'/');}
  char *base=slash?slash+1:path;
  if(slash){
   *slash=0;
   char *folder=strrchr(path,'/');
   Q_strncpyz(f->detail,folder?folder+1:path,sizeof(f->detail));
   char*ext=strrchr(base,'.');if(ext)*ext=0;
  }
  if(!strncmp(base,"weapon_",7))base+=7;
  if(!strcmp(base,"physgun"))base="Physgun";
  if(!strcmp(base,"toolgun"))base="Toolgun";
  if(!strncmp(base,"cultist_saber_",14)){
   Q_strncpyz(f->detail,base+14,sizeof(f->detail));
   base="Saber Cultist";
  }
  if(!*f->detail)Q_strncpyz(f->detail,jarMenuTabs[entry->tab],sizeof(f->detail));
  Q_strncpyz(f->title,base,sizeof(f->title));
  Friendly(f->title);Friendly(f->detail);
  Q_strncpyz(f->search,f->title,sizeof(f->search));
  ShortText(f->title,CardTitleSize(),largeCards?107:68);ShortText(f->detail,CardDetailSize(),largeCards?107:68);
 }
 // Resolve identical basenames and font-dependent elisions once, outside the draw loop.
 for(unsigned i=0;i<JAR_MP_CATALOG_COUNT;++i){
  if(!*faces[i].title)continue;
  for(unsigned j=0;j<i;++j){
   if(!Q_stricmp(faces[i].title,faces[j].title)&&!Q_stricmp(faces[i].detail,faces[j].detail)){
    Com_sprintf(faces[i].detail,sizeof(faces[i].detail),"#%u",jarMPCatalog[i].id);
    break;
   }
  }
 }
}
static void ReadList(const char*key,unsigned*list,int count){
 char text[768];memset(list,0,count*sizeof(unsigned));
 trap->Cvar_Register(NULL,key,"",CVAR_ARCHIVE);
 trap->Cvar_VariableStringBuffer(key,text,sizeof(text));
 for(char *p=text;*p&&count>0;){
  char *end;unsigned long id=strtoul(p,&end,10);
  if(end==p||(*end&&*end!=','))break;
  if(id){*list++=(unsigned)id;--count;}
  p=*end?end+1:end;
 }
}
static int InList(const unsigned*list,int count,unsigned id){
 for(int i=0;i<count&&list[i];++i)if(list[i]==id)return i;
 return -1;
}
static void RememberCard(int index,qboolean favorite){
 unsigned*list=favorite?favorites:recent;
 int count=favorite?ARRAY_LEN(favorites):ARRAY_LEN(recent);
 unsigned id=jarMPCatalog[index].id;
 int old=InList(list,count,id);
 if(old>=0){memmove(list+old,list+old+1,(count-old-1)*sizeof(*list));list[count-1]=0;}
 if(!favorite||old<0){
  if(favorite&&list[count-1]){MenuStatus("Favorites full. Unstar an item first.");return;}
  memmove(list+1,list,(count-1)*sizeof(*list));list[0]=id;
 }
 char value[768]="";
 for(int i=0;i<count&&list[i];++i){
  size_t offset=strlen(value);
  Com_sprintf(value+offset,sizeof(value)-offset,"%s%u",i?",":"",list[i]);
 }
 trap->Cvar_Set(favorite?"jar_mpFavorites":"jar_mpRecent",value);
 if(favorite)MenuStatus(old<0?"Added to favorites.":"Removed from favorites.");
 if(browserMode>=BROWSER_FAVORITES)cachedTab=-1;
}
static void BrowserInit(void){
 char value[16];trap->Cvar_Register(NULL,"jar_mpLargeCards","0",CVAR_ARCHIVE);
 trap->Cvar_VariableStringBuffer("jar_mpLargeCards",value,sizeof(value));largeCards=atoi(value)!=0;
 trap->Cvar_Register(NULL,"jar_mpHullGuide","0",CVAR_ARCHIVE);
 trap->Cvar_VariableStringBuffer("jar_mpHullGuide",value,sizeof(value));hullGuide=atoi(value)!=0;
 cachedTab=-1;browserMode=BROWSER_TAB;
 ReadList("jar_mpFavorites",favorites,ARRAY_LEN(favorites));
 ReadList("jar_mpRecent",recent,ARRAY_LEN(recent));
 MakeFaces();
}
static void Cards(void){
 if(cachedTab!=tab||cachedMode!=browserMode||strcmp(cachedQuery,searchText)){
  cachedMode=browserMode;cachedTab=tab;
  Q_strncpyz(cachedQuery,searchText,sizeof(cachedQuery));
  total=0;
  for(unsigned k=0;k<JAR_MP_CATALOG_COUNT;++k){
   int i=cardOrder[k];const jarMPEntry_t*e=&jarMPCatalog[i];
   if(!JAR_MPCatalogVisible(e)||(browserMode==BROWSER_TAB&&e->tab!=tab))continue;
   if(browserMode==BROWSER_FAVORITES&&InList(favorites,ARRAY_LEN(favorites),e->id)<0)continue;
   if(!JAR_MenuMatches(JAR_MPCatalogName(e),searchText)&&!JAR_MenuMatches(e->name,searchText)&&
      !JAR_MenuMatches(faces[i].search,searchText)&&
      !(e->kind==4&&JAR_MenuMatches(JAR_MPCatalogPickupClass(e),searchText)))continue;
   int at=total;
   if(browserMode==BROWSER_RECENT){
    int order=InList(recent,ARRAY_LEN(recent),e->id);if(order<0)continue;
    while(at>0&&InList(recent,ARRAY_LEN(recent),jarMPCatalog[shortlist[at-1]].id)>order){
     shortlist[at]=shortlist[at-1];--at;
    }
   }
   shortlist[at]=i;++total;
  }
 }
 if(page<0)page=0;
 if(page>(total?total-1:0)/PageSize())page=(total?total-1:0)/PageSize();
 cardCount=total-page*PageSize();
 if(cardCount>PageSize())cardCount=PageSize();
 memcpy(cards,shortlist+page*PageSize(),cardCount*sizeof(cards[0]));
}
static qboolean FilterHit(int n){
 int x=26+80*n;
 return cursorX>=x&&cursorX<x+74&&cursorY>=386&&cursorY<405;
}
static qboolean StarHit(int slot){
 jarMenuRect_t r=BrowserRect(JM_CARD,slot);
 return cursorX>=r.x+r.w-16&&cursorY<r.y+16;
}
static void CardText(int x,int y,const char*text,float size,qboolean active){
 vec4_t normal={JAR_MENU_TEXT_COLOR},accent={JAR_MENU_FOCUS_COLOR};
 trap->R_Font_DrawString(x,y,text,active?accent:normal,jarMenuFont|STYLE_DROPSHADOW,-1,size);
}
static void PreviewLabel(int y,const char*text,float size,qboolean active){
 int width=trap->R_Font_StrLenPixels?trap->R_Font_StrLenPixels(text,jarMenuFont,size):0;
 CardText(393,y,text,width>214?size*214.f/width:size,active);
}
static qboolean Thumbnail(int,const jarMPEntry_t*,jarMenuRect_t);
// Several retail dispenser images are yellow development labels. Keep the
// real item art, and use stock HUD symbols for logic with no visible model.
static qboolean PlaceholderArt(const jarMPEntry_t*e){
 return !strcmp(e->icon,"gfx/hud/i_icon_ammodisp")||!strcmp(e->icon,"gfx/hud/i_icon_healthdisp");
}
static const char*CardIcon(const jarMPEntry_t*e){
 if(!PlaceholderArt(e))return e->icon;
 const char*n=e->name;
 if(e->tab==0||!strcmp(n,"trigger_location"))return "gfx/menus/radar/bracket";
 if(strstr(n,"health"))return "gfx/hud/i_icon_medkit";
 if(strstr(n,"ammo"))return "gfx/hud/power_cell";
 if(strstr(n,"shield"))return "gfx/mp/large_shield";
 if(strstr(n,"location")||strstr(n,"position")||strstr(n,"info_null")||strstr(n,"info_notnull"))
  return "gfx/hud/objective_circle";
 if(strstr(n,"speaker")||strstr(n,"music"))return "gfx/mp/voice_icon";
 if(strstr(n,"print"))return "gfx/mp/chat_icon";
 if(strstr(n,"player_"))return "gfx/mp/pduel_icon_lone";
 if(strstr(n,"teleport"))return "gfx/mp/new_f_icon_speed";
 if(strstr(n,"push")||strstr(n,"friction"))return "gfx/mp/new_f_icon_push";
 if(strstr(n,"gravity")||strstr(n,"trigger_space"))return "gfx/mp/new_f_icon_jump";
 if(strstr(n,"visible")||strstr(n,"cubemap"))return "gfx/mp/new_f_icon_sight";
 if(strstr(n,"laser")||strstr(n,"shooter"))return "gfx/menus/radar/ls_reticle";
 if(strstr(n,"kill")||strstr(n,"hurt"))return "gfx/mp/new_f_icon_dk_drain";
 if(strstr(n,"light")||strstr(n,"fx_runner"))return "gfx/mp/new_f_icon_dk_l1";
 if(strstr(n,"give"))return "gfx/hud/i_icon_goodie_key";
 if(strstr(n,"activate"))return "gfx/hud/i_icon_security_key";
 if(strstr(n,"trigger"))return "gfx/hud/useablehint";
 return "gfx/hud/useablehint_circle";
}
static int DrawCards(void){
 vec4_t select={.09f,.26f,.34f,1},mark=JAR_UI_ACCENT,field=JAR_UI_PANEL;
 int hovered=-1;
 Cards();
 for(int n=0;n<3;++n){
  qboolean current=browserMode==n+1;
  CG_FillRect(26+n*80,386,74,19,current?select:field);
  if(current)CG_FillRect(26+n*80,403,74,2,mark);
  CardText(30+n*80,389,filterNames[n],.71f,current||FilterHit(n));
 }
 if(!total){
  CardText(26,149,*searchText?"No matches. Click X to clear.":browserMode==BROWSER_FAVORITES?"Click + on a card to save it.":"No recent items yet.",.66f,qfalse);
 }
 for(int i=0;i<cardCount;++i){
  int index=cards[i];const jarMPEntry_t*e=&jarMPCatalog[index];
  jarMenuRect_t r=BrowserRect(JM_CARD,i);
  qboolean hit=Hit(JM_CARD,i),star=InList(favorites,ARRAY_LEN(favorites),e->id)>=0;
  Widget(JM_CARD,i,NULL,hit);
  if(hit){hovered=index;CG_FillRect(r.x,r.y,r.w,r.h,select);CG_FillRect(r.x,r.y,2,r.h,mark);}
  if(!Thumbnail(i,e,r)){
   const float height=largeCards?36:24,width=IconWidth(height);
   CG_DrawPic(r.x+(r.w-width)*.5f,r.y+2,width,height,trap->R_RegisterShaderNoMip(CardIcon(e)));
  }
  CardText(r.x+r.w-13,r.y+1,star?"*":"+",.8f,star||(hit&&StarHit(i)));
  CardText(r.x+3,r.y+(largeCards?38:26),faces[index].title,CardTitleSize(),hit);
  vec4_t detail={.72f,.82f,.9f,1};
  trap->R_Font_DrawString((int)r.x+3,(int)r.y+(largeCards?55:40),faces[index].detail,
                          detail,jarMenuFont|STYLE_DROPSHADOW,-1,CardDetailSize());
 }
 return hovered;
}

// A single delayed scene for the hovered item. Never register the whole catalog.
static int previewEntry=-1,previewAfter;
static jarPropView_t preview,thumbnails[JAR_MENU_CARDS];
static vec3_t thumbOrigins[JAR_MENU_CARDS];
static vec3_t previewOrigin;
static void BrowserClearPreview(void){
 for(int i=0;i<JAR_MENU_CARDS;++i)PropViewClear(&thumbnails[i]);
 PropViewClear(&preview);previewEntry=-1;
}
// Reuse the retail palette without registering a live vehicle on hover.
// The two named retail definitions supply fixed skins outside that palette.
static const char *PreviewSkin(const jarMPEntry_t *e){
 if(e->kind!=3)return NULL;
 const jarVehicleVariant_t *variant=JAR_VehicleVariant(e->name);
 if(variant)return variant->skin;
 if(!Q_stricmp(e->name,"swoop_mp2"))return "blue";
 if(!Q_stricmp(e->name,"wildtauntaun"))return "wild";
 return NULL;
}
static void ApplyPreviewSkin(const jarMPEntry_t *e,void *ghoul){
 const char *choice=PreviewSkin(e);
 qboolean skinless=trap->G2API_SkinlessModel(ghoul,0);
 if(!choice&&!skinless)return;
 char path[MAX_QPATH];
 Q_strncpyz(path,e->model,sizeof(path));
 char *file=strrchr(path,'/');
 if(!file)return;
 ++file;
 int available=sizeof(path)-(int)(file-path);
 Com_sprintf(file,available,"model_%s.skin",choice?choice:"default");
 qhandle_t handle=trap->R_RegisterSkin(path);
 if(handle<=0&&choice&&skinless){
  Q_strncpyz(file,"model_default.skin",available);
  handle=trap->R_RegisterSkin(path);
 }
 if(handle>0)trap->G2API_SetSkin(ghoul,0,handle,handle);
}
static void PreparePreview(const jarMPEntry_t*e,jarPropView_t*view,vec3_t origin){
 const char *ext=strrchr(e->model,'.');
 vec3_t low,high,center,half,angles={18,145,0},axis[3];
 view->failed=1;
 if(!ext||!trap->R_RenderScene||!trap->R_RegisterModel)return;
 char enabled[12];
 trap->Cvar_VariableStringBuffer("cg_draw3DIcons",enabled,sizeof(enabled));if(!atoi(enabled))return;
 trap->Cvar_VariableStringBuffer("cg_drawIcons",enabled,sizeof(enabled));if(!atoi(enabled))return;
 if(!Q_stricmp(ext,".glm")){
  int frames;
  if(!trap->G2API_InitGhoul2Model||!trap->JAR_GhoulPoseBounds||
     trap->G2API_InitGhoul2Model(&view->ghoul,e->model,0,0,0,0,0)<0||!view->ghoul)return;
  ApplyPreviewSkin(e,view->ghoul);
  if(!trap->JAR_GhoulPoseBounds(view->ghoul,0,&frames,low,high))return;
 }else if(!Q_stricmp(ext,".md3")&&trap->R_ModelBounds){
  view->model=trap->R_RegisterModel(e->model);
  if(!view->model)return;
  trap->R_ModelBounds(view->model,low,high);
 }else return;
 for(int j=0;j<3;++j){
  if(!isfinite(low[j])||!isfinite(high[j])||low[j]>high[j]||fabsf(low[j])>8192||fabsf(high[j])>8192)return;
  center[j]=(high[j]+low[j])*.5f;half[j]=(high[j]-low[j])*.5f;
 }
 view->radius=VectorLength(half);
 if(view->radius<.5f)return;
 AnglesToAxis(angles,axis);
 VectorSet(origin,view->radius*4.25f+3,0,0);
 for(int j=0;j<3;++j)VectorMA(origin,-center[j],axis[j],origin);
 view->failed=0;
}
// Rend2 uses a bottom-left viewport when a map is loaded. Both HUDs use
// top-left virtual coordinates. Mirror only the little no-world model scenes.
static float PreviewTop(float center,float size){
 char renderer[48];trap->Cvar_VariableStringBuffer("cl_renderer",renderer,sizeof(renderer));
 if(strstr(renderer,"rend2"))center=480-center;
 return center*cgs.screenYScale-size/2;
}
// Both multiplayer renderers clip ordinary UI scenes at 2048 units.
// The 30-degree framing puts the far edge at 5.25 radii plus 3 units.
// Scale the model and its offset together, never the world entity.
static void CardModel(const jarPropView_t *v,vec3_t origin,float x,float y,float size){
 vec3_t angles={18,145,0};
 if(v->radius<=360){
  CG_Draw3DModel(x,y,size,size,v->model,v->ghoul,(int)ceilf(v->radius),0,origin,angles);
  return;
 }
 refEntity_t ent={0};
 refdef_t scene={0};
 const float scale=360.f/v->radius;
 ent.hModel=v->model;
 ent.ghoul2=v->ghoul;
 ent.radius=ceilf(v->radius);
 ent.renderfx=RF_NOSHADOW;
 AnglesToAxis(angles,ent.axis);
 VectorScale(origin,scale,ent.origin);
 VectorSet(ent.modelScale,scale,scale,scale);
 ScaleModelAxis(&ent);
 scene.rdflags=RDF_NOWORLDMODEL;
 AxisClear(scene.viewaxis);
 scene.fov_x=scene.fov_y=30;
 scene.x=(int)x;scene.y=(int)y;
 scene.width=scene.height=(int)size;
 scene.time=cg.time;
 trap->R_ClearScene();
 trap->R_AddRefEntityToScene(&ent);
 trap->R_RenderScene(&scene);
}
static qboolean Thumbnail(int slot,const jarMPEntry_t*e,jarMenuRect_t r){
 // Keep only the current page. Repeated frames reuse the model and pose bounds.
 jarPropView_t*v=&thumbnails[slot];
 if(v->identity!=(int)e->id){
  PropViewClear(v);
  v->identity=(int)e->id;
  v->failed=1;
  if(!JAR_MPCatalogLogicMarker(e)&&(e->tab==0||!strcmp(e->icon,"jar/icons/r2")||e->tab==4||
     (e->tab==3&&PlaceholderArt(e))))
   PreparePreview(e,v,thumbOrigins[slot]);
 }
 if(v->failed)return qfalse;
 float size=(largeCards?38:26)*fminf(cgs.screenXScale,cgs.screenYScale);
 CardModel(v,thumbOrigins[slot],(r.x+r.w/2)*cgs.screenXScale-size/2,PreviewTop(r.y+(largeCards?20:14),size),size);
 return qtrue;
}
static const char*CardPurpose(const jarMPEntry_t*e){
 if(e->kind==3)return "Aim across a clear area for the full hull.";
 switch(e->id){
  case 3013:return "Stops while watched. Still takes damage.";
  case 68680024:return "Chain a shock between nearby targets.";
  case 68847860:return "Move objects, vault or grapple.";
  case 70695701:return "Carry heavy bolts and impact shells.";
  case 70880082:return "Bank shots around corners.";
  case 72961300:return "Choose impact or skipping shells.";
  case 74473034:return "Set short or long airbursts.";
  case 77104763:return "Swap rapid pulses for twin bolts.";
  case 79400838:return "Spread bolts or cross them at range.";
  default:return NULL;
 }
}
static void DrawPreview(int index){
 if(index!=previewEntry){
  PropViewClear(&preview);previewEntry=index;previewAfter=cg.time+150;
 }
 if(index<0||cg.time<previewAfter)return;
 const jarMPEntry_t*e=&jarMPCatalog[index];
 if(!preview.identity){
  preview.identity=1;
  if(e->tab==5||JAR_MPCatalogLogicMarker(e))preview.failed=1;
  else PreparePreview(e,&preview,previewOrigin);
 }
 vec4_t field=JAR_UI_PANEL;
 CG_FillRect(384,106,233,261,field);
 char title[80];Q_strncpyz(title,faces[index].search,sizeof(title));ShortText(title,.91f,214);
 PreviewLabel(113,title,.91f,qtrue);
 PreviewLabel(136,!Q_stricmp(jarMenuTabs[e->tab],faces[index].detail)?faces[index].detail:va("%s  /  %s",jarMenuTabs[e->tab],faces[index].detail),.67f,qfalse);
 if(preview.failed){
  const float width=IconWidth(122);
  CG_DrawPic(500-width*.5f,159,width,122,trap->R_RegisterShaderNoMip(CardIcon(e)));
 }
 else {
  float size=131*fminf(cgs.screenXScale,cgs.screenYScale);
  CardModel(&preview,previewOrigin,500*cgs.screenXScale-size/2,PreviewTop(220,size),size);
 }
 const char*purpose=CardPurpose(e);
 if(purpose)PreviewLabel(289,purpose,.68f,qtrue);
 PreviewLabel(309,e->tab==2?"Left: Equip    Right: Place pickup":"Left: Spawn at crosshair",.74f,qfalse);
 PreviewLabel(332,InList(favorites,ARRAY_LEN(favorites),e->id)>=0?"Click * to remove from favorites":"Click + to add to favorites",.66f,qfalse);
}
