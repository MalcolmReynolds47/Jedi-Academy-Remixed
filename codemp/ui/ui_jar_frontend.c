// JA:R MP menus use native widgets, input, server browser and video/audio flows.
#include "ui_local.h"
#include "qcommon/jar_release.h"
#define JAR_BUILD_LABEL "JA:R " JAR_RELEASE_STRING "   /   Protocol 1053"
#include "ui_jar_frontend.h"
#include "qcommon/jar_host_port.h"
#include "../qcommon/jar_mp_host_policy.h"
#include "../qcommon/jar_mp_menu_font.h"
#include "qcommon/jar_ui_palette.h"
#include "qcommon/jar_ui_cursor.h"
#include "qcommon/jar_console_style.h"
#include "qcommon/jar_interface_choices.h"
#include "qcommon/jar_classic_graphics.h"
#include "qcommon/jar_display.h"
#include "qcommon/jar_effect_choices.h"
#include "qcommon/jar_combat.h"
#include "game/jar_saber_rgb.h"
#include <math.h>
#include <stdlib.h>
#include <ctype.h>
static const vec4_t jarBackground=JAR_UI_BACKGROUND,jarPanel=JAR_UI_PANEL,jarEdge=JAR_UI_EDGE,jarText=JAR_UI_TEXT,jarMuted=JAR_UI_MUTED,jarAccent=JAR_UI_ACCENT;
static char jarReturn[64]="main",jarStatus[192],controlsReturn[64];
static const char *sessionReturn;
static int jarFont;static qhandle_t jarCursor;
// Only replace known frame artwork. Informative images (Siege objectives,
// Force/weapon icons, gamma ramps and map previews) keep their native shader.
static const char*chromeShaders[]={
 "gfx/menus/main_background","gfx/menus/main_centerblue","gfx/menus/main_centerwindow","gfx/menus/main_leftwindow","gfx/menus/main_rightwindow","gfx/menus/main_ring",
 "gfx/menus/menu_side_text","gfx/menus/menu_side_text_right","gfx/menus/menu_boxes_left","gfx/menus/menu_boxes_right","gfx/menus/menu_top_mp","gfx/menus/menu_box_ingame","gfx/menus/menu_boxred",
 "gfx/menus/menu_blendbox","gfx/menus/menu_blendbox2","gfx/menus/menu_blendbox3","gfx/menus/menu_blendbox_extended","gfx/menus/menu_blendboxr","gfx/menus/menu_buttonback",
 "gfx/menus/charmenu_bottom","gfx/menus/sabermenu_box","gfx/menus/sabermenu_box_bottom","gfx/menus/sabermenu_box_middle","gfx/menus/sabermenu_box_top"
};
static qhandle_t chromeHandles[ARRAY_LEN(chromeShaders)];
static qboolean Chrome(qhandle_t shader){if(shader)for(int n=0;n<ARRAY_LEN(chromeHandles);++n)if(shader==chromeHandles[n])return qtrue;return qfalse;}
extern void UI_LoadNonIngame(void);
static void Color(const float*from,float*to){memcpy(to,from,sizeof(vec4_t));}
int UI_JAR_Font(void){return JAR_MenuFontHandle(jarFont?jarFont:uiInfo.uiDC.Assets.qhMediumFont);}
static void Rect(itemDef_t*i,float x,float y,float w,float h){if(!i)return;i->window.rectClient=(rectDef_t){x,y,w,h};memset(&i->textRect,0,sizeof(i->textRect));}
static void Button(itemDef_t*i){if(!i)return;i->window.style=WINDOW_STYLE_FILLED;i->window.flags|=WINDOW_BACKCOLORSET;Color(jarPanel,i->window.backColor);Color(jarEdge,i->window.borderColor);i->window.border=WINDOW_BORDER_FULL;i->window.borderSize=1;i->textalignment=ITEM_ALIGN_LEFT;i->textalignx=10;i->textaligny=7;}
static itemDef_t*Add(menuDef_t*m,const char*name,const char*text,float x,float y,float w,float h,const char*action){
 if(!m)return NULL;itemDef_t*i=Menu_FindItemByName(m,name);if(i)return i;if(m->itemCount>=MAX_MENUITEMS)return NULL;
 i=UI_Alloc(sizeof(*i));if(!i)return NULL;Item_Init(i);i->parent=m;i->window.name=String_Alloc(name);i->window.flags=WINDOW_VISIBLE|WINDOW_FORECOLORSET;i->type=action?ITEM_TYPE_BUTTON:ITEM_TYPE_TEXT;i->text=text?String_Alloc(text):NULL;i->iMenuFont=5;i->textscale=.8f;i->textStyle=ITEM_TEXTSTYLE_SHADOWED;i->textaligny=2;i->action=action?String_Alloc(action):NULL;Color(jarText,i->window.foreColor);Rect(i,x,y,w,h);if(action)Button(i);else i->window.flags|=WINDOW_DECORATION;m->items[m->itemCount++]=i;return i;
}
static void Scale(itemDef_t*i,float scale){if(i)i->textscale=scale;}
static void Line(menuDef_t*m,const char*name,float y){itemDef_t*i=Add(m,name,NULL,32,y,576,1,NULL);if(i){i->window.style=WINDOW_STYLE_FILLED;i->window.flags|=WINDOW_BACKCOLORSET;Color(jarEdge,i->window.backColor);}}
static void Base(menuDef_t*m){
 m->window.style=WINDOW_STYLE_FILLED;m->window.background=0;m->window.flags|=WINDOW_BACKCOLORSET;Color(jarBackground,m->window.backColor);Color(jarAccent,m->focusColor);Color(jarMuted,m->descColor);m->appearanceIncrement=0;
 for(int n=0;n<m->itemCount;++n){itemDef_t*i=m->items[n];if(i->type==ITEM_TYPE_MODEL)continue;
  if((i->window.flags&WINDOW_DECORATION)&&i->window.name&&strstr(i->window.name,"_undertext"))i->text=NULL;
  if(!i->window.ownerDraw&&Chrome(i->window.background)){i->window.background=0;i->window.style=WINDOW_STYLE_FILLED;i->window.flags|=WINDOW_BACKCOLORSET;Color(jarPanel,i->window.backColor);i->window.border=WINDOW_BORDER_NONE;}
  if(i->text||i->cvar||i->type==ITEM_TYPE_MULTI){i->iMenuFont=5;Color(jarText,i->window.foreColor);if(i->textscale>.8f)i->textscale=.8f;i->window.flags|=WINDOW_FORECOLORSET;i->textStyle=ITEM_TEXTSTYLE_SHADOWED;}
  Color(jarEdge,i->window.borderColor);Color(jarAccent,i->window.outlineColor);
 }
}
static menuDef_t*Page(const char*name,const char*title,const char*subtitle){
 menuDef_t*m=Menu_CreateJAR(name);if(!m||m->itemCount)return m;m->fullScreen=qtrue;Base(m);m->window.rect=(rectDef_t){0,0,640,480};
 itemDef_t*i=Add(m,"jarTitle",title,32,30,576,36,NULL);if(i)i->textscale=1.5f;i=Add(m,"jarSubtitle",subtitle,34,74,572,22,NULL);if(i){i->textscale=.75f;Color(jarMuted,i->window.foreColor);}Line(m,"jarHeader",108);Line(m,"jarFooter",430);
 m->descX=32;m->descY=412;m->descScale=.65f;m->descAlignment=ITEM_ALIGN_LEFT;m->onESC=String_Alloc("uiScript jarBack ;");return m;
}
static itemDef_t*Field(menuDef_t*m,const char*id,const char*label,const char*cvar,float y,int maxChars,qboolean number){
 itemDef_t*i=Add(m,id,label,32,y,330,28," ");if(!i)return NULL;i->type=number?ITEM_TYPE_NUMERICFIELD:ITEM_TYPE_EDITFIELD;i->cvar=String_Alloc(cvar);i->typeData.edit=UI_Alloc(sizeof(editFieldDef_t));if(!i->typeData.edit)return NULL;memset(i->typeData.edit,0,sizeof(editFieldDef_t));i->typeData.edit->maxChars=maxChars;i->typeData.edit->maxPaintChars=maxChars>26?26:maxChars;i->textscale=.7f;return i;
}
static void Toggle(menuDef_t*m,const char*id,const char*label,const char*cvar,float x,float y,float w){itemDef_t*i=Add(m,id,label,x,y,w,30," ");if(i){i->type=ITEM_TYPE_YESNO;i->cvar=String_Alloc(cvar);i->textscale=.7f;}}
typedef struct {const char*label,*value;} jarMenuChoice_t;
static void Choice(menuDef_t*m,const char*id,const char*label,const char*cvar,float y,const jarMenuChoice_t*choices,int count){
 if(count<1||count>MAX_MULTI_CVARS)return;multiDef_t*multi=UI_Alloc(sizeof(*multi));if(!multi)return;itemDef_t*i=Add(m,id,label,32,y,480,30," ");if(!i)return;
 memset(multi,0,sizeof(*multi));multi->count=count;multi->strDef=qtrue;for(int n=0;n<count;++n){multi->cvarList[n]=String_Alloc(choices[n].label);multi->cvarStr[n]=String_Alloc(choices[n].value);}
 i->type=ITEM_TYPE_MULTI;i->cvar=String_Alloc(cvar);i->typeData.multi=multi;i->textscale=.7f;
}
static int SettingsPage(const char*name);
static char pendingInfo[128];
static void SettingsTabs(menuDef_t*m){
 itemDef_t*subtitle=Menu_FindItemByName(m,"jarSubtitle");if(subtitle)subtitle->text=NULL;
 const char*ids[]={"camera","console","interface","graphics","textures","detail","display","effects","combat"};const char*labels[]={"Camera","Console","Interface","Graphics","Textures","Detail","Display","Effects","Combat"};
 for(int n=0;n<ARRAY_LEN(ids);++n){
  itemDef_t*item=Add(m,va("%sTab",ids[n]),labels[n],32+n*64,74,60,26,va("uiScript jarSettingsPage %s ;",ids[n]));
  if(!item)continue;
  item->textscale=.64f;item->textalignx=6;item->textaligny=5;
  if(SettingsPage(m->window.name)==n){
   Color(jarEdge,item->window.backColor);Color(jarAccent,item->window.borderColor);
   item->window.borderSize=2;
  }
 }
 itemDef_t*pending=Add(m,"pending","",280,39,328,26,NULL);
 if(pending){pending->text=pendingInfo;pending->textscale=.68f;}
}
static qboolean Active(void){uiClientState_t s={0};trap->GetClientState(&s);return s.connState==CA_ACTIVE;}
static void Open(const char*name){Menus_CloseAll();Menus_ActivateByName(name);trap->Key_SetCatcher(trap->Key_GetCatcher()|KEYCATCH_UI);}
static void Remember(void){menuDef_t*m=Menu_GetFocused();if(m&&m->window.name&&(!Q_stricmp(m->window.name,"jarMPPause")||Q_stricmpn(m->window.name,"jarMP",5)))Q_strncpyz(jarReturn,m->window.name,sizeof(jarReturn));else if(!m)Q_strncpyz(jarReturn,Active()?"jarMPPause":"main",sizeof(jarReturn));}
static void Value(const char*name,char*out,int size){trap->Cvar_VariableStringBuffer(name,out,size);}
static qboolean Number(const char*name,float lo,float hi,qboolean integer,float*out){char b[64],*end;Value(name,b,sizeof(b));float n=strtof(b,&end);if(!b[0]||*end||!isfinite(n)||n<lo||n>hi||(integer&&n!=floorf(n)))return qfalse;*out=n;return qtrue;}

