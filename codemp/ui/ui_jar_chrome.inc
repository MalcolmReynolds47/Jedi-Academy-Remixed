// SPDX-License-Identifier: GPL-2.0-only
// MP display pass. Hit boxes, editing, bindings and actions stay with the
// native widgets. The generated plates have fixed ends and a stretchable rail.
#include "ui_jar_frontend.h"

enum { PLATE_ACTION, PLATE_MAIN, PLATE_BACK, PLATE_CHOICE, PLATE_FIELD,
       PLATE_TAB, PLATE_ROW, PLATE_WARNING };
enum { PLATE_IDLE, PLATE_HOT, PLATE_SELECTED, PLATE_DISABLED };
enum { MARK_ROUTE, MARK_BUILD, MARK_PARTY, MARK_JOIN, MARK_PROFILE,
       MARK_TUNE, MARK_KEYS, MARK_VIDEO, MARK_SHUFFLE, MARK_PLAY,
       MARK_LOCK, MARK_CHECK, MARK_AIM, MARK_LOG, MARK_MAP, MARK_PAUSE };

static const vec4_t plateText = {.94f,.96f,1,1}, plateGold = {1,.83f,.49f,1},
    plateCyan = {.45f,.94f,1,1}, plateSteel = {.74f,.82f,.93f,1},
    plateDim = {.61f,.65f,.73f,1}, plateRose = {1,.72f,.64f,1},
    plateInk = {.014f,.035f,.086f,.78f}, plateLine = {.38f,.53f,.70f,.71f};

static float JAR_Aspect(void) {
    return DC->xscale > 0 ? DC->yscale/DC->xscale : 1;
}

static void JAR_Mark(int icon, float x, float y, float size, const float *color) {
    if (icon < 0 || !jarSymbols) return;
    const float u = (icon%4)*.25f, v = (icon/4)*.25f;
    const float width = size*JAR_Aspect();
    DC->setColor(color);
    DC->drawStretchPic(x-width/2,y-size/2,width,size,u,v,u+.25f,v+.25f,jarSymbols);
    DC->setColor(NULL);
}

static void JAR_Plate(const rectDef_t *r, int kind, int state) {
    const float end = fminf(.38f*r->w,.60f*r->h*JAR_Aspect());
    const float u = state*.25f, v = kind*.125f;
    const float x = r->x, y = r->y, w = r->w, h = r->h;
    DC->setColor(NULL);
    DC->drawStretchPic(x,y,end,h,u,v,u+.075f,v+.125f,jarPlates);
    DC->drawStretchPic(x+end,y,w-2*end,h,u+.075f,v,u+.175f,v+.125f,jarPlates);
    DC->drawStretchPic(x+w-end,y,end,h,u+.175f,v,u+.25f,v+.125f,jarPlates);
}

static int JAR_PageMark(const char *page) {
    if (!Q_stricmp(page,"controlsMenu") || !Q_stricmp(page,"ingame_controls")) return MARK_KEYS;
    if (!Q_stricmp(page,"setup_menu") || !Q_stricmp(page,"ingame_setup") ||
        !strcmp(page,"jarMPDisplay") || !strcmp(page,"jarMPGraphics")) return MARK_VIDEO;
    if (!Q_stricmp(page,"playerMenu") || !Q_stricmp(page,"saberMenu")) return MARK_PROFILE;
    if (!strcmp(page,"main")) return MARK_ROUTE;
    if (!strcmp(page,"jarMPCampaign") || !strcmp(page,"jarMPCampaignHost")) return MARK_MAP;
    if (!strcmp(page,"jarMPPause")) return MARK_PAUSE;
    if (!strcmp(page,"jarMPJoin")) return MARK_JOIN;
    if (!strcmp(page,"jarMPBindings")) return MARK_KEYS;
    if (!strcmp(page,"jarMPCombat")) return MARK_AIM;
    if (strstr(page,"Remix") || strstr(page,"Summary")) return MARK_SHUFFLE;
    if (strstr(page,"Slots") || strstr(page,"Diagnostics")) return MARK_LOG;
    if (strstr(page,"Campaign") || strstr(page,"Mission")) return MARK_ROUTE;
    if (strstr(page,"Sandbox") || strstr(page,"World")) return MARK_BUILD;
    if (strstr(page,"HostMaps")) return MARK_MAP;
    if (strstr(page,"Host") || strstr(page,"Manager") || !Q_stricmp(page,"multiplayermenu")) return MARK_PARTY;
    return MARK_TUNE;
}

