// Patrol vision on a dedicated server uses the map's light grid. Match
// the SP renderer at default brightness without consulting any client.
#include "qcommon/qfiles.h"

typedef struct {
	int size[3];
	vec3_t first, scale;
	dgrid_t *samples;
	unsigned short *indices;
	int styleStamp[MAX_LIGHT_STYLES];
	vec3_t styles[MAX_LIGHT_STYLES];
} npcGrid_t;

static npcGrid_t sightGrid;

void NPC_ClearLightGrid(void)
{
	free(sightGrid.indices);
	free(sightGrid.samples);
	memset(&sightGrid, 0, sizeof(sightGrid));
}

static qboolean NPC_GridLump(const dheader_t *h, int fileSize, int id, int stride, int limit, lump_t *out)
{
	out->fileofs = LittleLong(h->lumps[id].fileofs);
	out->filelen = LittleLong(h->lumps[id].filelen);
	return out->fileofs >= (int)sizeof(*h) && out->fileofs <= fileSize &&
		out->filelen > 0 && out->filelen <= fileSize - out->fileofs &&
		out->filelen % stride == 0 && out->filelen / stride <= limit;
}

static qboolean NPC_ReadLightGrid(fileHandle_t file, int size)
{
	dheader_t h;
	dmodel_t world;
	lump_t models, samples, indices;
	if (size < (int)sizeof(h) || trap->FS_Read(&h, sizeof(h), file) != sizeof(h) ||
		LittleLong(h.ident) != BSP_IDENT || LittleLong(h.version) != BSP_VERSION ||
		!NPC_GridLump(&h, size, LUMP_MODELS, sizeof(world), MAX_MAP_MODELS, &models) ||
		!NPC_GridLump(&h, size, LUMP_LIGHTGRID, sizeof(dgrid_t), MAX_MAP_LIGHTGRID, &samples) ||
		!NPC_GridLump(&h, size, LUMP_LIGHTARRAY, sizeof(unsigned short), MAX_MAP_LIGHTGRID_ARRAY, &indices))
		return qfalse;

	const int count = samples.filelen / sizeof(dgrid_t);
	const int cells = indices.filelen / sizeof(unsigned short);
	sightGrid.samples = malloc(samples.filelen);
	sightGrid.indices = malloc(indices.filelen);
	if (!sightGrid.samples || !sightGrid.indices)
		return qfalse;

	// The game filesystem can read a compressed map sequentially. Read
	// the three lumps in file order, keeping only model zero and the grid.
	typedef struct { int offset, length; void *data; } part_t;
	part_t parts[] = {
		{ models.fileofs, sizeof(world), &world },
		{ samples.fileofs, samples.filelen, sightGrid.samples },
		{ indices.fileofs, indices.filelen, sightGrid.indices }
	};
	int at = sizeof(h);
	for (int i = 0; i < 3; ++i)
	{
		for (int j = i + 1; j < 3; ++j)
			if (parts[j].offset < parts[i].offset)
			{
				part_t tmp = parts[i];
				parts[i] = parts[j];
				parts[j] = tmp;
			}
		if (parts[i].offset < at)
			return qfalse;
		while (at < parts[i].offset)
		{
			byte discard[32768];
			const int n = Q_min(parts[i].offset - at, (int)sizeof(discard));
			if (trap->FS_Read(discard, n, file) != n)
				return qfalse;
			at += n;
		}
		if (trap->FS_Read(parts[i].data, parts[i].length, file) != parts[i].length)
			return qfalse;
		at += parts[i].length;
	}

	vec3_t spacing;
	G_SpawnVector("gridsize", "64 64 128", spacing);
	int product = 1;
	for (int k = 0; k < 3; ++k)
	{
		const double step = spacing[k];
		if (!(step > 0) || !isfinite(step))
			return qfalse;
		const double first = ceil(LittleFloat(world.mins[k]) / step);
		const double last = floor(LittleFloat(world.maxs[k]) / step);
		const double length = last - first + 1;
		if (!(length >= 1 && length <= cells / product))
			return qfalse;
		sightGrid.size[k] = (int)length;
		product *= sightGrid.size[k];
		sightGrid.first[k] = (float)(first * step);
		sightGrid.scale[k] = (float)(1.0 / step);
		if (!isfinite(sightGrid.first[k]) || !isfinite(sightGrid.scale[k]))
			return qfalse;
	}
	if (product != cells)
		return qfalse;
	for (int i = 0; i < cells; ++i)
	{
		sightGrid.indices[i] = (unsigned short)LittleShort(sightGrid.indices[i]);
		if (sightGrid.indices[i] >= count)
			return qfalse;
	}
	return qtrue;
}