static unsigned previewStart;
static int previewMode;
static void EndPreview(qboolean back){
 if(!previewMode)return;
 int mode=previewMode;previewMode=0;
 trap->Cvar_Set("ui_jarMP_preview","0");
 if(back&&Active())Open(mode==1?"jarMPSettings":"jarMPEffects");
}
#include "ui_jar_bindings.inc"
static void LayoutControls(menuDef_t *menu)
{
 if(!menu||Menu_FindItemByName(menu,"jarControlsBack"))return;
 // Preserve the retail binding widgets' screen positions when expanding the
 // in-game popup into a standalone page.
 if(!menu->fullScreen){
  const float border=menu->window.border?menu->window.borderSize:0;
  for(int i=0;i<menu->itemCount;++i){
   menu->items[i]->window.rectClient.x+=menu->window.rect.x+border;
   menu->items[i]->window.rectClient.y+=menu->window.rect.y+border;
  }
  menu->fullScreen=qtrue;
  menu->window.border=WINDOW_BORDER_NONE;
  menu->window.flags&=~(WINDOW_OOB_CLICK|WINDOW_POPUP);
 }
 menu->onESC=String_Alloc("uiScript jarControlsBack ;");
 Add(menu,"jarControlsBack","Back",32,440,156,32,menu->onESC);
 Add(menu,"jarSandboxKeys","Sandbox controls",212,440,216,32,"uiScript jarBindings ;");
 Menu_PostParse(menu);
}

static void OpenControls(void)
{
 const qboolean active=Active();
 const char *dest=active?"ingame_controls":"controlsMenu";
 menuDef_t *parent=Menu_GetFocused();
 Q_strncpyz(controlsReturn,parent&&parent->window.name?parent->window.name:active?"jarMPPause":"main",sizeof(controlsReturn));
 // Custom menu lists can omit the standard Controls page.
 if(!Menus_FindByName(dest)){
  UI_LoadJARControls(active);
  menuDef_t *menu=Menus_FindByName(dest);
  if(!menu)return;
  Base(menu);
  LayoutControls(menu);
 }
 Open(dest);
}

#define JAR_DEFINE_GFX_CHOICES(id,name,label,initial,restart,page,choices) static const jarMenuChoice_t gfx_##id[]=choices;
JAR_CLASSIC_GRAPHICS_ROWS(JAR_DEFINE_GFX_CHOICES)
#undef JAR_DEFINE_GFX_CHOICES
static const struct{const char*name;const char*value;float low,high;int integer;const char*asset;const jarMenuChoice_t*choices;int count;int restart;} clientSettings[]={
 {"jar_cameraPreset","0",0,2,1},{"cg_fov","80",40,140,0},{"cg_thirdPersonRange","80",0,512,0},{"cg_thirdPersonVertOffset","16",-128,256,0},{"cg_thirdPerson","0",0,1,1},{"cg_fovAspectAdjust","0",0,1,1},
 {"jar_consoleStyle","0",0,3,1},{"con_opacity","1",.25f,1,0},{"con_scale","1",1,4,0},{"con_height","0.5",.25f,1,0},
 {"jar_saberExtension","1",0,1,1},{"jar_continuousFists","1",0,1,1},
 {"jar_facePreset","0",0,3,1},{"jar_faceSensitivity","1",.5f,2,0},
 {"r_cubeMapping","0",0,1,1,NULL,NULL,0,1},
 {"jar_saberPack","stock",0,0,0,"saber"},{"jar_soundPack","stock",0,0,0,"sound"},{"jar_fxPack","stock",0,0,0,"fx"},
 {"jar_fontPack","sans",0,0,0,"font"},{"jar_uiPack","up2",0,0,0,"ui"},{"r_fontSharpness","1",1,4,0},{"jar_uiMotion","1",0,1,1},{"cg_hudFiles","ui/jahud.txt",0,0,0,"hud"},
#define JAR_GFX_SETTING(id,name,label,initial,restart,page,choices) {name,initial,0,0,0,NULL,gfx_##id,ARRAY_LEN(gfx_##id),restart},
 JAR_CLASSIC_GRAPHICS_ROWS(JAR_GFX_SETTING)
#undef JAR_GFX_SETTING
};
static char originals[ARRAY_LEN(clientSettings)][64];
static const char*displayNames[]=JAR_DISPLAY_NAMES;
static char displayOriginals[5][MAX_STRING_CHARS],displayPrompt[192];
#include "ui_jar_navigation.inc"
static int DisplayState(void){char b[16];Value("ui_jarDisplayState",b,sizeof(b));return atoi(b);}
static void ReadSettings(void){
 leavePending=qfalse;
 for(int n=0;n<ARRAY_LEN(clientSettings);++n){Value(clientSettings[n].name,originals[n],sizeof(originals[n]));trap->Cvar_Set(va("ui_jarMP_%s",clientSettings[n].name),originals[n]);}
 // Engine readback preserves existing native latches; registering a display
 // cvar here would consume that pending value before a video restart.
 trap->Cmd_ExecuteText(EXEC_NOW,"jar_display_read\n");
 for(int n=0;n<5;++n)Value(va("ui_jarMP_%s",displayNames[n]),displayOriginals[n],sizeof(displayOriginals[n]));
 jarStatus[0]=0;
}
static void DisplayPages(void){
 menuDef_t*m=Menus_FindByName("jarMPDisplay");if(!m){m=Page("jarMPDisplay","JA:R SETTINGS","MULTIPLAYER");if(m){SettingsTabs(m);
  static const jarMenuChoice_t resolution[]=JAR_RESOLUTION_CHOICES,window[]=JAR_WINDOW_CHOICES,border[]=JAR_BORDER_CHOICES;
  Choice(m,"mode","Resolution: ","ui_jarMP_r_mode",130,resolution,ARRAY_LEN(resolution));
  Field(m,"width","Custom width: ","ui_jarMP_r_customwidth",170,5,qtrue);Field(m,"height","Custom height: ","ui_jarMP_r_customheight",210,5,qtrue);
  Choice(m,"window","Window mode: ","ui_jarMP_r_fullscreen",250,window,ARRAY_LEN(window));Choice(m,"border","Window border: ","ui_jarMP_r_noborder",290,border,ARRAY_LEN(border));
  Scale(Add(m,"displayHelp","Size edits choose Custom. Borderless fullscreen uses the desktop size.",32,336,576,20,NULL),.6f);
  itemDef_t*now=Add(m,"current","",384,130,220,28,NULL);if(now){now->text=displayInfo;now->textscale=.68f;}
  Scale(Add(m,"displayTrial","Display changes revert after 20 seconds unless you choose Keep.",32,358,576,20,NULL),.6f);
  itemDef_t*i=Add(m,"status","",32,386,576,24,NULL);if(i){i->text=jarStatus;i->textscale=.6f;}
  Add(m,"back","Back",32,440,156,32,"uiScript jarBack ;");Add(m,"revert","Revert",208,440,156,32,"uiScript jarSettingsRevert ;");Add(m,"apply","Try for 20 seconds",452,440,156,32,"uiScript jarApply ;");Menu_PostParse(m);
 }}
 m=Menus_FindByName("jarMPDisplayConfirm");if(!m){m=Page("jarMPDisplayConfirm","KEEP THIS DISPLAY?","DISPLAY SETTINGS");if(m){
  itemDef_t*i=Add(m,"countdown","",32,172,576,32,NULL);if(i){i->text=displayPrompt;i->textscale=.75f;}
  Scale(Add(m,"hint","Choose Keep to accept, or Restore to return to your previous display.",32,226,576,24,NULL),.65f);
  Add(m,"restore","Restore",32,440,180,32,"uiScript jarDisplayRevert ;");Add(m,"keep","Keep",428,440,180,32,"uiScript jarDisplayKeep ;");m->onESC=String_Alloc("uiScript jarDisplayRevert ;");Menu_PostParse(m);
 }}
}