static const float *JAR_Section(int mark) {
    static const vec4_t jade = {.48f,.96f,.78f,1}, violet = {.82f,.72f,1,1};
    if (mark == MARK_ROUTE || mark == MARK_LOG) return plateGold;
    if (mark == MARK_SHUFFLE || mark == MARK_PARTY) return violet;
    if (mark == MARK_BUILD || mark == MARK_MAP) return jade;
    return plateCyan;
}

static void JAR_PaintPage(menuDef_t *m) {
    const int mark = JAR_PageMark(m->window.name);
    const float *accent = JAR_Section(mark);
    const float ratio = JAR_Aspect();
    // Crop the sky instead of stretching the orbit on a wide display.
    const float v = fminf(1,ratio), u = ratio > 1 ? .5f*(1-1/ratio) : 0;
    // Keep a consistent reading surface, with a different sky for each section.
    const vec4_t tint = { .63f+.37f*accent[0], .65f+.35f*accent[1], .46f+.54f*accent[2], 1 };
    DC->setColor(tint);
    const qboolean campaign = mark == MARK_MAP && strstr(m->window.name,"Campaign");
    DC->drawStretchPic(0,0,640,480,campaign ? 1-u : u,.25f*(1-v),campaign ? u : 1-u,.25f+.75f*v,jarChart);
    DC->setColor(NULL);
    DC->fillRect(0,0,640,7,plateInk);
    DC->fillRect(0,428,640,52,plateInk);
    DC->fillRect(16,20,2,78,plateLine);
    DC->fillRect(16,30,2,32,accent);
    DC->fillRect(18,19,38,1,plateLine);
    DC->fillRect(584,19,38,1,plateLine);
    DC->fillRect(622,20,2,78,plateLine);
    for (int i=0; i<5; ++i)
        DC->fillRect(622,28+i*6,2,3,i == 0 ? accent : plateSteel);
    JAR_Mark(MARK_AIM,582,46,50,plateLine);
    JAR_Mark(mark,582,46,25,accent);
}

static void JAR_Rail(const rectDef_t *r, const float *accent) {
    const float x=r->x, y=r->y, w=r->w;
    DC->fillRect(x,y,w,1,plateLine);
    DC->fillRect(x,y-1,55,3,accent);
    for (int i=0; i<3; ++i) DC->fillRect(x+59+i*7,y-1,4,3,accent);
    DC->fillRect(x+w-16,y-1,16,3,plateLine);
}

static float JAR_Fit(const char *text, float scale, float width) {
    const int measured = DC->textWidth(text,scale,5);
    if (measured > width && width > 0) scale *= width/measured;
    return scale;
}

static void JAR_Label(const char *text, float x, float y, float w, float h, float scale,
                      const float *color, int align) {
    if (!text || !*text || w <= 0) return;
    vec4_t ink;
    memcpy(ink,color,sizeof(ink));
    scale = JAR_Fit(text,scale,w);
    if (align != ITEM_ALIGN_LEFT) {
        const float space = w - DC->textWidth(text,scale,5);
        x += align == ITEM_ALIGN_CENTER ? space*.5f : space;
    }
    y += (h-DC->textHeight(text,scale,5))*.5f;
    DC->drawText(x,y,scale,ink,text,0,0,ITEM_TEXTSTYLE_SHADOWED,5);
}

static int JAR_ActionMark(const char *id) {
    static const struct { const char *name; int mark; } symbols[] = {
        {"jarCampaign",MARK_ROUTE}, {"jarSandbox",MARK_BUILD}, {"playbutton",MARK_PARTY},
        {"direct",MARK_JOIN}, {"profilebutton",MARK_PROFILE}, {"jarSettings",MARK_TUNE},
        {"controlsbutton",MARK_KEYS}, {"setupbutton",MARK_VIDEO}, {"editRules",MARK_SHUFFLE},
        {"options",MARK_SHUFFLE}, {"hostRules",MARK_SHUFFLE}, {"liveApply",MARK_CHECK},
        {"campRules",MARK_LOG}, {"resume",MARK_PLAY}, {"host",MARK_PARTY},
        {"controls",MARK_KEYS}, {"setup",MARK_VIDEO}, {"settings",MARK_TUNE},
        {"quickDisplay",MARK_VIDEO}, {"quickInterface",MARK_TUNE}, {"quickRemix",MARK_SHUFFLE}
    };
    for (int i=0; i<ARRAY_LEN(symbols); ++i)
        if (!strcmp(symbols[i].name,id)) return symbols[i].mark;
    return -1;
}

