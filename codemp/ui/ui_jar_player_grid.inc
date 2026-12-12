// The multiplayer profile uses a four-column grid. Scroll positions are
// always the first card of a row, including on the last, partial page.
// GPL-2.0-only.
#include "qcommon/jar_ui_palette.h"

enum { PLAYER_COLUMNS = 4, PLAYER_ROWS = 2, PLAYER_CARDS = PLAYER_COLUMNS * PLAYER_ROWS };
#include "ui_jar_portraits.inc"

static int PlayerLastPage(int count)
{
	const int rows = (count + PLAYER_COLUMNS - 1) / PLAYER_COLUMNS;
	return rows > PLAYER_ROWS ? (rows - PLAYER_ROWS) * PLAYER_COLUMNS : 0;
}

static int PlayerCardAt(const itemDef_t *item, int count)
{
	const listBoxDef_t *list = item->typeData.listbox;
	const float x = DC->cursorx - item->window.rect.x - 1;
	const float y = DC->cursory - item->window.rect.y - 1;
	if (x < 0 || y < 0 || x >= PLAYER_COLUMNS * list->elementWidth || y >= PLAYER_ROWS * list->elementHeight)
		return -1;
	const int index = list->startPos + PLAYER_COLUMNS * (int)(y / list->elementHeight) + (int)(x / list->elementWidth);
	return index < count ? index : -1;
}

static qboolean PlayerGridKey(itemDef_t *item, int key, int count)
{
	listBoxDef_t *list = item->typeData.listbox;
	const int last = PlayerLastPage(count);
	int next = item->cursorPos, step = 0;
	switch (key) {
	case A_HOME: case A_KP_7: list->startPos = 0; return qtrue;
	case A_END: case A_KP_1: list->startPos = last; return qtrue;
	case A_MWHEELUP: step = -PLAYER_COLUMNS; break;
	case A_MWHEELDOWN: step = PLAYER_COLUMNS; break;
	case A_PAGE_UP: case A_KP_9: step = -PLAYER_CARDS; break;
	case A_PAGE_DOWN: case A_KP_3: step = PLAYER_CARDS; break;
	case A_CURSOR_UP: case A_KP_8: next -= PLAYER_COLUMNS; break;
	case A_CURSOR_DOWN: case A_KP_2: next += PLAYER_COLUMNS; break;
	case A_CURSOR_LEFT: case A_KP_4: --next; break;
	case A_CURSOR_RIGHT: case A_KP_6: ++next; break;
	case A_MOUSE1: case A_MOUSE2:
		if (DC->cursorx >= item->window.rect.x + item->window.rect.w - SCROLLBAR_SIZE) {
			if (!last) return qfalse;
			const int thumb = Item_ListBox_ThumbPosition(item);
			if (DC->cursory < item->window.rect.y + SCROLLBAR_SIZE) step = -PLAYER_COLUMNS;
			else if (DC->cursory >= item->window.rect.y + item->window.rect.h - SCROLLBAR_SIZE) step = PLAYER_COLUMNS;
			else if (DC->cursory < thumb) step = -PLAYER_CARDS;
			else if (DC->cursory >= thumb + SCROLLBAR_SIZE) step = PLAYER_CARDS;
			else return qtrue;
		} else {
			next = PlayerCardAt(item, count);
			if (next < 0) return qfalse;
		}
		break;
	default: return qfalse;
	}
	if (step) {
		list->startPos = Com_Clampi(0, last, list->startPos + step);
		return qtrue;
	}
	if (count <= 0) return qfalse;
	if (key != A_MOUSE1 && key != A_MOUSE2 &&
		(item->cursorPos < list->startPos || item->cursorPos >= list->startPos + PLAYER_CARDS))
		next = list->startPos;
	next = Com_Clampi(0, count - 1, next);
	if (!DC->feederSelection(item->special, next, item)) return qfalse;
	item->cursorPos = list->cursorPos = next;
	if (next < list->startPos)
		list->startPos = next - next % PLAYER_COLUMNS;
	if (next >= list->startPos + PLAYER_CARDS)
		list->startPos = next - next % PLAYER_COLUMNS - PLAYER_CARDS + PLAYER_COLUMNS;
	return qtrue;
}

static const vec4_t playerText = JAR_UI_TEXT, playerMuted = JAR_UI_MUTED;
static const vec4_t playerEdge = JAR_UI_EDGE, playerAccent = JAR_UI_ACCENT;
static const vec4_t playerPanel = JAR_UI_PANEL, playerHover = {.07f, .16f, .23f, 1};

static void PlayerCaption(const itemDef_t *item, const char *text, float x, float y,
                          float width, float scale, const vec4_t color)
{
	const int pixels = DC->textWidth(text, scale, item->iMenuFont);
	if (pixels > width - 6) scale *= (width - 6) / pixels;
	x += (width - DC->textWidth(text, scale, item->iMenuFont)) * .5f;
	vec4_t ink;
	memcpy(ink, color, sizeof(ink));
	DC->drawText(x, y, scale, ink, text, 0, 0, ITEM_TEXTSTYLE_SHADOWED, item->iMenuFont);
}