static qboolean SelectionAvailable(const char*category,const char*pack){
 if(!strcmp(category,"saber")||!strcmp(category,"sound")||!strcmp(category,"fx")){
  if(!JAR_BuiltinEffectPack(category,pack))return qfalse;if(!strcmp(pack,"stock"))return qtrue;
  fileHandle_t file=0;int bytes=trap->FS_Open(va("jar/%s/%s/pack.txt",category,pack),&file,FS_READ);if(file)trap->FS_Close(file);return bytes>0&&file;
 }
 if(!strcmp(category,"hud")){
  static const jarMenuChoice_t choices[]=JAR_HUD_CHOICES;qboolean valid=qfalse;
  for(int n=0;n<ARRAY_LEN(choices);++n)if(!strcmp(pack,choices[n].value))valid=qtrue;
  if(!valid)return qfalse;
  fileHandle_t file=0;int bytes=trap->FS_Open("ui/jahud.txt",&file,FS_READ);if(file)trap->FS_Close(file);return bytes>0&&file;
 }
 if(!JAR_BuiltinInterfacePack(category,pack))return qfalse;
 if(!strcmp(pack,"stock"))return qtrue;
 const char*probes[]={"fonts/arialnb.fontdat","fonts/arialnb.tga","ui/assets/gradientbar2.tga"};
 const int font=!strcmp(category,"font");
 for(int n=font?0:2;n<(font?2:3);++n){fileHandle_t file=0;int bytes=trap->FS_Open(va("jar/%s/%s/%s",category,pack,probes[n]),&file,FS_READ);if(file)trap->FS_Close(file);if(bytes<=0||!file)return qfalse;}
 return qtrue;
}
static void CombatPage(void){
 if(Menus_FindByName("jarMPCombat"))return;menuDef_t*m=Page("jarMPCombat","JA:R SETTINGS","MULTIPLAYER");if(!m)return;SettingsTabs(m);
 static const jarMenuChoice_t extension[]=JAR_SABER_EXTENSION_CHOICES,fists[]=JAR_FIST_INPUT_CHOICES;
 Choice(m,"saberExtension","Saber extension: ","ui_jarMP_jar_saberExtension",140,extension,ARRAY_LEN(extension));
 Choice(m,"fistInput","Fist input: ","ui_jarMP_jar_continuousFists",190,fists,ARRAY_LEN(fists));
 Scale(Add(m,"extensionHelp","Quick ignites your held blades in 250 ms. Reach stays unchanged.",32,252,576,24,NULL),.6f);
 Scale(Add(m,"fistHelp","Continuous punches follow each animation. Release ends the sequence.",32,288,576,24,NULL),.6f);
 Scale(Add(m,"legacyHelp","Legacy keeps native MP timing. Kicks and grabs keep server rules.",32,324,576,24,NULL),.6f);
 itemDef_t*i=Add(m,"status","",32,382,576,24,NULL);if(i){i->text=jarStatus;i->textscale=.6f;}
 Add(m,"back","Back",32,440,156,32,"uiScript jarBack ;");Add(m,"revert","Revert",208,440,156,32,"uiScript jarSettingsRevert ;");Add(m,"apply","Apply",452,440,156,32,"uiScript jarApply ;");Menu_PostParse(m);
}
static void PreviewSettings(int mode){
 if(!Active()){Q_strncpyz(jarStatus,"Join a match to preview your character and view.",sizeof(jarStatus));return;}
 if(!Menus_FindByName("jarMPPreview"))return;
 for(int n=0;n<ARRAY_LEN(clientSettings);++n){
  const char *name=clientSettings[n].name;
  if(mode==1?n>=6:strncmp(name,"jar_face",8))continue;
  float value;
  if(!Number(va("ui_jarMP_%s",name),clientSettings[n].low,clientSettings[n].high,clientSettings[n].integer,&value)){
   ShowInvalid(n);return;
  }
 }
 previewStart=(unsigned)trap->Milliseconds();
 previewMode=mode;
 trap->Cvar_Set("ui_jarMP_preview",mode==1?"1":"2");
 Open("jarMPPreview");
}
static void PreviewSound(void){
 char pack[64],active[64];Value("ui_jarMP_jar_soundPack",pack,sizeof(pack));Value("jar_soundPack",active,sizeof(active));
 if(!SelectionAvailable("sound",pack)){Q_strncpyz(jarStatus,"Sound pack unavailable.",sizeof(jarStatus));return;}
 if(!strcmp(pack,"stock")&&*active&&strcmp(active,"stock")){
  Q_strncpyz(jarStatus,"Retail audio needs a sound restart. Apply to switch back.",sizeof(jarStatus));return;
 }
 const char *path=!strcmp(pack,"stock")?"sound/weapons/saber/saberblock2.wav":
  va("jar/sound/%s/sound/weapons/saber/saberblock2.%s",pack,!strcmp(pack,"plasma")?"wav":"mp3");
 sfxHandle_t sample=trap->S_RegisterSound(path);
 if(sample)trap->S_StartLocalSound(sample,CHAN_LOCAL);
 Q_strncpyz(jarStatus,sample?"Playing saber impact sample.":"Sample unavailable.",sizeof(jarStatus));
}
static void EffectsPage(void){
 if(Menus_FindByName("jarMPEffects"))return;menuDef_t*m=Page("jarMPEffects","JA:R SETTINGS","MULTIPLAYER");if(!m)return;SettingsTabs(m);
 static const jarMenuChoice_t face[]=JAR_FACE_PRESET_CHOICES,sensitivity[]=JAR_FACE_SENSITIVITY_CHOICES;
 Choice(m,"facePreset","Facial expressions: ","ui_jarMP_jar_facePreset",130,face,ARRAY_LEN(face));Choice(m,"faceSensitivity","Speech sensitivity: ","ui_jarMP_jar_faceSensitivity",170,sensitivity,ARRAY_LEN(sensitivity));
 static const jarMenuChoice_t sabers[]=JAR_SABER_PACK_CHOICES,sounds[]=JAR_SOUND_PACK_CHOICES,effects[]=JAR_FX_PACK_CHOICES;
 Choice(m,"saberPack","Saber blades: ","ui_jarMP_jar_saberPack",210,sabers,ARRAY_LEN(sabers));
 Choice(m,"soundPack","Saber sounds: ","ui_jarMP_jar_soundPack",250,sounds,ARRAY_LEN(sounds));
 Choice(m,"fxPack","Combat effects: ","ui_jarMP_jar_fxPack",290,effects,ARRAY_LEN(effects));
 Scale(Add(m,"faceTry","See gear",516,130,92,30,"uiScript jarTryGear ;"),.68f);
 Scale(Add(m,"soundTry","Listen",516,250,92,30,"uiScript jarTrySound ;"),.68f);
 Scale(Add(m,"effectsHelp","Face presets apply live. Stock restores native facial movement.",32,336,576,20,NULL),.65f);
 Scale(Add(m,"effectsReload","Packs reload visuals; changing saber sounds also restarts audio.",32,358,576,20,NULL),.6f);
 itemDef_t*i=Add(m,"status","",32,390,576,24,NULL);if(i){i->text=jarStatus;i->textscale=.6f;}
 Add(m,"back","Back",32,440,156,32,"uiScript jarBack ;");Add(m,"revert","Revert",208,440,156,32,"uiScript jarSettingsRevert ;");Add(m,"apply","Apply",452,440,156,32,"uiScript jarApply ;");Menu_PostParse(m);
}
static void GraphicsPages(void){
 const char*names[]={"jarMPGraphics","jarMPTextures","jarMPDetail"};const char*help[]={"MSAA and glow changes reload video on Apply.","Texture detail, anisotropy and curve changes reload video on Apply.","These choices apply live. Existing impact marks fade normally."};
 static const struct{const char*name,*label;int page;const jarMenuChoice_t*choices;int count;} entries[]={
#define JAR_GFX_ENTRY(id,name,label,initial,restart,page,choices) {name,label,page,gfx_##id,ARRAY_LEN(gfx_##id)},
 JAR_CLASSIC_GRAPHICS_ROWS(JAR_GFX_ENTRY)
#undef JAR_GFX_ENTRY
 };
 for(int page=0;page<3;++page){if(Menus_FindByName(names[page]))continue;menuDef_t*m=Page(names[page],"JA:R SETTINGS","MULTIPLAYER");if(!m)continue;SettingsTabs(m);int row=0;
  for(int n=0;n<ARRAY_LEN(entries);++n)if(entries[n].page==page){char label[80],key[96];Com_sprintf(label,sizeof(label),"%s: ",entries[n].label);Com_sprintf(key,sizeof(key),"ui_jarMP_%s",entries[n].name);Choice(m,entries[n].name,label,key,130+row++*40,entries[n].choices,entries[n].count);}
  char renderer[MAX_QPATH];Value("ui_jarRendererActive",renderer,sizeof(renderer));
  const qboolean cubemaps=!page&&!strcmp(renderer,"rdjar-mp-rend2");
  if(cubemaps){static const jarMenuChoice_t choices[]=JAR_GFX_R_DYNAMICGLOW_CHOICES;
   Choice(m,"cubemapReflections","Cubemap reflections: ","ui_jarMP_r_cubeMapping",326,choices,ARRAY_LEN(choices));
  }
  Scale(Add(m,"graphicsHelp",cubemaps?"MSAA, glow and reflection changes reload video on Apply.":help[page],32,cubemaps?362:344,576,20,NULL),.6f);
  itemDef_t*i=Add(m,"status","",32,380,576,24,NULL);if(i){i->text=jarStatus;i->textscale=.6f;}
  Add(m,"back","Back",32,440,156,32,"uiScript jarBack ;");Add(m,"revert","Revert",208,440,156,32,"uiScript jarSettingsRevert ;");Add(m,"apply","Apply",452,440,156,32,"uiScript jarApply ;");Menu_PostParse(m);
 }
}
static const struct{const char*pending;const char*name;const char*value;float low,high;} hostSettings[]={
 {"ui_jarHostPlayers","sv_maxclients","8",2,32},{"ui_jarHostShared","jar_sharedEditing","1",0,1},{"ui_jarHostCleanup","jar_cleanupDisconnect","0",0,1},{"ui_jarHostPlayerTools","jar_playerTools","1",0,1},{"ui_jarHostMapEditing","jar_mapActorEditing","1",0,1},{"ui_jarHostWorldEditing","jar_worldEditing","1",0,1},{"ui_jarHostAutoLoad","jar_worldAutoLoad","1",0,1},{"ui_jarHostAutoSave","jar_worldAutoSave","120",0,3600}
};
static const char *hostMapReturn="jarMPHost", *hostMapField="ui_jarHostMap";
#include "ui_jar_host_maps.inc"

static char hostSummary[160],hostHint[160],hostWorld[160];
static qboolean LocalSandbox(void){
 char running[12],enabled[12];
 Value("sv_running",running,sizeof(running));
 Value("jar_sandbox",enabled,sizeof(enabled));
 return Active()&&atoi(running)&&atoi(enabled);
}
#include "ui_jar_report.inc"
static void VisibleControl(menuDef_t*m,const char*name,qboolean enabled){
 itemDef_t*item=Menu_FindItemByName(m,name);
 if(!item)return;
 if(enabled)item->window.flags|=WINDOW_VISIBLE;
 else item->window.flags&=~(WINDOW_VISIBLE|WINDOW_HASFOCUS|WINDOW_MOUSEOVER);
}
#include "ui_jar_session.inc"
#include "ui_jar_manager.inc"
#include "ui_jar_worlds.inc"
static void HostOptions(menuDef_t*m){
 if(managerWaiting)Value("ui_jarManagerStatus",jarStatus,sizeof(jarStatus));
 char value[32];
 Value("ui_jarHostPersistent",value,sizeof(value));qboolean keep=atoi(value)!=0;
 Value("ui_jarHostShared",value,sizeof(value));qboolean shared=atoi(value)!=0;
 Value("ui_jarHostAutoLoad",value,sizeof(value));qboolean restore=atoi(value)!=0;
 Value("ui_jarHostCheats",value,sizeof(value));qboolean cheats=atoi(value)!=0;
 Value("ui_jarHostPort",value,sizeof(value));int port=JAR_HostPort(value);
 Value("ui_jarHostAutoSave",value,sizeof(value));int seconds=JAR_MP_AutosaveSeconds(atoi(value));
 const char*items[]={"cleanup","restore","autosave","suffix","worldEditing"};
 const char*locked[]={"forcedCleanup","forcedRestore","forcedSave","forcedSlot","forcedEditing"};
 for(int n=0;n<ARRAY_LEN(items);++n){
  qboolean edit=n==4?shared:keep;
  VisibleControl(m,items[n],edit);VisibleControl(m,locked[n],!edit);
 }
 const char *policy=!keep?"Temporary session. Your creations are removed on disconnect.":
   !seconds?"Autosave off, including on exit.":
   !restore?"Start empty. An existing save blocks autosave until you save a new copy.":
   va("Independent server. Resume this map and save every %ds.",seconds);
 Q_strncpyz(hostSummary,policy,sizeof(hostSummary));
 Com_sprintf(hostHint,sizeof(hostHint),"%s%s",port&&(port<29070||port>29073)?"Outside LAN scan. Join with address:port.  ":"LAN scan uses ports 29070-29073.  ",
             cheats?"Cheats enabled for ALL players.":"Cheats off.");
}