static int JAR_PlateKind(const itemDef_t *item, const char *id, const char *page) {
    if (item->type == ITEM_TYPE_EDITFIELD || item->type == ITEM_TYPE_NUMERICFIELD) return PLATE_FIELD;
    if (item->type == ITEM_TYPE_MULTI || item->type == ITEM_TYPE_YESNO) return PLATE_CHOICE;
    if (!strcmp(id,"back") || !strcmp(id,"jarControlsBack") || !strcmp(id,"jarPanelBack") ||
        (!strcmp(id,"exitgamebutton") && strcmp(page,"main")) || !strcmp(id,"cancel") || !strcmp(id,"revert") ||
        !strcmp(id,"previous") || !strcmp(id,"prev") || !strcmp(id,"quitgame_cancel")) return PLATE_BACK;
    if (!strcmp(id,"exitgamebutton") || !strcmp(id,"quit") || !strcmp(id,"leave") ||
        !strcmp(id,"quitgame_yes") || !strcmp(id,"confirmRules") || !strcmp(id,"restartRules") ||
        !strcmp(id,"stop") || !strcmp(id,"restart") || !strcmp(id,"mission")) return PLATE_WARNING;
    if (!strcmp(id,"apply") || !strcmp(id,"accept") || !strcmp(id,"new") ||
        !strcmp(id,"start") || !strcmp(id,"resume") || !strcmp(id,"jarCampaign") ||
        !strcmp(id,"host") || !strcmp(id,"liveApply") || !strcmp(id,"editRules") ||
        !strcmp(id,"hostRules") || !strcmp(id,"options") || !strcmp(id,"jarSolo") ||
        !strcmp(id,"keep") || !strcmp(id,"ready") || !strcmp(id,"connect") ||
        (!strcmp(id,"join") && !strcmp(page,"jarMPJoin"))) return PLATE_MAIN;
    if (strstr(id,"Tab") || (item->window.rect.y < 100 && strstr(page,"Remix"))) return PLATE_TAB;
    if (!strncmp(id,"slot",4) || !strncmp(id,"recent",6) || item->window.rect.h <= 27) return PLATE_ROW;
    if (!strcmp(id,"remix") || (strstr(page,"Remix") && item->window.rect.y < 355)) return PLATE_CHOICE;
    return PLATE_ACTION;
}

static void JAR_Focus(const rectDef_t *r, qboolean hover) {
    const float x = r->x, y = r->y, w = r->w, h = r->h;
    // Pointer focus lights the top lip. Keyboard focus gets two fixed
    // brackets even when the pointer is parked over a different control.
    if (hover) {
        const float travel = DC->getCVarValue("jar_uiMotion") ?
            .1f*sinf((DC->realTime%2400)*(2*M_PI/2400)) : 0;
        DC->fillRect(x+(.25f+travel)*w,y+.04f*h,w*.5f,1.6f,plateGold);
    } else {
        for (int end=0; end<2; ++end) {
            const float left = end ? x+w : x-2;
            DC->fillRect(left,y+h*.21f,2,h*.58f,plateGold);
            DC->fillRect(end ? left-4 : left,y+h*.21f,6,1.5f,plateGold);
            DC->fillRect(end ? left-4 : left,y+h*.79f-1.5f,6,1.5f,plateGold);
        }
    }
}

