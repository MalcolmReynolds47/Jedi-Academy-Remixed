// Only the focused sandbox binding page may capture a key. GPL-2.0-only.
static const struct {const char*name,*command;int standard;} sandboxBinds[]={
 {"Spawn and tools","+jar_menu",A_CAP_Q},{"Context and properties","+jar_context",A_CAP_C},
 {"Undo creation","jar_undo",A_CAP_Z},{"Extend grip / previous","jar_distance_in",A_MWHEELUP},
 {"Retract grip / next","jar_distance_out",A_MWHEELDOWN}
};
static char bindRows[ARRAY_LEN(sandboxBinds)][96],bindHint[168],bindReturn[64];
static int bindRow=-1,bindConflict=-1;
static void ReadBindings(void){
 for(int n=0;n<ARRAY_LEN(sandboxBinds);++n){
  char keyName[48]="Unbound",value[MAX_STRING_CHARS];
  if(trap->Key_GetBindingBuf&&trap->Key_KeynumToStringBuf)for(int k=1;k<MAX_KEYS;++k){
   trap->Key_GetBindingBuf(k,value,sizeof(value));
   if(!Q_stricmp(value,sandboxBinds[n].command)){trap->Key_KeynumToStringBuf(k,keyName,sizeof(keyName));break;}
  }
  Com_sprintf(bindRows[n],sizeof(bindRows[n]),"%s     /     %s",sandboxBinds[n].name,bindRow==n?"Press a key...":keyName);
 }
}
static void OpenBindings(void){
 menuDef_t *parent=Menu_GetFocused();
 Q_strncpyz(bindReturn,parent&&parent->window.name?parent->window.name:"jarMPSettings",sizeof(bindReturn));
 bindRow=bindConflict=-1;
 Q_strncpyz(bindHint,"Choose an action. Escape cancels a key change. Changes apply immediately.",sizeof(bindHint));
 Open("jarMPBindings");
 ReadBindings();
}
qboolean UI_JAR_BindKey(int key,qboolean down){
 if(previewMode&&key==A_ESCAPE&&down){EndPreview(qtrue);return qtrue;}
 if(bindRow<0)return qfalse;
 menuDef_t*m=Menu_GetFocused();
 if(!m||Q_stricmp(m->window.name,"jarMPBindings")){bindRow=-1;return qfalse;}
 if(!down||(key&K_CHAR_FLAG)||key<=0||key>=MAX_KEYS||key==A_CONSOLE)return qtrue;
 if(key==A_ESCAPE){
  bindRow=bindConflict=-1;ReadBindings();
  Q_strncpyz(bindHint,"Binding unchanged.",sizeof(bindHint));return qtrue;
 }
 if(!trap->Key_GetBindingBuf||!trap->Key_SetBinding)return qtrue;
 const char*action=sandboxBinds[bindRow].command;
 char previous[MAX_STRING_CHARS],keyName[48];
 trap->Key_GetBindingBuf(key,previous,sizeof(previous));
 trap->Key_KeynumToStringBuf(key,keyName,sizeof(keyName));
 if(*previous&&Q_stricmp(previous,action)&&bindConflict!=key){
  // Never print arbitrary console commands or chat macros on screen.
  const char *other="another action";
  for(int i=0;i<ARRAY_LEN(sandboxBinds);++i)if(!Q_stricmp(previous,sandboxBinds[i].command))other=sandboxBinds[i].name;
  Com_sprintf(bindHint,sizeof(bindHint),"%s runs %s. Press the same key again to replace it, or Escape to cancel.",keyName,other);
  bindConflict=key;return qtrue;
 }
 for(int k=1;k<MAX_KEYS;++k){
  trap->Key_GetBindingBuf(k,previous,sizeof(previous));
  if(k!=key&&!Q_stricmp(previous,action))trap->Key_SetBinding(k,"");
 }
 trap->Key_SetBinding(key,action);
 trap->Cvar_Set("jar_mpBindings","1");
 Com_sprintf(bindHint,sizeof(bindHint),"%s assigned to %s.",keyName,sandboxBinds[bindRow].name);
 bindRow=bindConflict=-1;ReadBindings();return qtrue;
}
static void BindAction(const char*arg,qboolean reset){
 if(!arg||arg[0]<'0'||arg[0]>='0'+ARRAY_LEN(sandboxBinds)||arg[1])return;
 bindRow=arg[0]-'0';bindConflict=-1;
 Q_strncpyz(bindHint,"Press a key or mouse button. Escape cancels.",sizeof(bindHint));ReadBindings();
 if(reset)UI_JAR_BindKey(sandboxBinds[bindRow].standard,qtrue);
}
static void BindPage(void){
 if(Menus_FindByName("jarMPBindings"))return;
 menuDef_t*m=Page("jarMPBindings","SANDBOX CONTROLS","Choose one binding to change. Reset restores just that action.");
 if(!m)return;
 for(int n=0;n<ARRAY_LEN(sandboxBinds);++n){
  itemDef_t*row=Add(m,va("key%d",n),"",32,126+44*n,390,36,va("uiScript jarRebind %d ;",n));
  if(row)row->text=bindRows[n];
  Add(m,va("reset%d",n),"Reset",432,126+44*n,176,36,va("uiScript jarResetBind %d ;",n));
 }
 itemDef_t*hint=Add(m,"bindingHelp","",32,358,576,32,NULL);
 if(hint){hint->text=bindHint;hint->textscale=.64f;}
 Scale(Add(m,"allHint","Reset all replaces Q, C, Z and both wheel bindings.",32,398,576,22,NULL),.65f);
 Add(m,"back","Back",32,440,156,32,"uiScript jarReturnSettings ;");
 Add(m,"install","Reset all five",452,440,156,32,"uiScript jarInstallBindings ;");
 m->onESC=String_Alloc("uiScript jarReturnSettings ;");Menu_PostParse(m);
}