static void SessionInfo(menuDef_t*m){
 qboolean host=LocalSandbox();
 qboolean pause=!Q_stricmp(m->window.name,"jarMPPause");
 qboolean quit=!Q_stricmp(m->window.name,"jarMPQuit");
 itemDef_t *prompt=Menu_FindItemByName(m,"jarSubtitle");
 char map[MAX_QPATH];if(pause)SessionMap(map,sizeof(map));
 if(prompt&&!pause)prompt->text=host?(quit?"Quit and end this session for everyone?":"End this session for everyone and return to the main menu?"):
                                    (quit?"Close Jedi Academy Remixed?":"Leave this session and return to the main menu?");
 if(host){
  Value("ui_jarWorldSummary",hostWorld,sizeof(hostWorld));
  char guests[16],port[16];Value("ui_jarSessionGuests",guests,sizeof(guests));Value("net_port",port,sizeof(port));
  const int count=atoi(guests);
  const char *noun=count==1?"guest":"guests";
  if(prompt&&!pause){
   Com_sprintf(hostPrompt,sizeof(hostPrompt),"%s end this session for everyone?   /   %d %s",quit?"Quit and":"Disconnect and",count,noun);
   prompt->text=hostPrompt;
  }else if(prompt){
   Com_sprintf(pauseTitle,sizeof(pauseTitle),"%s   /   %.30s   /   UDP %d   /   %d %s",JAR_BUILD_LABEL,map,atoi(port),count,noun);
   prompt->text=pauseTitle;
  }
 }else if(prompt&&pause){
  Com_sprintf(pauseTitle,sizeof(pauseTitle),"%s   /   %s",JAR_BUILD_LABEL,map);
  prompt->text=pauseTitle;
 }
 VisibleControl(m,"worldStatus",host);
 // WorldPause owns these buttons for a managed host. Hiding and then
 // showing them on every frame drops mouse focus before a click lands.
 if(pause&&CurrentWorld()&&WorldNumber("ui_jarWorldAdmin"))return;
 char interval[16];Value("jar_worldAutoSave",interval,sizeof(interval));
 VisibleControl(m,"saveNow",host&&atoi(interval)>0);
 VisibleControl(m,"saveCopy",host&&atoi(interval)>0);
}
static void WorldActions(menuDef_t*m,qboolean pause){
 itemDef_t*line=Add(m,"worldStatus","",32,pause?389:132,576,24,NULL);
 if(line){line->text=hostWorld;line->textscale=.64f;}
 Add(m,"saveNow","Save now",32,pause?116:308,158,30,"uiScript jarSaveNow ;");
 Add(m,"saveCopy","Save new copy",208,pause?116:308,158,30,"uiScript jarSaveCopy ;");
 VisibleControl(m,"worldStatus",qfalse);
 VisibleControl(m,"saveNow",qfalse);
 VisibleControl(m,"saveCopy",qfalse);
}
static void StartSolo(void) {
 char map[MAX_QPATH],suffix[64];
 float seconds;
 if(Active())return;
 Value("ui_jarSoloMap",map,sizeof(map));
 Value("ui_jarSoloSuffix",suffix,sizeof(suffix));
 if(!UI_JAR_HostMapNameValid(map)){
  Q_strncpyz(jarStatus,"Enter a map name such as gm_construct, without .bsp.",sizeof(jarStatus));return;
 }
 if(!JAR_MP_WorldSuffix(suffix)){
  Q_strncpyz(jarStatus,"Use up to 9 letters, digits, underscores or hyphens for the world name.",sizeof(jarStatus));return;
 }
 if(!Number("ui_jarSoloSave",0,3600,qtrue,&seconds)){
  Q_strncpyz(jarStatus,"Autosave needs a whole number of seconds from 0 to 3600.",sizeof(jarStatus));return;
 }
 const jarHostMapStatus_t status=UI_JAR_InspectHostMap(trap,map,NULL,0,NULL);
 if(status!=JAR_HOST_MAP_PLAYABLE){
  Q_strncpyz(jarStatus,status==JAR_HOST_MAP_MISSING?"That map is not installed.":
             status==JAR_HOST_MAP_NO_START?"That map has no FFA player start.":
             "That map is not a readable Jedi Academy BSP.",sizeof(jarStatus));return;
 }
 trap->Cvar_Set("ui_jarLastMap",map);
 Menus_CloseAll();
 trap->Key_SetCatcher(trap->Key_GetCatcher()&~KEYCATCH_UI);
 trap->Cvar_Set("cl_paused","0");
 trap->Cmd_ExecuteText(EXEC_APPEND,va("jar_solo %s %s %d\n",map,*suffix?suffix:".",JAR_MP_AutosaveSeconds((int)seconds)));
}