static void JAR_Setting(itemDef_t *item, const rectDef_t *r, int kind, const float *ink,
                        qboolean focused, qboolean disabled) {
    const char *label = item->text ? item->text : "";
    char value[1024] = "";
    const char *data = value;
    const qboolean field = kind == PLATE_FIELD;
    const qboolean editing = field && g_editingField && g_editItem == item;
    float scale = fmaxf(item->textscale,.79f);
    if (field) {
        DC->getCVarString(item->cvar,value,sizeof(value));
        data += Com_Clampi(0,(int)strlen(value),item->typeData.edit->paintOffset);
    } else if (item->type == ITEM_TYPE_YESNO) {
        const qboolean yes = (DC->getCVarValue(item->cvar) != 0) != item->invertYesNo;
        trap->SE_GetStringTextString(yes ? "MENUS_YES" : "MENUS_NO",value,sizeof(value));
    } else {
        const char *entry = Item_Multi_Setting(item);
        if (!entry) entry = "";
        if (*entry == '@') trap->SE_GetStringTextString(entry+1,value,sizeof(value));
        else if (*entry == '*') DC->getCVarString(entry+1,value,sizeof(value));
        else data = entry;
    }
    const float labelWidth = *label ? fminf(.5f*r->w,DC->textWidth(label,scale,5)+9) : 0;
    const float split = r->x+12+labelWidth;
    const float room = r->x+r->w-split-(field ? 12 : 22);
    if (*label) JAR_Label(label,r->x+11,r->y,labelWidth-4,r->h,scale,ink,ITEM_ALIGN_LEFT);
    if (room <= 0) return;
    if (field) {
        const float x = split+5;
        const float width = room-10;
        vec4_t color;
        memcpy(color,disabled ? plateDim : editing ? plateGold : plateCyan,sizeof(color));
        DC->fillRect(split,r->y+5,room,r->h-10,plateInk);
        DC->fillRect(split,r->y+r->h-5,room,1,focused ? plateGold : plateLine);
        scale = JAR_Fit(data,scale,width-6);
        const float y = r->y+(r->h-DC->textHeight(data,scale,5))*.5f;
        if (editing) {
            int offset = (int)(data-value);
            DC->drawTextWithCursor(x,y,scale,color,data,Com_Clampi(0,(int)strlen(data),item->cursorPos-offset),
                DC->getOverstrikeMode() ? '_' : '|',MAX_STRING_CHARS,ITEM_TEXTSTYLE_SHADOWED,5);
        } else DC->drawText(x,y,scale,color,data,0,0,ITEM_TEXTSTYLE_SHADOWED,5);
    } else {
        JAR_Label(data,split,r->y,room,r->h,scale,disabled ? plateDim : focused ? plateGold : plateCyan,
                  ITEM_ALIGN_RIGHT);
    }
}

static void JAR_Button(itemDef_t *item, rectDef_t r, const char *id, int kind, const float *ink,
                       qboolean selected, qboolean disabled) {
    const char *text = item->text;
    char label[128];
    const char *suffix = kind == PLATE_CHOICE ? strstr(text,"   /   ") : NULL;
    float scale = item->textscale, pad = 12;
    int align = ITEM_ALIGN_LEFT;
    if (kind == PLATE_TAB) {
        align = ITEM_ALIGN_CENTER;
        scale = fmaxf(.72f,scale);
        pad = 4;
        if (selected) DC->fillRect(r.x+7,r.y+r.h-3,r.w-14,2,plateCyan);
    } else if (kind == PLATE_BACK || kind == PLATE_WARNING) {
        align = ITEM_ALIGN_CENTER;
        pad = 14;
        scale = fmaxf(.76f,scale);
    } else if (kind == PLATE_MAIN) {
        pad = 16;
        scale = fmaxf(r.h>=38 ? 1.12f : .9f,scale);
    } else if (kind == PLATE_ACTION || kind == PLATE_CHOICE) {
        scale = fmaxf(r.h>=36 ? 1.0f : .84f,scale);
    } else if (kind == PLATE_ROW) {
        scale = fmaxf(.76f,scale);
    }
    if (suffix && suffix-text < sizeof(label)) {
        Q_strncpyz(label,text,(int)(suffix-text)+1);
        text = label;
        const char *value = suffix+7;
        const float width = !strcmp(id,"mode") ? 104 : 53;
        JAR_Label(value,r.x+r.w-width-19,r.y,width,r.h,scale,disabled ? plateDim :
                  selected ? plateCyan : plateSteel,ITEM_ALIGN_RIGHT);
        if (selected) JAR_Mark(MARK_CHECK,r.x+r.w-56,r.y+r.h/2,15,plateCyan);
        r.w -= width+10;
    } else if (selected && kind == PLATE_ROW && r.w > 116) {
        JAR_Mark(MARK_CHECK,r.x+r.w-15,r.y+r.h/2,14,plateCyan);
        r.w -= 16;
    }
    const int icon = disabled ? MARK_LOCK : !strcmp(id,"liveApply") && !selected ? -1 : JAR_ActionMark(id);
    if (icon >= 0 && r.w>95 && jarSymbols) {
        const float size = fminf(24,r.h*.56f);
        const float width = size*JAR_Aspect();
        JAR_Mark(icon,r.x+pad+width/2,r.y+r.h/2,size,disabled ? plateDim :
                 kind == PLATE_MAIN && !selected ? plateGold : plateCyan);
        r.x += width+9;
        r.w -= width+9;
    }
    JAR_Label(text,r.x+pad,r.y,r.w-2*pad,r.h,scale,ink,align);
}

