// Exercise native image lookup with the client renderer imports, without GL.
#include "rd-vanilla/tr_local.h"
#include <cassert>
#include <cstdlib>
#include <cstdio>
#include <climits>

refimport_t ri{};
glconfig_t glConfig{};
static cvar_t actualMode{};
cvar_t* com_dedicated = &actualMode;
static int legacyMode, loads, creates, frees;
static bool cached, missing;
static int sourceWidth = 4, sourceHeight = 4, uploadWidth = 4, uploadHeight = 4;
static bool checkPixels;
static qboolean wantMip = qtrue;
static byte Colour(int x, int y, int channel) {
    return byte((x * 17 + y * 53) ^ ((channel + 1) * (x + y + 37)));
}
static void QDECL Print(int, const char*, ...) {}
static image_t testImage{};

int Cvar_VariableIntegerValue(const char* name) {
    if (!Q_stricmp(name, "dedicated")) return legacyMode;
    assert(!strcmp(name, "r_picmip"));
    return 3;
}
#include "../../codemp/client/cl_jar_renderer_mode.inc"

static image_t* R_FindImageFile_NoLoad(const char*, qboolean, qboolean, qboolean, int wrap) {
    assert(wrap == GL_CLAMP_TO_EDGE);
    return cached ? &testImage : nullptr;
}
void R_LoadImage(const char*, byte** pic, int* width, int* height) {
    ++loads;
    *width = sourceWidth;
    *height = sourceHeight;
    if (missing) { *pic = nullptr; return; }
    // Dimension-refusal fixtures intentionally have no backing pixels.
    size_t pixels = checkPixels ? size_t(sourceWidth) * sourceHeight : 16;
    *pic = static_cast<byte*>(calloc(pixels, 4));
    assert(*pic);
    if (checkPixels) {
        for (int y = 0; y < sourceHeight; ++y)
            for (int x = 0; x < sourceWidth; ++x)
                for (int c = 0; c < 4; ++c)
                    (*pic)[4 * (y * sourceWidth + x) + c] = Colour(x, y, c);
    }
}
image_t* R_CreateImage(const char*, const byte* pic, int width, int height,
                      GLenum format, qboolean mip, qboolean picmip, qboolean tc, int wrap, bool rectangle) {
    assert(pic && width == uploadWidth && height == uploadHeight && format == GL_RGBA);
    assert(wrap == GL_CLAMP_TO_EDGE && !rectangle && mip == wantMip && picmip == wantMip && tc == wantMip);
    if (checkPixels) {
        // Independent reference using the two quarter-pixel locations on each axis.
        for (int y = 0; y < height; ++y) {
            int y1 = int((y + .25) * sourceHeight / height);
            int y2 = int((y + .75) * sourceHeight / height);
            for (int x = 0; x < width; ++x) {
                int x1 = int((x + .25) * sourceWidth / width);
                int x2 = int((x + .75) * sourceWidth / width);
                for (int c = 0; c < 4; ++c) {
                    int sum = Colour(x1, y1, c) + Colour(x1, y2, c) + Colour(x2, y1, c) + Colour(x2, y2, c);
                    assert(pic[4 * (y * width + x) + c] == sum / 4);
                }
            }
        }
    }
    ++creates;
    return &testImage;
}
void Z_Free(void* p) { assert(p); ++frees; free(p); }
#include "../../codemp/rd-vanilla/tr_image_lookup.inc"

static image_t* Find(const char* name) {
    return R_FindImageFile(name, wantMip, wantMip, wantMip, GL_CLAMP);
}
static void CheckPreview(const char *path, int inputWidth, int inputHeight, int expectedWidth, int expectedHeight) {
    sourceWidth = inputWidth;
    sourceHeight = inputHeight;
    uploadWidth = expectedWidth;
    uploadHeight = expectedHeight;
    checkPixels = true;
    int previousCreates = creates, previousFrees = frees;
    assert(Find(path) == &testImage && creates == previousCreates + 1 && frees == previousFrees + 1);
    checkPixels = false;
}
static void CheckRejected(const char *path, int width, int height) {
    sourceWidth = width;
    sourceHeight = height;
    int previousCreates = creates, previousFrees = frees;
    assert(!Find(path) && creates == previousCreates && frees == previousFrees + 1);
}
int main() {
    ri.Printf = Print;
    glConfig.clampToEdgeAvailable = qtrue;
    // Reproduce the reported LAN failure through the original import binding.
    legacyMode = 1;
    ri.Cvar_VariableIntegerValue = Cvar_VariableIntegerValue;
    assert(!Find("textures/map/wall") && !loads && !creates);

    // The graphical client remains graphical regardless of a stale UI/config flag.
    ri.Cvar_VariableIntegerValue = CL_RendererCvarInteger;
    for (legacyMode = 0; legacyMode <= 2; ++legacyMode) {
        assert(CL_RendererCvarInteger("DeDiCaTeD") == 0);
        assert(CL_RendererCvarInteger("r_picmip") == 3);
        for (const char* name : {"textures/map/wall", "gfx/hud/health", "fonts/arial"}) {
            const int before = loads;
            assert(Find(name) == &testImage && loads == before + 1);
            assert(creates == loads && frees == loads);
        }
    }
    const int before = loads;
    cached = true;
    assert(Find("textures/map/wall") == &testImage && loads == before);
    cached = false;
    missing = true;
    assert(!Find("missing/image") && loads == before + 1 && creates == before);
    assert(!Find(nullptr) && loads == before + 1);
    missing = false;

    // Preserve genuine dedicated mode behavior and the server's direct import.
    for (actualMode.integer = 1; actualMode.integer <= 2; ++actualMode.integer) {
        assert(!Find("textures/map/wall") && loads == before + 1);
    }
    ri.Cvar_VariableIntegerValue = Cvar_VariableIntegerValue;
    for (legacyMode = 1; legacyMode <= 2; ++legacyMode) {
        assert(!Find("textures/map/wall") && loads == before + 1);
    }
    actualMode.integer = 0;
    ri.Cvar_VariableIntegerValue = CL_RendererCvarInteger;
    wantMip = qfalse; // R_RegisterShaderNoMip previews.
    CheckPreview("levelshots/jar_switchyard.png", 512, 320, 512, 256);
    CheckPreview("jar/mapshots/0011223344556677.tga", 144, 96, 128, 64);
    CheckPreview("LEVELSHOTS/narrow", 3, 1, 2, 1);
    CheckPreview("levelshots/tall", 1, 5, 1, 4);
    CheckPreview("levelshots/native", 8, 4, 8, 4);
    CheckRejected("textures/map/wall", 5, 3);
    CheckRejected("levelshots_backup/bad", 5, 3);
    CheckRejected("levelshots/empty", 0, 4);
    CheckRejected("jar/mapshots/negative", 5, INT_MIN);
    CheckRejected("levelshots/too_wide", 65536, 1);
    CheckRejected("levelshots/overflow", 65535, 65535);
    puts("PASS: authored and generated NPOT map previews retain picture coverage, alpha and sampling flags; invalid images are freed.");
    puts("PASS: reproduced LAN image suppression; graphical mode loads world/HUD/font images with stale dedicated 0/1/2; cache, missing files and dedicated behavior preserved.");
}