static void StartHost(qboolean managed){
 managerWaiting=qfalse;
 char map[MAX_QPATH],host[128],portText[16],portStatus[8];
 float persistent,cheats,values[ARRAY_LEN(hostSettings)];
 if(Active())return;
 Value("ui_jarHostMap",map,sizeof(map));Value("ui_jarHostName",host,sizeof(host));
 Value("ui_jarHostPort",portText,sizeof(portText));
 const int port=JAR_HostPort(portText);
 if(!port){Q_strncpyz(jarStatus,"Enter a UDP port from 1 to 65535.",sizeof(jarStatus));return;}
 if(!Number("ui_jarHostCheats",0,1,qtrue,&cheats)){Q_strncpyz(jarStatus,"Choose whether to allow cheats.",sizeof(jarStatus));return;}
 if(!UI_JAR_HostMapNameValid(map)){Q_strncpyz(jarStatus,"Enter a map name such as mp/ffa3, without .bsp.",sizeof(jarStatus));return;}
 if(!host[0]||strlen(host)>48){Q_strncpyz(jarStatus,"Server name must contain 1-48 characters.",sizeof(jarStatus));return;}
 for(const char*p=host;*p;++p)if((unsigned char)*p<32||*p=='"'||*p==';'||*p=='\\'){Q_strncpyz(jarStatus,"Use a server name without quotes or command punctuation.",sizeof(jarStatus));return;}
 for(int n=0;n<ARRAY_LEN(hostSettings);++n)if(!Number(hostSettings[n].pending,hostSettings[n].low,hostSettings[n].high,qtrue,&values[n])){Q_strncpyz(jarStatus,"Check players (2-32), autosave (0-3600) and toggles.",sizeof(jarStatus));return;}
 if(!Number("ui_jarHostPersistent",0,1,qtrue,&persistent)){Q_strncpyz(jarStatus,"Choose Keep world on or off.",sizeof(jarStatus));return;}
 char suffix[64];Value("ui_jarHostSuffix",suffix,sizeof(suffix));
 if(persistent&&!JAR_MP_WorldSuffix(suffix)){Q_strncpyz(jarStatus,"Use up to 9 letters, digits, underscores or hyphens for the world name.",sizeof(jarStatus));return;}
 const jarHostMapStatus_t status=UI_JAR_InspectHostMap(trap,map,NULL,0,NULL);
 if(status!=JAR_HOST_MAP_PLAYABLE){
  const char* message=status==JAR_HOST_MAP_MISSING?"That map is not installed.":
                      status==JAR_HOST_MAP_NO_START?"That map has no FFA player start.":"That map is not a readable Jedi Academy BSP.";
  Q_strncpyz(jarStatus,message,sizeof(jarStatus));return;
 }
 if(managed){
  float idle;
  if(!Number("ui_jarIdleSeconds",0,999999,qtrue,&idle)){
   Q_strncpyz(jarStatus,"Enter the number of seconds before an empty world sleeps.",sizeof(jarStatus));return;
  }
  trap->Cvar_SetValue("jar_worldIdleSeconds",idle);
 }
 if(!managed){
 trap->Cvar_Set("ui_jarHostPortStatus","0");
 trap->Cmd_ExecuteText(EXEC_NOW,va("jar_host_port %d",port));
 Value("ui_jarHostPortStatus",portStatus,sizeof(portStatus));
 if(strcmp(portStatus,"1")){
  Com_sprintf(jarStatus,sizeof(jarStatus),"Could not open UDP port %d. Choose another port or check network settings.",port);
  return;
 }
 }
 for(int n=0;n<ARRAY_LEN(hostSettings);++n){
  if(!strcmp(hostSettings[n].name,"jar_worldAutoSave"))values[n]=JAR_MP_AutosaveSeconds((int)values[n]);
  trap->Cvar_SetValue(hostSettings[n].name,values[n]);
 }
 trap->Cvar_Set("jar_worldSuffix",persistent?suffix:"");
 if(persistent&&*suffix)trap->Cvar_Set("jar_worldLoad","");
 trap->Cvar_SetValue("jar_hostCheats",cheats);
 trap->Cvar_SetValue("ui_jarHostPort",port);
 if(values[1]==0)trap->Cvar_Set("jar_worldEditing","0");
 if(!persistent){trap->Cvar_Set("jar_cleanupDisconnect","1");trap->Cvar_Set("jar_worldAutoSave","0");trap->Cvar_Set("jar_worldAutoLoad","0");trap->Cvar_Set("jar_worldLoad","");}
 // This menu runs in the graphical client; standalone dedicated modes belong
 // to jar_server. Old archived server-type choices are deliberately ignored.
 trap->Cvar_Set("ui_jarLastMap",map);
 trap->Cvar_Set("dedicated","0");
 trap->Cvar_Set("sv_hostname",host);trap->Cvar_Set("jar_sandbox","1");trap->Cvar_Set("g_gametype","0");trap->Cvar_Set("fraglimit","0");trap->Cvar_Set("timelimit","0");trap->Cvar_Set("g_doWarmup","0");trap->Cvar_Set("ui_singlePlayerActive","0");
 if(managed){
  managerWaiting=qtrue;
  trap->Cvar_Set("ui_jarManagerStatus","Starting the independent server...");
  trap->Cmd_ExecuteText(EXEC_APPEND,va("jar_manager_start %s %d\n",map,port));
  return;
 }
 Menus_CloseAll();trap->Key_SetCatcher(trap->Key_GetCatcher()&~KEYCATCH_UI);trap->Cvar_Set("cl_paused","0");trap->Cmd_ExecuteText(EXEC_APPEND,va("map %s\n",map));
}
static void Hub(menuDef_t*m){
 if(!m||Menu_FindItemByName(m,"jarMainTitle"))return;
 itemDef_t*play=Menu_FindItemByName(m,"playbutton"),*controls=Menu_FindItemByName(m,"controlsbutton"),*setup=Menu_FindItemByName(m,"setupbutton"),*profile=Menu_FindItemByName(m,"profilebutton");
 if(!play||!controls||!setup||!profile){
  Add(m,"jarSettings","JA:R Settings",32,390,272,30,"uiScript jarOpen ;");
  if(!controls)controls=Add(m,"controlsbutton","Controls",336,390,272,30,"uiScript jarNative controls ;");
  if(controls)controls->action=String_Alloc("uiScript jarNative controls ;");
  Menu_PostParse(m);return;
 }
 Base(m);for(int n=0;n<m->itemCount;++n){itemDef_t*i=m->items[n];if(i->window.flags&WINDOW_DECORATION){i->text=NULL;i->window.background=0;i->window.cinematicName=NULL;i->window.style=WINDOW_STYLE_EMPTY;i->window.border=WINDOW_BORDER_NONE;}}
 itemDef_t*i=Add(m,"jarMainTitle","JEDI ACADEMY",32,32,576,36,NULL);if(i)i->textscale=1.5f;i=Add(m,"jarMainSubtitle","REMIXED  /  MULTIPLAYER      " JAR_BUILD_LABEL,34,72,572,22,NULL);if(i)i->textscale=.75f;
 Line(m,"jarHeader",108);Add(m,"jarPlayGroup","PLAY",32,126,272,22,NULL);Add(m,"jarSettingsGroup","CONFIGURATION",336,126,272,22,NULL);
 Rect(play,32,156,272,44);play->text=String_Alloc("Join server");Button(play);play->textscale=.8f;play->mouseEnter=play->mouseExit=NULL;
 Add(m,"jarHost","Host JA:R Sandbox",32,214,272,44,"uiScript jarHost ;");Rect(profile,32,272,272,44);profile->text=String_Alloc("Player and loadout");Button(profile);profile->textscale=.8f;profile->mouseEnter=profile->mouseExit=NULL;
 Add(m,"jarSettings","JA:R Settings",336,156,272,44,"uiScript jarOpen ;");Rect(controls,336,214,272,44);Button(controls);controls->action=String_Alloc("uiScript jarNative controls ;");controls->textscale=.8f;controls->mouseEnter=controls->mouseExit=NULL;
 Rect(setup,336,272,272,44);setup->text=String_Alloc("Video and audio");Button(setup);setup->textscale=.8f;setup->mouseEnter=setup->mouseExit=NULL;
 Add(m,"direct","Direct connect",32,330,272,40,"uiScript jarDirect ;");
 i=Add(m,"again","",336,330,272,40,"uiScript jarAgain ;");if(i){i->text=recentMap;i->textscale=.7f;}
 Add(m,"jarSolo","Solo Sandbox",32,380,272,40,"uiScript jarSolo ;");
 i=Add(m,"jarHint","Solo runs privately on this computer.",336,390,272,22,NULL);if(i)i->textscale=.6f;Line(m,"jarFooter",430);
 i=Menu_FindItemByName(m,"exitgamebutton");Rect(i,452,440,156,32);Button(i);if(i){i->textscale=.8f;i->mouseEnter=i->mouseExit=NULL;}
 const char*order[]={"playbutton","jarHost","profilebutton","direct","jarSolo","jarSettings","controlsbutton","setupbutton","again","exitgamebutton"};
 for(int n=0;n<ARRAY_LEN(order);++n){itemDef_t*item=Menu_FindItemByName(m,order[n]);if(!item)continue;int at=0;while(at<m->itemCount&&m->items[at]!=item)++at;for(int k=at;k<m->itemCount-1;++k)m->items[k]=m->items[k+1];m->items[m->itemCount-1]=item;}
 m->cursorItem=-1;Menu_PostParse(m);
}
static void PauseConfirm(const char *page, const char *title, const char *prompt,
                         const char *label, const char *action)
{
 if(Menus_FindByName(page))return;
 menuDef_t *menu=Page(page,title,prompt);
 if(!menu)return;
 menu->onESC=String_Alloc("close all ; open jarMPPause ;");
 WorldActions(menu,qfalse);
 Add(menu,"cancel","Cancel",32,220,272,44,menu->onESC);
 Add(menu,"confirm",label,336,220,272,44,action);
 Menu_PostParse(menu);
}

