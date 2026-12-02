// Native image lookup shared with the hosting regression fixture. GPL-2.0-only.
#include "../rd-common/tr_map_preview.h"
#include <climits>

// Classic stores upload dimensions in 16-bit words and uses normalized 2D UVs.
static int R_MapPreviewDimension(int size)
{
	int result = 1;
	while (result <= size / 2) result *= 2;
	return result;
}

static int R_MapPreviewSample(int pixel, int quarter, int from, int to)
{
	return int((int64_t(4 * pixel + quarter) * from) / (4 * to));
}

// Use the renderer's four quarter-texel samples. Since neither axis grows,
// reading and writing in raster order can safely reuse the decoded RGBA buffer.
static void R_CompactMapPreview(byte *pixels, int width, int height, int outWidth, int outHeight)
{
	for (int y = 0; y < outHeight; ++y) {
		const byte *top = pixels + 4 * width * R_MapPreviewSample(y, 1, height, outHeight);
		const byte *bottom = pixels + 4 * width * R_MapPreviewSample(y, 3, height, outHeight);
		byte *out = pixels + 4 * outWidth * y;
		for (int x = 0; x < outWidth; ++x) {
			const int left = 4 * R_MapPreviewSample(x, 1, width, outWidth);
			const int right = 4 * R_MapPreviewSample(x, 3, width, outWidth);
			for (int c = 0; c < 4; ++c) {
				out[c] = (top[left + c] + top[right + c] +
				          bottom[left + c] + bottom[right + c]) / 4;
			}
			out += 4;
		}
	}
}

image_t	*R_FindImageFile( const char *name, qboolean mipmap, qboolean allowPicmip, qboolean allowTC, int glWrapClampMode ) {
	image_t	*image;
	int		width, height;
	byte	*pic;

	if (!name || ri.Cvar_VariableIntegerValue( "dedicated" ) )	// stop ghoul2 horribleness as regards image loading from server
	{
		return NULL;
	}

	// need to do this here as well as in R_CreateImage, or R_FindImageFile_NoLoad() may complain about
	//	different clamp parms used...
	//
	if(glConfig.clampToEdgeAvailable && glWrapClampMode == GL_CLAMP) {
		glWrapClampMode = GL_CLAMP_TO_EDGE;
	}

	image = R_FindImageFile_NoLoad(name, mipmap, allowPicmip, allowTC, glWrapClampMode );
	if (image) {
		return image;
	}

	//
	// load the pic from disk
	//
	R_LoadImage( name, &pic, &width, &height );
	if ( pic == NULL ) {                                    // if we dont get a successful load
		return NULL;                                        // bail
	}

	// Upload32 indexes RGBA pixels with signed integers.
	if (width <= 0 || height <= 0 || width > USHRT_MAX || height > USHRT_MAX ||
	    width > INT_MAX / 4 / height) {
		ri.Printf(PRINT_ALL, "Invalid image dimensions (%d,%d) for %s\n", width, height, name);
		Z_Free(pic);
		return NULL;
	}
	if ((width & (width - 1)) || (height & (height - 1))) {
		if (!R_IsMapPreview(name)) {
			ri.Printf(PRINT_ALL, "Refusing to load non-power-2-dims(%d,%d) pic \"%s\"...\n", width, height, name);
			Z_Free(pic);
			return NULL;
		}
		const int outWidth = R_MapPreviewDimension(width);
		const int outHeight = R_MapPreviewDimension(height);
		R_CompactMapPreview(pic, width, height, outWidth, outHeight);
		width = outWidth;
		height = outHeight;
	}

	image = R_CreateImage( ( char * ) name, pic, width, height, GL_RGBA, mipmap, allowPicmip, allowTC, glWrapClampMode );
	Z_Free( pic );
	return image;
}