static const char *PlayerTitle(char *name)
{
	if (!Q_stricmp(name, "atst")) return "AT-ST";
	if (!Q_stricmp(name, "r2d2")) return "R2-D2";
	if (!Q_stricmp(name, "r5d2")) return "R5-D2";
	if (!Q_stricmp(name, "jar_mouse")) return "Mouse Droid";
	if (!Q_stricmp(name, "jar_remote")) return "Remote";
	for (char *p = name; *p; ++p) {
		if (*p == '_') *p = ' ';
		if ((p == name || p[-1] == ' ') && *p >= 'a' && *p <= 'z')
			*p -= 'a' - 'A';
	}
	return name;
}

static void DrawPlayerGrid(itemDef_t *item, int count)
{
	listBoxDef_t *list = item->typeData.listbox;
	const rectDef_t *rect = &item->window.rect;
	const float w = list->elementWidth, h = list->elementHeight;
	const int last = PlayerLastPage(count);
	list->startPos = Com_Clampi(0, last, list->startPos);
	list->startPos -= list->startPos % PLAYER_COLUMNS;
	list->endPos = Com_Clampi(0, count, list->startPos + PLAYER_CARDS);
	item->cursorPos = -1;
	if (!count) {
		PlayerCaption(item, "No matching characters", rect->x, rect->y + 72, rect->w, .8f, playerText);
		PlayerCaption(item, "Try another name or team color.", rect->x, rect->y + 97, rect->w, .64f, playerMuted);
		return;
	}
	const int hover = PlayerCardAt(item, count);
	char selected[MAX_QPATH], range[48];
	DC->getCVarString("model", selected, sizeof(selected));
	if (!strchr(selected, '/') && strlen(selected) + sizeof("/default") <= sizeof(selected))
		Q_strcat(selected, sizeof(selected), "/default");
	Com_sprintf(range, sizeof(range), "%d to %d  of  %d", list->startPos + 1, list->endPos, count);
	PlayerCaption(item, range, rect->x + rect->w - 120, rect->y - 17, 120, .69f, playerMuted);
	for (int i = list->startPos; i < list->endPos; ++i) {
		qhandle_t icons[3];
		const char *key = DC->feederItemText(item->special, i, 0, &icons[0], &icons[1], &icons[2]);
		if (!key || !*key) continue;
		const int slot = i - list->startPos;
		const float x = rect->x + 1 + (slot % PLAYER_COLUMNS) * w;
		const float y = rect->y + 1 + (slot / PLAYER_COLUMNS) * h;
		const qboolean active = !Q_stricmp(selected, key);
		if (active) item->cursorPos = i;
		DC->fillRect(x, y, w - 2, h - 2, (active || hover == i) ? playerHover : playerPanel);
		const qhandle_t image = DC->feederItemImage(item->special, i);
		if (image) {
			const float size = fminf((w - 8) * DC->xscale, (h - 33) * DC->yscale);
			const float dx = size / DC->xscale, dy = size / DC->yscale;
			DC->drawHandlePic(x + (w - 2 - dx) / 2, y + (h - 27 - dy) / 2, dx, dy, image);
		} else {
			DrawPlayerBody(key, i, x + 3, y + 3, w - 8, h - 33);
		}
		char title[MAX_QPATH];
		const qboolean adapted = !Q_stricmpn(key, "jar_player_", 11);
		Q_strncpyz(title, adapted ? key + 11 : key, sizeof(title));
		char *skin = strchr(title, '/');
		if (skin) *skin++ = '\0';
		const char *variant = (!skin || !Q_stricmp(skin, "default")) ?
			(adapted ? "Player size" : "Default") : PlayerTitle(skin);
		PlayerCaption(item, PlayerTitle(title), x, y + h - 30, w - 2, .84f, playerText);
		PlayerCaption(item, variant, x, y + h - 17, w - 2, .68f, active ? playerAccent : playerMuted);
		DC->drawRect(x, y, w - 2, h - 2, active ? 2 : 1,
		             active ? playerAccent : (hover == i ? playerMuted : playerEdge));
	}
	if (last) {
		const float x = rect->x + rect->w - SCROLLBAR_SIZE - 1;
		DC->fillRect(x + 6, rect->y + 4, 4, rect->h - 8, playerEdge);
		DC->fillRect(x + 2, Item_ListBox_ThumbDrawPosition(item), 12, SCROLLBAR_SIZE, playerAccent);
		PlayerCaption(item, "^", x, rect->y, SCROLLBAR_SIZE, .7f, playerText);
		PlayerCaption(item, "v", x, rect->y + rect->h - SCROLLBAR_SIZE, SCROLLBAR_SIZE, .65f, playerText);
	}
}