void UI_JAR_LoadMenus(void){
 jarFont=trap->R_RegisterFont("arialnb");jarCursor=trap->R_RegisterShaderNoMip("jar/icons/cursor");
 for(int n=0;n<ARRAY_LEN(chromeShaders);++n)chromeHandles[n]=trap->R_RegisterShaderNoMip(chromeShaders[n]);
 for(int n=0;n<ARRAY_LEN(clientSettings);++n)trap->Cvar_Register(NULL,clientSettings[n].name,clientSettings[n].value,CVAR_ARCHIVE|(!strcmp(clientSettings[n].name,"jar_continuousFists")?CVAR_USERINFO:0));
 trap->Cvar_Register(NULL,"ui_jarHostName","JA:R Sandbox",CVAR_ARCHIVE);trap->Cvar_Register(NULL,"ui_jarHostMap","mp/ffa3",CVAR_ARCHIVE);
 trap->Cvar_Register(NULL,"ui_jarHostMapSearch","",0);
 trap->Cvar_Register(NULL,"ui_jarIdleSeconds","300",CVAR_ARCHIVE);
 trap->Cvar_Register(NULL,"ui_jarWorldMap","gm_flatgrass",CVAR_ARCHIVE);
 trap->Cvar_Register(NULL,"ui_jarSoloMap","gm_construct",CVAR_ARCHIVE);
 trap->Cvar_Register(NULL,"ui_jarSoloSuffix","solo",CVAR_ARCHIVE);
 trap->Cvar_Register(NULL,"ui_jarSoloSave","120",CVAR_ARCHIVE);
 trap->Cvar_Register(NULL,"ui_jarLastMap","",CVAR_ARCHIVE);
 trap->Cvar_Register(NULL,"ui_jarModelSearch","",0);
 trap->Cvar_Register(NULL,"ui_jarJoinAddress","",0);
 trap->Cvar_Register(NULL,"ui_jarJoinPort",XSTRING(JAR_DEFAULT_HOST_PORT),0);
 for(int n=0;n<ARRAY_LEN(hostSettings);++n)trap->Cvar_Register(NULL,hostSettings[n].pending,hostSettings[n].value,CVAR_ARCHIVE);
 trap->Cvar_Register(NULL,"ui_jarHostPersistent","1",CVAR_ARCHIVE);
 trap->Cvar_Register(NULL,"ui_jarHostSuffix","",CVAR_ARCHIVE);
 char port[16];Value("net_port",port,sizeof(port));
 trap->Cvar_Register(NULL,"ui_jarHostPort",JAR_HostPort(port)?port:XSTRING(JAR_DEFAULT_HOST_PORT),CVAR_ARCHIVE);
 trap->Cvar_Register(NULL,"ui_jarHostCheats","0",CVAR_ARCHIVE);
 trap->Cvar_Register(NULL,"ui_jarHostDefaultsVersion","0",CVAR_ARCHIVE);
 char defaults[16];Value("ui_jarHostDefaultsVersion",defaults,sizeof(defaults));if(atoi(defaults)<1){trap->Cvar_Set("ui_jarHostShared","1");trap->Cvar_Set("ui_jarHostCleanup","0");trap->Cvar_Set("ui_jarHostWorldEditing","1");trap->Cvar_Set("ui_jarHostDefaultsVersion","1");}
 // Retain native widget positions, actions, feeders and conditional visibility.
 static const char*names[]={"advancedcreateserver","Connect","controlsMenu","createfavorite_popmenu","createserver","demo","error_popmenu","findplayer_popmenu","ingame","ingame_about","ingame_addbot","ingame_callvote","ingame_controls","ingame_join","ingame_leave","ingame_objectives","ingame_orders","ingame_player","ingame_player2","ingame_playerforce","ingame_saber","ingame_setup","ingame_siegeobjectives","ingame_voicechat","ingame_vote","joinserver","multiplayermenu","password_popmenu","password_request","playerMenu","playerMenu2","quickbots","quickgame","quickgame2","quitMenu","rulesMenu","rulesMenu_force","rulesMenu_games","rulesMenu_items","rulesMenu_moves","rulesMenu_weapons","saberMenu","serverinfo_popmenu","setup_menu","ingame_siegeclass","siege_popmenu","videodriverMenu","videowarningMenu"};
 for(int n=0;n<ARRAY_LEN(names);++n){menuDef_t*m=Menus_FindByName(names[n]);if(m&&!Menu_FindItemByName(m,"jarStyleMarker")){Base(m);itemDef_t*i=Add(m,"jarStyleMarker",NULL,0,0,0,0,NULL);if(i)i->window.flags=WINDOW_DECORATION;Menu_PostParse(m);}}
 SessionPages();
 ReportPage();DirectPage();ProfileLayout(Menus_FindByName("ingame_player"),qtrue);ProfileLayout(Menus_FindByName("playerMenu"),qfalse);
 LayoutControls(Menus_FindByName("controlsMenu"));
 LayoutControls(Menus_FindByName("ingame_controls"));
 menuDef_t *ingame=Menus_FindByName("ingame");
 itemDef_t *nativeControls=ingame?Menu_FindItemByName(ingame,"controls"):NULL;
 if(nativeControls)nativeControls->action=String_Alloc("uiScript jarNative controls ;");
 // Retail popup menus with no Escape script expect their parent to dismiss them.
 for(int n=0;n<Menu_Count();++n){
  menuDef_t *child=Menu_JARAt(n);
  if(child&&!Q_stricmpn(child->window.name,"ingame_",7)&&!child->onESC)
   child->onESC=String_Alloc(va("close %s ;",child->window.name));
 }
 Hub(Menus_FindByName("main"));
 GraphicsPages();DisplayPages();EffectsPage();CombatPage();
 EndPreview(qfalse);trap->Cvar_Set("ui_jarMP_preview","0");
 if(!Menus_FindByName("jarMPPreview")){
  menuDef_t *preview=Menu_CreateJAR("jarMPPreview");
  if(preview){
   Base(preview);preview->window.rect=(rectDef_t){0,0,640,480};
   preview->window.style=WINDOW_STYLE_EMPTY;preview->fullScreen=qfalse;
   preview->onESC=String_Alloc("uiScript jarEndPreview ;");
   Scale(Add(preview,"close","Preview   /   Back to settings  (Esc)",190,431,260,31,"uiScript jarEndPreview ;"),.7f);
   Menu_PostParse(preview);
  }
 }
 menuDef_t *blades=Menus_FindByName("jarMPBladeColors");
 if(!blades){
  blades=Page("jarMPBladeColors","SABER BLADE COLORS","MULTIPLAYER");
  if(blades){
   Field(blades,"primary","Right-hand RGB  ", "ui_jarBladeRGB1",158,7,qfalse);
   Field(blades,"secondary","Left-hand RGB  ", "ui_jarBladeRGB2",206,7,qfalse);
   Scale(Add(blades,"example","Enter #RRGGBB, or leave blank to use a stock color.",32,262,576,24,NULL),.65f);
   itemDef_t *status=Add(blades,"status","",32,390,576,28,NULL);
   if(status)status->text=jarStatus;
   Add(blades,"back","Back",32,440,156,32,"uiScript jarBladeBack ;");
   Add(blades,"apply","Apply",452,440,156,32,"uiScript jarApplyBladeRGB ;");
   blades->onESC=String_Alloc("uiScript jarBladeBack ;");
   Menu_PostParse(blades);
  }
 }
 menuDef_t*m=Menus_FindByName("jarMPSettings");if(!m){m=Page("jarMPSettings","JA:R SETTINGS","MULTIPLAYER  /  CAMERA AND CONTROLS");if(m){SettingsTabs(m);
 itemDef_t*mode=Add(m,"cameraPreset","Gameplay camera: ",32,128,330,28," ");if(mode){mode->type=ITEM_TYPE_MULTI;mode->cvar=String_Alloc("ui_jarMP_jar_cameraPreset");mode->textscale=.7f;multiDef_t*choices=UI_Alloc(sizeof(*choices));if(choices){memset(choices,0,sizeof(*choices));mode->typeData.multi=choices;choices->count=3;choices->strDef=qtrue;const char*labels[]={"Legacy / custom","Comfort","Crisp"};const char*values[]={"0","1","2"};for(int n=0;n<3;++n){choices->cvarList[n]=String_Alloc(labels[n]);choices->cvarStr[n]=String_Alloc(values[n]);}}}
 Field(m,"fov","Field of view: ","ui_jarMP_cg_fov",166,6,qfalse);Field(m,"range","Camera distance: ","ui_jarMP_cg_thirdPersonRange",204,6,qfalse);Field(m,"height","Camera height: ","ui_jarMP_cg_thirdPersonVertOffset",242,6,qfalse);
 Toggle(m,"third","Third person: ","ui_jarMP_cg_thirdPerson",32,280,330);Toggle(m,"aspect","Widescreen FOV: ","ui_jarMP_cg_fovAspectAdjust",32,318,330);
 Scale(Add(m,"cameraHelp","Comfort reduces bob/chase lag. Crisp removes them.",32,354,576,20,NULL),.6f);
 Add(m,"video","Video and audio",382,146,226,32,"uiScript jarNative setup ;");Add(m,"controls","Controls",382,190,226,32,"uiScript jarNative controls ;");Add(m,"bindings","Sandbox bindings...",382,234,226,32,"uiScript jarBindings ;");Add(m,"allow","Allow tools on me",382,278,226,32,"uiScript jarConsent 1 ;");Add(m,"block","Block tools on me",382,322,226,32,"uiScript jarConsent 0 ;");
 Scale(Add(m,"tryView","Try view",370,440,76,32,"uiScript jarTryView ;"),.66f);
 Add(m,"bladeColors","Saber blade colors",382,360,226,30,"uiScript jarBladeColors ;");
 Scale(Add(m,"diagnostics","Diagnostics",382,113,226,28,"uiScript jarReport ;"),.7f);
 Add(m,"back","Back",32,440,156,32,"uiScript jarBack ;");Add(m,"revert","Revert",208,440,156,32,"uiScript jarCameraRevert ;");Add(m,"apply","Apply",452,440,156,32,"uiScript jarApply ;");itemDef_t*i=Add(m,"status","",32,380,576,24,NULL);if(i){i->text=jarStatus;i->textscale=.6f;}Menu_PostParse(m);}}
 m=Menus_FindByName("jarMPConsole");if(!m){m=Page("jarMPConsole","JA:R SETTINGS","MULTIPLAYER  /  CONSOLE");if(m){SettingsTabs(m);
 static const jarMenuChoice_t styles[]=JAR_CONSOLE_STYLE_CHOICES,fractions[]=JAR_CONSOLE_FRACTION_CHOICES,scales[]=JAR_CONSOLE_SCALE_CHOICES;
 Choice(m,"style","Background: ","ui_jarMP_jar_consoleStyle",140,styles,ARRAY_LEN(styles));
 Choice(m,"opacity","Background opacity: ","ui_jarMP_con_opacity",184,fractions,ARRAY_LEN(fractions));
 Choice(m,"scale","Console text size: ","ui_jarMP_con_scale",228,scales,ARRAY_LEN(scales));
 Choice(m,"height","Console height: ","ui_jarMP_con_height",272,fractions,ARRAY_LEN(fractions));
 Scale(Add(m,"consoleHelp","Text size affects the console. Full-screen backgrounds stay opaque.",32,334,576,20,NULL),.6f);
 Scale(Add(m,"consolePending","Changes on all settings pages apply together. Back asks before discarding edits.",32,356,576,20,NULL),.6f);
 Add(m,"back","Back",32,440,156,32,"uiScript jarBack ;");Add(m,"revert","Revert",208,440,156,32,"uiScript jarSettingsRevert ;");Add(m,"apply","Apply",452,440,156,32,"uiScript jarApply ;");itemDef_t*i=Add(m,"status","",32,380,576,24,NULL);if(i){i->text=jarStatus;i->textscale=.6f;}Menu_PostParse(m);}}
 m=Menus_FindByName("jarMPInterface");if(!m){m=Page("jarMPInterface","JA:R SETTINGS","MULTIPLAYER  /  INTERFACE");if(m){SettingsTabs(m);
 static const jarMenuChoice_t fonts[]=JAR_FONT_PACK_CHOICES,art[]=JAR_UI_PACK_CHOICES,detail[]=JAR_FONT_DETAIL_CHOICES,huds[]=JAR_HUD_CHOICES,motion[]=JAR_UI_MOTION_CHOICES;
 Choice(m,"fontPack","Text appearance: ","ui_jarMP_jar_fontPack",130,fonts,ARRAY_LEN(fonts));
 Choice(m,"uiPack","UI artwork: ","ui_jarMP_jar_uiPack",170,art,ARRAY_LEN(art));
 Choice(m,"fontDetail","Font variant detail: ","ui_jarMP_r_fontSharpness",210,detail,ARRAY_LEN(detail));
 Choice(m,"hud","HUD layout: ","ui_jarMP_cg_hudFiles",250,huds,ARRAY_LEN(huds));
 Choice(m,"motion","UI motion: ","ui_jarMP_jar_uiMotion",290,motion,ARRAY_LEN(motion));
 Scale(Add(m,"interfaceHelp","HUD, text and artwork changes reload video on Apply.",32,334,576,20,NULL),.6f);
 Scale(Add(m,"interfaceMemory","Reduced freezes 2D UI animation. World effects and movies keep playing.",32,356,576,20,NULL),.6f);
 Add(m,"back","Back",32,440,156,32,"uiScript jarBack ;");Add(m,"revert","Revert",208,440,156,32,"uiScript jarSettingsRevert ;");Add(m,"apply","Apply",452,440,156,32,"uiScript jarApply ;");itemDef_t*i=Add(m,"status","",32,380,576,24,NULL);if(i){i->text=jarStatus;i->textscale=.6f;}Menu_PostParse(m);}}
 m=Menus_FindByName("jarMPSolo");if(!m){
  m=Page("jarMPSolo","SOLO SANDBOX","PRIVATE  /  ONE PLAYER");
  if(m){
   Field(m,"map","Map: ","ui_jarSoloMap",144,MAX_QPATH-10,qfalse);
   Scale(Add(m,"browseMaps","Browse maps",390,144,218,28,"uiScript jarHostMaps open ;"),.7f);
   Field(m,"suffix","World name: ","ui_jarSoloSuffix",198,JAR_WORLD_SUFFIX,qfalse);
   Field(m,"autosave","Autosave seconds: ","ui_jarSoloSave",252,4,qtrue);
   Scale(Add(m,"private","Cheats and tools are enabled. Other players cannot connect.",32,305,576,21,NULL),.65f);
   Scale(Add(m,"world","Choose Server options, then Host here with this map and world name to share.",32,332,576,21,NULL),.65f);
   Scale(Add(m,"saving","Autosave runs every 30 to 3600 seconds. Set 0 for a temporary world.",32,359,576,21,NULL),.65f);
   itemDef_t *i=Add(m,"status","",32,389,576,20,NULL);if(i){i->text=jarStatus;i->textscale=.6f;}
   Add(m,"back","Back",32,440,156,32,"uiScript jarBack ;");
   Add(m,"start","Play solo",452,440,156,32,"uiScript jarStartSolo ;");
   Menu_PostParse(m);
  }
 }
 m=Menus_FindByName("jarMPHost");if(!m){m=Page("jarMPHost","HOST JA:R SANDBOX","HOST AND PLAY  /  LAN SERVER");if(m){
 Field(m,"name","Name: ","ui_jarHostName",136,48,qfalse);Field(m,"map","Map: ","ui_jarHostMap",174,MAX_QPATH-10,qfalse);Field(m,"players","Players: ","ui_jarHostPlayers",212,2,qtrue);
 Field(m,"port","UDP port: ","ui_jarHostPort",250,5,qtrue);
 Field(m,"autosave","Autosave seconds: ","ui_jarHostAutoSave",288,4,qtrue);
 Rect(Menu_FindItemByName(m,"map"),32,174,232,28);
 Scale(Add(m,"browseMaps","Browse maps",269,174,93,28,"uiScript jarHostMaps open ;"),.57f);
 Toggle(m,"persist","Keep world across sessions: ","ui_jarHostPersistent",32,326,330);
 Field(m,"suffix","World name (blank = default): ","ui_jarHostSuffix",364,JAR_WORLD_SUFFIX,qfalse);
 Scale(Add(m,"forcedSlot","Temporary world",32,364,330,24,NULL),.7f);
 Scale(Add(m,"forcedCleanup","Clean on disconnect: Yes",390,174,218,24,NULL),.7f);
 Scale(Add(m,"forcedRestore","Restore saved world: No",390,326,218,24,NULL),.7f);
 Scale(Add(m,"forcedSave","Autosave: Off",32,288,330,24,NULL),.7f);
 Scale(Add(m,"forcedEditing","Restored objects protected",390,288,218,24,NULL),.7f);
 itemDef_t *info=Menu_FindItemByName(m,"jarSubtitle");
 if(info){info->text=hostSummary;info->textscale=.7f;}
 info=Add(m,"modeHint","",32,410,576,18,NULL);
 if(info){info->text=hostHint;info->textscale=.6f;}
 Toggle(m,"shared","Edit everyone's objects: ","ui_jarHostShared",390,136,218);Toggle(m,"cleanup","Clean on disconnect: ","ui_jarHostCleanup",390,174,218);Toggle(m,"playersTools","Player tools: ","ui_jarHostPlayerTools",390,212,218);Toggle(m,"mapEditing","Map actor tools: ","ui_jarHostMapEditing",390,250,218);Toggle(m,"worldEditing","Saved world tools: ","ui_jarHostWorldEditing",390,288,218);Toggle(m,"restore","Restore saved world: ","ui_jarHostAutoLoad",390,326,218);
 Toggle(m,"cheats","Allow cheats: ","ui_jarHostCheats",390,364,218);
 Add(m,"back","Back",32,440,156,32,"uiScript jarBack ;");
 Add(m,"manager","Server options",208,440,224,32,"uiScript jarManager ;");
 Scale(Add(m,"start","Start server",452,440,156,32,"uiScript jarManagedHost ;"),.72f);itemDef_t*i=Add(m,"status","",32,395,576,15,NULL);if(i){i->text=jarStatus;i->textscale=.6f;}Menu_PostParse(m);}}
 ManagerPage();
 BindPage();
 m=Menus_FindByName("jarMPPause");if(!m){m=Page("jarMPPause","GAME MENU","JA:R  /  MULTIPLAYER");if(m){
 WorldActions(m,qtrue);
 WorldWidgets(m);
 Add(m,"manager","Server options",208,440,224,32,"uiScript jarManager ;");
 VisibleControl(m,"manager",qfalse);
 Add(m,"diagnostics","Diagnostics",398,116,210,30,"uiScript jarReport ;");
 Add(m,"resume","Resume",32,156,272,44,"uiScript jarResume ;");Add(m,"player","Player and team",32,214,272,44,"uiScript jarNative player ;");Add(m,"session","Session / vote / bots",32,272,272,44,"uiScript jarNative session ;");
 Add(m,"settings","JA:R Settings",336,156,272,44,"uiScript jarOpen ;");Add(m,"controls","Controls",336,214,272,44,"uiScript jarNative controls ;");Add(m,"setup","Video and audio",336,272,272,44,"uiScript jarNative setup ;");
 Scale(Add(m,"hint","Multiplayer keeps running while menus are open.",32,352,576,22,NULL),.7f);Add(m,"leave","Disconnect...",32,440,156,32,"close all ; open jarMPDisconnect ;");
 Add(m,"quit","Quit game...",452,440,156,32,"close all ; open jarMPQuit ;");m->onESC=String_Alloc("uiScript jarResume ;");Menu_PostParse(m);}}
 PauseConfirm("jarMPDisconnect","DISCONNECT","Leave this session and return to the main menu?","Disconnect","uiScript leave ;");
 PauseConfirm("jarMPQuit","QUIT GAME","Close Jedi Academy Remixed?","Quit game","exec quit ;");
}
qboolean UI_JAR_Script(const char*name,char**args){
 if(!Q_stricmp(name,"jarDisplayKeep")){if(DisplayState()==2){trap->Cmd_ExecuteText(EXEC_NOW,"jar_display_keep\n");Value("ui_jarDisplayParent",jarReturn,sizeof(jarReturn));ReadSettings();Open(Menus_FindByName(jarReturn)?jarReturn:Active()?"jarMPPause":"main");}return qtrue;}
 if(!Q_stricmp(name,"jarDisplayRevert")){trap->Cmd_ExecuteText(EXEC_NOW,"jar_display_revert\n");return qtrue;}
 if(DisplayState()&&!Q_stricmpn(name,"jar",3))return qtrue;
 if(ReportAction(name)||ManagerAction(name)||WorldsAction(name,args))return qtrue;
 if(!Q_stricmp(name,"jarManagedHost")){StartHost(qtrue);return qtrue;}
 if(!Q_stricmp(name,"jarListen")){
  if(!Active()&&!ManagerPort()){Open("jarMPHost");StartHost(qfalse);}
  return qtrue;
 }
 if(!Q_stricmp(name,"jarOpen")){Remember();ReadSettings();Open("jarMPSettings");return qtrue;}
 if(!Q_stricmp(name,"jarSettingsPage")){const char*page;if(String_Parse(args,&page)){if(!strcmp(page,"camera"))Open("jarMPSettings");else if(!strcmp(page,"console"))Open("jarMPConsole");else if(!strcmp(page,"interface"))Open("jarMPInterface");else if(!strcmp(page,"graphics"))Open("jarMPGraphics");else if(!strcmp(page,"textures"))Open("jarMPTextures");else if(!strcmp(page,"detail"))Open("jarMPDetail");else if(!strcmp(page,"display"))Open("jarMPDisplay");else if(!strcmp(page,"effects"))Open("jarMPEffects");else if(!strcmp(page,"combat"))Open("jarMPCombat");}return qtrue;}
 if(!Q_stricmp(name,"jarDirect")){joinInfo[0]=0;Open("jarMPJoin");return qtrue;}
 if(!Q_stricmp(name,"jarConnect")){if(!Active())DirectConnect();return qtrue;}
 if(!Q_stricmp(name,"jarAgain")){
  char map[MAX_QPATH];Value("ui_jarLastMap",map,sizeof(map));Remember();jarStatus[0]=0;
  if(*map&&UI_JAR_HostMapNameValid(map))trap->Cvar_Set("ui_jarHostMap",map);
  Open("jarMPHost");HostOptions(Menus_FindByName("jarMPHost"));if(!*map){hostMapReturn="jarMPHost";hostMapField="ui_jarHostMap";HostMapsAction("open");}return qtrue;
 }
 if(!Q_stricmp(name,"jarHost")){managerWaiting=qfalse;Remember();jarStatus[0]=0;Open("jarMPHost");HostOptions(Menus_FindByName("jarMPHost"));return qtrue;}
 if(!Q_stricmp(name,"jarSaveCopy")||!Q_stricmp(name,"jarSaveNow")){
  if(LocalSandbox())trap->Cmd_ExecuteText(EXEC_APPEND,!Q_stricmp(name,"jarSaveCopy")?"jar_world_save_copy\n":"jar_world_save_now\n");
  else if(CurrentWorld()&&WorldNumber("ui_jarWorldAdmin")&&WorldNumber("ui_jarWorldSaving")==1)
   trap->Cmd_ExecuteText(EXEC_APPEND,!Q_stricmp(name,"jarSaveCopy")?"cmd jar_world_save_copy\n":"cmd jar_world_save_now\n");
  return qtrue;
 }
 if(!Q_stricmp(name,"jarSolo")){Remember();jarStatus[0]=0;Open("jarMPSolo");return qtrue;}
 if(!Q_stricmp(name,"jarStartSolo")){StartSolo();return qtrue;}
 if(!Q_stricmp(name,"jarHostMaps")){
  const char *action;
  if(String_Parse(args,&action)){
   if(!strcmp(action,"open")){
    const menuDef_t *here=Menu_GetFocused();
    const qboolean solo=here&&!Q_stricmp(here->window.name,"jarMPSolo");
    const qboolean world=here&&!Q_stricmp(here->window.name,"jarMPCreateWorld");
    hostMapReturn=world?"jarMPCreateWorld":solo?"jarMPSolo":"jarMPHost";
    hostMapField=world?"ui_jarWorldMap":solo?"ui_jarSoloMap":"ui_jarHostMap";
   }
   HostMapsAction(action);
  }
  return qtrue;
 }
 if(!Q_stricmp(name,"jarBack")){
  menuDef_t*here=Menu_GetFocused();
  if(here&&SettingsPage(here->window.name)>=0&&PendingSettings()&&!leavePending){
   Q_strncpyz(jarStatus,"Unsaved settings. Apply them or select Back again to discard.",sizeof(jarStatus));leavePending=qtrue;return qtrue;
  }
  leavePending=qfalse;Open(Menus_FindByName(jarReturn)?jarReturn:Active()?"jarMPPause":"main");return qtrue;}
 if(!Q_stricmp(name,"jarBindings")){OpenBindings();return qtrue;}
 if(!Q_stricmp(name,"jarRebind")||!Q_stricmp(name,"jarResetBind")){const char*arg;if(String_Parse(args,&arg))BindAction(arg,!Q_stricmp(name,"jarResetBind"));return qtrue;}
 if(!Q_stricmp(name,"jarReturnSettings")){Open(*bindReturn?bindReturn:"jarMPSettings");return qtrue;}
 if(!Q_stricmp(name,"jarInstallBindings")){trap->Cmd_ExecuteText(EXEC_APPEND,"exec jar-mp-controls.cfg\nseta jar_mpBindings 1\n");Q_strncpyz(jarStatus,"Sandbox keys installed. Controls edits other bindings.",sizeof(jarStatus));Open("jarMPSettings");return qtrue;}
 if(!Q_stricmp(name,"jarCameraRevert")||!Q_stricmp(name,"jarSettingsRevert")){ReadSettings();Q_strncpyz(jarStatus,"Pending settings discarded.",sizeof(jarStatus));return qtrue;}
 if(!Q_stricmp(name,"jarTryView")){PreviewSettings(1);return qtrue;}
 if(!Q_stricmp(name,"jarTryGear")){PreviewSettings(2);return qtrue;}
 if(!Q_stricmp(name,"jarEndPreview")){EndPreview(qtrue);return qtrue;}
 if(!Q_stricmp(name,"jarTrySound")){PreviewSound();return qtrue;}
 if(!Q_stricmp(name,"jarApply")){
  char values[ARRAY_LEN(clientSettings)][64];float parsed;qboolean reload=qfalse,soundRestart=qfalse;
  for(int n=0;n<ARRAY_LEN(clientSettings);++n){
   const char*key=va("ui_jarMP_%s",clientSettings[n].name);Value(key,values[n],sizeof(values[n]));if(!strcmp(values[n],originals[n]))continue;
   if(clientSettings[n].choices){qboolean valid=qfalse;for(int k=0;k<clientSettings[n].count;++k)if(!strcmp(values[n],clientSettings[n].choices[k].value))valid=qtrue;if(!valid){ShowInvalid(n);return qtrue;}if(clientSettings[n].restart)reload=qtrue;}
   else if(clientSettings[n].asset){if(!SelectionAvailable(clientSettings[n].asset,values[n])){ShowInvalid(n);return qtrue;}reload=qtrue;if(!strcmp(clientSettings[n].asset,"sound"))soundRestart=qtrue;}
   else if(!Number(key,clientSettings[n].low,clientSettings[n].high,clientSettings[n].integer,&parsed)){ShowInvalid(n);return qtrue;}
  }
  char display[5][MAX_STRING_CHARS];const char*pending[5],*old[5],*mode;qboolean displayChanged=qfalse;
  for(int n=0;n<5;++n){Value(va("ui_jarMP_%s",displayNames[n]),display[n],sizeof(display[n]));pending[n]=display[n];old[n]=displayOriginals[n];if(strcmp(pending[n],old[n]))displayChanged=qtrue;}
  if(!JAR_DisplayValidate(pending,old,&mode)){Open("jarMPDisplay");Q_strncpyz(jarStatus,"Check resolution, custom dimensions and window mode. Nothing applied.",sizeof(jarStatus));return qtrue;}
  if(displayChanged){
   if(mode!=display[0])Q_strncpyz(display[0],mode,sizeof(display[0]));
   trap->Cvar_Set("ui_jarMP_r_mode",display[0]);trap->Cvar_Set("ui_jarDisplayParent",jarReturn);
   trap->Cmd_ExecuteText(EXEC_NOW,"jar_display_begin\n");
   if(DisplayState()!=1){Q_strncpyz(jarStatus,"Display trial unavailable. Nothing applied.",sizeof(jarStatus));return qtrue;}
   for(int n=0;n<5;++n)if(strcmp(display[n],displayOriginals[n]))trap->Cvar_Set(displayNames[n],display[n]);
   reload=qtrue;
  }
  for(int n=0;n<ARRAY_LEN(clientSettings);++n)if(strcmp(values[n],originals[n]))trap->Cvar_Set(clientSettings[n].name,values[n]);
  if(!displayChanged)ReadSettings();Q_strncpyz(jarStatus,reload?"Settings applied. Reloading video...":"Settings applied.",sizeof(jarStatus));
  if(reload)trap->Cmd_ExecuteText(EXEC_APPEND,soundRestart?"snd_restart\nvid_restart\n":"vid_restart\n");return qtrue;
 }
 if(!Q_stricmp(name,"jarStartHost")){StartHost(qfalse);return qtrue;}
 if(!Q_stricmp(name,"jarBladeColors")){
  char color[16];byte rgb[3];
  Value("color1",color,sizeof(color));trap->Cvar_Set("ui_jarBladeRGB1",JAR_ParseSaberRGB(color,rgb)?color:"");
  Value("color2",color,sizeof(color));trap->Cvar_Set("ui_jarBladeRGB2",JAR_ParseSaberRGB(color,rgb)?color:"");
  jarStatus[0]=0;Open("jarMPBladeColors");return qtrue;
 }
 if(!Q_stricmp(name,"jarApplyBladeRGB")){
  static const char *fields[]={"ui_jarBladeRGB1","ui_jarBladeRGB2"};
  static const char *colors[]={"color1","color2"};
  char pending[2][16],old[16];byte rgb[3];
  for(int i=0;i<2;++i){
   Value(fields[i],pending[i],sizeof(pending[i]));
   if(pending[i][0]&&!JAR_ParseSaberRGB(pending[i],rgb)){
    Q_strncpyz(jarStatus,"Enter six hexadecimal digits after #.",sizeof(jarStatus));
    return qtrue;
   }
  }
  for(int i=0;i<2;++i){
   Value(colors[i],old,sizeof(old));
   if(pending[i][0])trap->Cvar_Set(colors[i],pending[i]);
   else if(JAR_ParseSaberRGB(old,rgb))trap->Cvar_Set(colors[i],"4");
  }
  Q_strncpyz(jarStatus,"Blade colors applied.",sizeof(jarStatus));return qtrue;
 }
 if(!Q_stricmp(name,"jarBladeBack")){jarStatus[0]=0;Open("jarMPSettings");return qtrue;}
 if(!Q_stricmp(name,"jarResume")){HideLan();Menus_CloseAll();trap->Key_SetCatcher(trap->Key_GetCatcher()&~KEYCATCH_UI);trap->Key_ClearStates();trap->Cvar_Set("cl_paused","0");return qtrue;}
 if(!Q_stricmp(name,"jarConsent")){const char*value;if(String_Parse(args,&value)&&(!strcmp(value,"0")||!strcmp(value,"1"))){if(Active()){trap->Cmd_ExecuteText(EXEC_APPEND,va("cmd jar_allowTools %s\n",value));Q_strncpyz(jarStatus,"Tool permission request sent to the server.",sizeof(jarStatus));}else Q_strncpyz(jarStatus,"Join a Sandbox server to change player tool permission.",sizeof(jarStatus));}return qtrue;}
 if(!Q_stricmp(name,"jarControlsBack")){
  const qboolean active=Active();
  const char *parent=active?"jarMPPause":"main";
  if(!strcmp(controlsReturn,"jarMPSettings")||(active&&!strcmp(controlsReturn,"ingame")))parent=controlsReturn;
  Open(parent);
  return qtrue;
 }
 if(LanAction(name))return qtrue;
 if(!Q_stricmp(name,"jarSessionBack")){HideLan();Open(sessionReturn?sessionReturn:"jarMPPause");sessionReturn=NULL;return qtrue;}
 if(!Q_stricmp(name,"jarNative")){
  const char *part,*dest=NULL;
  if(!String_Parse(args,&part))return qtrue;
  const qboolean active=Active();
  if(!strcmp(part,"controls")){OpenControls();return qtrue;}
  if(!strcmp(part,"setup"))dest=active?"ingame_setup":"setup_menu";
  else if(!strcmp(part,"player"))dest=active?"ingame_player":"playerMenu";
  else if(active&&!strcmp(part,"session"))dest="ingame_about";
  if(!dest)return qtrue;
  if(!active&&!Menus_FindByName(dest))UI_LoadNonIngame();
  if(!Menus_FindByName(dest))return qtrue;
  menuDef_t *parent=Menu_GetFocused();
  if(active){
   sessionReturn=parent&&!Q_stricmp(parent->window.name,"jarMPSettings")?"jarMPSettings":"jarMPPause";
   Open("ingame");
   Menus_ActivateByName(dest);
  }else Open(dest);
  return qtrue;
 }
 return qfalse;
}