static qboolean JAR_NativeHeading(const char *page) {
    return page && (!Q_stricmp(page,"controlsMenu") || !Q_stricmp(page,"setup_menu") ||
        !Q_stricmp(page,"playerMenu") || !Q_stricmp(page,"demo") || !Q_stricmp(page,"rulesMenu"));
}

static qboolean JAR_Unavailable(itemDef_t *item) {
    return item->disabled || ((item->cvarFlags & (CVAR_ENABLE|CVAR_DISABLE)) &&
           item->enableCvar && *item->enableCvar && item->cvarTest && *item->cvarTest &&
           !Item_EnableShowViaCvar(item,CVAR_ENABLE));
}

// Native panels retain their scripts, translated labels, key names, previews,
// scroll bars and item-specific painting. Add a surface only under controls.
static qboolean JAR_NativeRow(menuDef_t *menu,itemDef_t *item) {
    const char *page = menu->window.name, *id = item->window.name;
    if (!jarPlates || !page || !id || Menu_JARKeys(menu) || item->window.background ||
        item->window.ownerDraw || (item->window.flags & WINDOW_DECORATION)) return qfalse;
    if (!JAR_NativeHeading(page) && Q_stricmp(page,"ingame_controls") && Q_stricmp(page,"ingame_setup") &&
        Q_stricmp(page,"ingame_player") && Q_stricmp(page,"joinserver") && Q_stricmp(page,"createserver") &&
        Q_stricmp(page,"advancedcreateserver") && Q_stricmp(page,"saberMenu") &&
        Q_stricmp(page,"quickgame") && Q_stricmp(page,"quickgame2")) return qfalse;
    rectDef_t r = item->window.rect;
    if (r.w < 40 || r.h < 12 || r.h > 52) return qfalse;
    int kind;
    if (item->type == ITEM_TYPE_BUTTON && item->text && *item->text) {
        kind = PLATE_ACTION;
        if (item->window.group && (!Q_stricmp(item->window.group,"toprow") ||
            !Q_stricmp(item->window.group,"grpTabs"))) kind = PLATE_TAB;
        if (!Q_stricmp(id,"back") || !Q_stricmp(id,"backbutton") || !Q_stricmp(id,"default_no")) kind = PLATE_BACK;
        if (!Q_stricmp(id,"exitgamebutton") || !Q_stricmp(id,"default_yes")) kind = PLATE_WARNING;
        if (!Q_stricmp(id,"join_button") || !Q_stricmp(id,"next") || !Q_stricmp(id,"next_button") ||
            !Q_stricmp(id,"accept") || !Q_stricmpn(id,"apply",5)) kind = PLATE_MAIN;
    } else if (item->type==ITEM_TYPE_EDITFIELD || item->type==ITEM_TYPE_NUMERICFIELD) kind=PLATE_FIELD;
    else if (item->type==ITEM_TYPE_MULTI || item->type==ITEM_TYPE_YESNO ||
             item->type==ITEM_TYPE_BIND || item->type==ITEM_TYPE_SLIDER) kind=PLATE_ROW;
    else return qfalse;
    const qboolean disabled = JAR_Unavailable(item);
    const qboolean focus = !disabled && (item->window.flags & WINDOW_HASFOCUS);
    const qboolean selected = item->window.foreColor[0]<.60f && item->window.foreColor[2]>.8f;
    if (kind==PLATE_ROW && r.h<21) {
        // Leave the existing 14-unit bindings room for their full line height.
        const vec4_t hot = {.05f,.17f,.30f,1};
        DC->fillRect(r.x,r.y,r.w,r.h-1,focus ? hot : plateInk);
        DC->fillRect(r.x,r.y,focus ? 3 : 1,r.h-1,focus ? plateGold : plateLine);
        if (focus) DC->fillRect(r.x+r.w-3,r.y,3,r.h-1,plateGold);
        return qfalse;
    }
    JAR_Plate(&r,kind,disabled ? PLATE_DISABLED : focus ? PLATE_HOT : selected ? PLATE_SELECTED : PLATE_IDLE);
    if (focus) JAR_Focus(&r,Rect_ContainsPoint(&r,DC->cursorx,DC->cursory));
    if (item->type!=ITEM_TYPE_BUTTON || item->text2 ||
        (item->window.flags & (WINDOW_WRAPPED|WINDOW_AUTOWRAPPED))) return qfalse;
    char localized[1024];
    const char *caption = item->text;
    if (*caption == '@') {
        trap->SE_GetStringTextString(caption+1,localized,sizeof(localized));
        caption = localized;
    }
    const float *ink = disabled ? plateDim : focus ? plateText : selected ? plateCyan :
        kind==PLATE_MAIN ? plateGold : kind==PLATE_WARNING ? plateRose : plateText;
    const float pad = kind==PLATE_TAB || r.h<20 ? 4 : 12;
    JAR_Label(caption,r.x+pad,r.y,r.w-2*pad,r.h,r.h<20 ? .7f : .8f,ink,ITEM_ALIGN_CENTER);
    return qtrue;
}

