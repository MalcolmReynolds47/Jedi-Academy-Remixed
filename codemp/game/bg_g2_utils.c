/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// bg_g2_utils.c -- both games misc functions, all completely stateless
// only in game and cgame, NOT ui

#include "qcommon/q_shared.h"
#include "bg_public.h"

#if defined(_GAME)
	#include "g_local.h"
#elif defined(_CGAME)
	#include "cgame/cg_local.h"
#endif

qboolean BG_AttachToMonster(void *ghoul2, float yaw, vec3_t origin, int time, qhandle_t *modelList,
	vec3_t modelScale, int kind, qboolean inMouth, vec3_t out_origin, vec3_t out_angles, matrix3_t out_axis)
{
	mdxaBone_t	boltMatrix;
	int boltIndex;
	vec3_t rancAngles;
	matrix3_t localAxes;

	if (!ghoul2) return qfalse;
	const char *bone = kind == CLASS_SAND_CREATURE ? "*mouth" : (inMouth ? "jaw_bone" : "*r_hand");
	boltIndex = trap->G2API_AddBolt(ghoul2, 0, bone);
	VectorSet(rancAngles, 0, yaw, 0);
	if (boltIndex < 0 || !trap->G2API_GetBoltMatrix(ghoul2, 0, boltIndex, &boltMatrix, rancAngles, origin, time, modelList, modelScale))
		return qfalse;
	// Storing ent position, bolt position, and bolt axis
	if ( out_origin )
	{
		BG_GiveMeVectorFromMatrix( &boltMatrix, ORIGIN, out_origin );
	}
	if (!out_axis)
		out_axis = localAxes;
	// The sand creature's mouth has the same forward and up as a
	// gripping hand. Keep a right-handed basis for the victim mesh.
	if (inMouth)
	{
		BG_GiveMeVectorFromMatrix(&boltMatrix, POSITIVE_Z, out_axis[0]);
		BG_GiveMeVectorFromMatrix(&boltMatrix, NEGATIVE_Y, out_axis[1]);
		BG_GiveMeVectorFromMatrix(&boltMatrix, NEGATIVE_X, out_axis[2]);
	}
	else
	{
		BG_GiveMeVectorFromMatrix(&boltMatrix, NEGATIVE_Y, out_axis[0]);
		BG_GiveMeVectorFromMatrix(&boltMatrix, POSITIVE_X, out_axis[1]);
		BG_GiveMeVectorFromMatrix(&boltMatrix, POSITIVE_Z, out_axis[2]);
	}
	if (out_angles)
	{
		// Measure roll about the hand's forward vector. The pitch of up
		// alone would give an upright captive a 90 degree tilt.
		vec3_t up;
		vectoangles(out_axis[0], out_angles);
		AngleVectors(out_angles, NULL, NULL, up);
		out_angles[ROLL] = RAD2DEG(atan2f(DotProduct(up, out_axis[1]), DotProduct(up, out_axis[2])));
	}
	return qtrue;
}

#define	MAX_VARIANTS 8
qboolean BG_GetRootSurfNameWithVariant( void *ghoul2, const char *rootSurfName, char *returnSurfName, int returnSize )
{
	if ( !ghoul2 || !trap->G2API_GetSurfaceRenderStatus( ghoul2, 0, rootSurfName ) )
	{//see if the basic name without variants is on
		Q_strncpyz( returnSurfName, rootSurfName, returnSize );
		return qtrue;
	}
	else
	{//check variants
		int i;
		for ( i = 0; i < MAX_VARIANTS; i++ )
		{
			Com_sprintf( returnSurfName, returnSize, "%s%c", rootSurfName, 'a'+i );
			if ( !trap->G2API_GetSurfaceRenderStatus( ghoul2, 0, returnSurfName ) )
			{
				return qtrue;
			}
		}
	}
	Q_strncpyz( returnSurfName, rootSurfName, returnSize );
	return qfalse;
}

