// Multiplayer menus use virtual 640x480 coordinates. Keep the controls in
// that space and counteract only the extra horizontal stretch on wide screens.
// GPL-2.0-only.
#pragma once

// Outside SET_MASK and independent of blink and shadow. Keep an invalid
// font handle invalid, including when the menu falls back to the stock font.
#define JAR_MENU_FONT_STYLE 0x20000000
static inline int JAR_MenuFontHandle(int font) {
    return font > 0 ? font | JAR_MENU_FONT_STYLE : font;
}

static inline float JAR_MenuFontWidthScale(int handle, int width, int height) {
    if (!(handle & JAR_MENU_FONT_STYLE) || width <= 0 || height <= 0)
        return 1.0f;
    const float ratio = (4.0f * height) / (3.0f * width);
    return ratio < 1.0f ? ratio : 1.0f;
}