static qboolean JAR_PaintItem(menuDef_t *menu, itemDef_t *item) {
    const char *id = item->window.name;
    const char *page = menu->window.name;
    if (!jarPlates || !id || !page || item->window.background || item->window.ownerDraw) return qfalse;
    rectDef_t r = item->window.rect;
    if (!Menu_JARKeys(menu)) {
        if (jarChart && menu->fullScreen && JAR_NativeHeading(page) && (item->window.flags & WINDOW_DECORATION) &&
            ((!Q_stricmp(id,"background") && r.w>=640 && r.h>=480) || !Q_stricmp(id,"background_text") ||
             !Q_stricmp(id,"background_text_b") || !Q_stricmp(id,"really_background") ||
             !Q_stricmp(id,"left_frame") || !Q_stricmp(id,"right_frame"))) return qtrue;
        if (strncmp(id,"jar",3) && (strcmp(id,"exitgamebutton") || !item->text ||
            strcmp(item->text,"Back"))) return qfalse;
    }
    if (!item->action) {
        const float *accent = JAR_Section(JAR_PageMark(page));
        if (!strcmp(id,"jarHeader") || !strcmp(id,"jarFooter") ||
            !strcmp(id,"jarProfileLine") || !strcmp(id,"jarPanelLine")) {
            JAR_Rail(&r,accent);
            return qtrue;
        }
        if (!item->text || !*item->text) return qfalse;
        if (!strcmp(id,"draftState")) {
            const float *ink = !strcmp(item->text,"APPLIED") ? plateCyan :
                               !strcmp(item->text,"CURRENT") ? plateSteel : plateGold;
            DC->fillRect(r.x,r.y,r.w,r.h,plateInk);
            DC->fillRect(r.x,r.y+3,2,r.h-6,ink);
            JAR_Label(item->text,r.x+4,r.y,r.w-8,r.h,.78f,ink,ITEM_ALIGN_CENTER);
            return qtrue;
        }
        if (!strcmp(id,"jarTitle") || !strcmp(id,"jarMainTitle") ||
            !strcmp(id,"jarProfileTitle") || !strcmp(id,"jarPanelHeading")) {
            JAR_Label(item->text,r.x,r.y,fminf(499,r.w),r.h,item->textscale*1.16f,accent,ITEM_ALIGN_LEFT);
            return qtrue;
        }
        if (!strcmp(page,"jarMPCampaignSummary")) {
            // Read-only rows have a shared inset and an illuminated value,
            // with no rim or directional arrows suggesting an action.
            if (!strncmp(id,"name",4)) {
                DC->fillRect(r.x-3,r.y,r.w+40,r.h,plateInk);
                JAR_Label(item->text,r.x+4,r.y,r.w-8,r.h,.76f,plateText,ITEM_ALIGN_LEFT);
                return qtrue;
            }
            if (r.w==32) {
                const qboolean on = !strcmp(item->text,"On");
                DC->fillRect(r.x-2,r.y+4,2,r.h-8,on ? plateCyan : plateLine);
                JAR_Label(item->text,r.x+5,r.y,r.w-6,r.h,.78f,on ? plateCyan : plateDim,ITEM_ALIGN_LEFT);
                return qtrue;
            }
        }
        if (!strcmp(id,"pending") || !strcmp(id,"current")) {
            const qboolean clean = !strcmp(item->text,"All changes applied");
            const float *color = clean ? plateCyan : !strcmp(id,"pending") ? plateGold : plateSteel;
            if (clean) JAR_Mark(MARK_CHECK,r.x+8,r.y+r.h/2,16,color);
            JAR_Label(item->text,r.x+(clean ? 22 : 0),r.y,r.w-(clean ? 22 : 0),r.h,.8f,color,ITEM_ALIGN_LEFT);
            return qtrue;
        }
        if (!strcmp(id,"ruleLock") || (!strcmp(id,"change") && !Q_stricmpn(item->text,"Read only",9))) {
            JAR_Mark(MARK_LOCK,r.x+9,r.y+r.h/2,17,plateSteel);
            JAR_Label(item->text,r.x+23,r.y,r.w-23,r.h,.76f,plateSteel,ITEM_ALIGN_LEFT);
            return qtrue;
        }
        if (!strcmp(id,"partyHeader")) DC->fillRect(32,207,272,114,plateInk);
        if (!strcmp(id,"timing") || !strcmp(id,"partyHeader") || !strcmp(id,"jarPlayGroup") ||
            !strcmp(id,"jarSettingsGroup") ||
            !strcmp(id,"soloTab") || !strcmp(id,"partyTab") || !strcmp(id,"jarCreate") || !strcmp(id,"jarJoin")) {
            JAR_Label(item->text,r.x,r.y,r.w,r.h,.78f,accent,ITEM_ALIGN_LEFT);
            return qtrue;
        }
        if (!strcmp(id,"campNote") || !strcmp(id,"status") || !strcmp(id,"ruleHint") ||
            !strcmp(id,"jarHint") || !strcmp(id,"partyHint") || !strcmp(id,"interfaceHelp") || !strcmp(id,"interfaceMemory") ||
            !strcmp(id,"displayHelp") || !strcmp(id,"displayTrial") ||
            !strcmp(id,"scope") || !strcmp(id,"change") || !strcmp(id,"jarSubtitle") || !strcmp(id,"jarMainSubtitle")) {
            const char *text = item->text;
            const qboolean applied = !Q_stricmpn(text,"Applied",7) || !Q_stricmpn(text,"Already applied",15);
            if (applied) JAR_Mark(MARK_CHECK,r.x+8,r.y+r.h/2,16,plateCyan);
            JAR_Label(text,r.x+(applied ? 21 : 0),r.y,r.w-(applied ? 21 : 0),r.h,
                      fmaxf(.74f,item->textscale),applied ? plateCyan : plateSteel,ITEM_ALIGN_LEFT);
            return qtrue;
        }
        return qfalse;
    }
    if (item->iMenuFont != 5 || r.h < 18 || r.h > 54 || r.w < 40 || item->text2 ||
        item->window.style != WINDOW_STYLE_FILLED || item->window.flags & WINDOW_DECORATION) return qfalse;
    if (item->type == ITEM_TYPE_BUTTON) {
        if (!item->text || !*item->text || *item->text == '@') return qfalse;
    } else if (!item->cvar || (item->type != ITEM_TYPE_YESNO &&
               !(item->type == ITEM_TYPE_MULTI && item->typeData.multi) &&
               !((item->type == ITEM_TYPE_EDITFIELD || item->type == ITEM_TYPE_NUMERICFIELD) &&
                 item->typeData.edit))) return qfalse;

    const int kind = JAR_PlateKind(item,id,page);
    const qboolean disabled = JAR_Unavailable(item);
    const qboolean selected = item->window.borderColor[1]>.78f && item->window.borderColor[2]>.90f;
    const qboolean focus = !disabled && (item->window.flags & WINDOW_HASFOCUS);
    const qboolean hover = focus && (item->window.flags & WINDOW_MOUSEOVER) &&
        Rect_ContainsPoint(&r,DC->cursorx,DC->cursory);
    const int state = disabled ? PLATE_DISABLED : focus ? PLATE_HOT : selected ? PLATE_SELECTED : PLATE_IDLE;
    const float *ink = disabled ? plateDim : focus ? plateText : selected ? plateCyan :
        kind == PLATE_MAIN ? plateGold : kind == PLATE_WARNING ? plateRose : plateText;
    JAR_Plate(&r,kind,state);
    if (focus) JAR_Focus(&r,hover);
    if (item->type == ITEM_TYPE_BUTTON) JAR_Button(item,r,id,kind,ink,selected,disabled);
    else JAR_Setting(item,&r,kind,ink,focus,disabled);
    return qtrue;
}