void UI_JAR_Refresh(void){
 // Closing a retail dialog restores focus to its navigation strip. Once it is
 // the only page left, return to the JA:R screen that opened the dialog.
 menuDef_t *focused=Menu_GetFocused();
 if(lanShown&&(!focused||!focused->window.name||Q_stricmp(focused->window.name,"ingame_about")||!LocalSandbox()))HideLan();
 if(previewMode){
  if(!focused||!focused->window.name||Q_stricmp(focused->window.name,"jarMPPreview")||!Active())EndPreview(qfalse);
  else if((unsigned)trap->Milliseconds()-previewStart>=8000){EndPreview(qtrue);return;}
 }
 if(focused&&focused->window.name){
  const char *page=focused->window.name;NavigationRefresh(focused);SessionRefresh(focused);
  if(!Q_stricmp(page,"jarMPDiagnostics"))ReportRefresh();
  if(!Q_stricmp(page,"jarMPHost"))HostOptions(focused);
  if(!Q_stricmp(page,"jarMPManager"))ManagerRefresh(focused);
  if(!Q_stricmp(page,"jarMPPause"))VisibleControl(focused,"manager",ManagerPort()>0);
  if(!Q_stricmp(page,"jarMPPause")||!Q_stricmp(page,"jarMPQuit")||!Q_stricmp(page,"jarMPDisconnect"))SessionInfo(focused);
  if(!Q_stricmp(page,"jarMPPause"))WorldPause(focused);
  if(!Q_stricmp(page,"jarMPWorlds"))WorldRefresh(focused);
 }
 if(sessionReturn&&focused&&!Q_stricmp(focused->window.name,"ingame")){
  Open(sessionReturn);
  sessionReturn=NULL;
 }
 HostMapsRefresh();
 if(DisplayState()==2){char seconds[16];Value("ui_jarDisplaySeconds",seconds,sizeof(seconds));Com_sprintf(displayPrompt,sizeof(displayPrompt),"%d x %d  /  Restoring in %d seconds",uiInfo.uiDC.glconfig.vidWidth,uiInfo.uiDC.glconfig.vidHeight,atoi(seconds));menuDef_t*m=Menu_GetFocused();if(!m||Q_stricmp(m->window.name,"jarMPDisplayConfirm"))Open("jarMPDisplayConfirm");}
 for(int n=0;n<Menu_Count();++n){menuDef_t*m=Menu_JARAt(n);if(!m)continue;for(int k=0;k<m->itemCount;++k){itemDef_t*i=m->items[k];if(i->iMenuFont!=5||!i->text)continue;float*c=i->window.foreColor;if(c[0]>.6f&&c[1]>.4f&&c[2]<.4f)Color(jarMuted,c);else if(c[0]>.98f&&c[1]>.98f&&c[2]>.98f)Color(jarAccent,c);}}
}

void UI_JAR_DrawCursor(void){jarCursorBox_t b=JAR_MenuCursor(uiInfo.uiDC.cursorx,uiInfo.uiDC.cursory,uiInfo.uiDC.xscale,uiInfo.uiDC.yscale);UI_DrawHandlePic(b.x,b.y,b.w,b.h,jarCursor?jarCursor:uiInfo.uiDC.Assets.cursor);}