void NPC_LoadLightGrid(void)
{
	NPC_ClearLightGrid();
	fileHandle_t file = 0;
	const int size = trap->FS_Open(level.mapname, &file, FS_READ);
	if (!file)
		return;
	if (!NPC_ReadLightGrid(file, size))
		NPC_ClearLightGrid();
	trap->FS_Close(file);
}

// The client advances the three channels of a light style every 50 ms.
// Read the server's current styles so a switched light also affects sight.
static const float *NPC_LightStyle(int style)
{
	if (style < 0 || style >= MAX_LIGHT_STYLES)
		return NULL;
	const int stamp = level.time / 50;
	if (sightGrid.styleStamp[style] != stamp + 1)
	{
		for (int c = 0; c < 3; ++c)
		{
			char pattern[MAX_QPATH];
			trap->GetConfigstring(CS_LIGHT_STYLES + style * 3 + c, pattern, sizeof(pattern));
			const int n = (int)strlen(pattern);
			const int sample = n ? pattern[stamp % n] : 'z';
			sightGrid.styles[style][c] = (int)(Com_Clamp(0, 25, sample - 'a') * (255.0f / 25)) / 255.0f;
		}
		sightGrid.styleStamp[style] = stamp + 1;
	}
	return sightGrid.styles[style];
}

static qboolean NPC_SampleLight(const vec3_t point, vec3_t directed, vec3_t ambient, vec3_t normal)
{
	if (!sightGrid.indices)
		return qfalse;

	int low[3], high[3];
	vec3_t fraction;
	for (int k = 0; k < 3; ++k)
	{
		const double offset = ((double)point[k] - sightGrid.first[k]) * sightGrid.scale[k];
		const int last = sightGrid.size[k] - 1;
		if (!isfinite(offset))
			return qfalse;
		const double v = offset < 0 ? 0 : (offset > last ? last : offset);
		low[k] = (int)v;
		high[k] = low[k] + (low[k] < last);
		fraction[k] = (float)(v - low[k]);
	}

	VectorClear(directed);
	if (ambient) VectorClear(ambient);
	if (normal) VectorClear(normal);
	float total = 0;
	for (int corner = 0; corner < 8; ++corner)
	{
		int cell = 0;
		float weight = 1;
		for (int k = 2; k >= 0; --k)
		{
			const int upper = corner & (1 << k);
			cell = cell * sightGrid.size[k] + (upper ? high[k] : low[k]);
			weight *= upper ? fraction[k] : 1.0f - fraction[k];
		}
		const dgrid_t *sample = &sightGrid.samples[sightGrid.indices[cell]];
		if (weight <= 0 || sample->styles[0] == LS_LSNONE)
			continue;
		total += weight;
		for (int j = 0; j < MAXLIGHTMAPS && sample->styles[j] != LS_LSNONE; ++j)
		{
			const float *style = NPC_LightStyle(sample->styles[j]);
			if (!style)
				return qfalse;
			for (int c = 0; c < 3; ++c)
			{
				const float factor = weight * style[c];
				directed[c] += factor * sample->directLight[j][c];
				if (ambient)
					ambient[c] += factor * sample->ambientLight[j][c];
			}
		}
		if (normal)
		{
			const float lat = sample->latLong[1] * (2.0f * M_PI / 256.0f);
			const float lng = sample->latLong[0] * (2.0f * M_PI / 256.0f);
			normal[0] += weight * cosf(lat) * sinf(lng);
			normal[1] += weight * sinf(lat) * sinf(lng);
			normal[2] += weight * cosf(lng);
		}
	}
	if (total <= 0)
		return qfalse;
	VectorScale(directed, 1.0f / total, directed);
	if (ambient) VectorScale(ambient, 1.0f / total, ambient);
	if (normal) VectorNormalize(normal);
	return qtrue;
}

float NPC_ActorLight(const gentity_t *target)
{
	vec3_t direct;
	if (!NPC_SampleLight(target->r.currentOrigin, direct, NULL, NULL))
		return 255.0f;
	const playerState_t *ps = &target->client->ps;
	// SP uses the brightest channel and up to 200 units for an extended
	// blade. MP exposes the authoritative on/off state on the server.
	const qboolean saber = ps->weapon == WP_SABER && !ps->saberInFlight && ps->saberHolstered != 2;
	return fmaxf(direct[0], fmaxf(direct[1], direct[2])) + (saber ? 200.0f : 0.0f);
}

static float G_GetLightLevel(const vec3_t pos, const vec3_t fromDir)
{
	vec3_t ambient, direct, normal, view;
	if (!NPC_SampleLight(pos, direct, ambient, normal))
		return 255.0f;
	VectorNormalize2(fromDir, view);
	return VectorLength(ambient) + VectorLength(direct) * DotProduct(normal, view);
}
