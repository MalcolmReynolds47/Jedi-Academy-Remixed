// Original Galak art, following replicated server attack phase. GPL-2.0-only.
// MP does not support SP's entity-relative trace-line primitive, so the beam is
// traced each rendered frame; the original muzzle particles follow its bolt.
static void CG_JAR_GalakShield(centity_t *cent, const vec3_t angles) {
 mdxaBone_t emitter;
 refEntity_t shield;
 int axis;
 int bolt = trap->G2API_AddBolt(cent->ghoul2, 0, "*antenna_effect");
 if (bolt < 0 || !trap->G2API_GetBoltMatrix(cent->ghoul2, 0, bolt, &emitter,
     angles, cent->lerpOrigin, cg.time, cgs.gameModels, cent->modelScale)) return;
 if (!cgs.media.galakShieldModel)
  cgs.media.galakShieldModel = trap->R_RegisterModel("models/jar/galak_shield.md3");
 if (!cgs.media.galakShieldModel) return;
 memset(&shield, 0, sizeof(shield));
 shield.reType = RT_MODEL;
 shield.hModel = cgs.media.galakShieldModel;
 BG_GiveMeVectorFromMatrix(&emitter, ORIGIN, shield.origin);
 VectorCopy(shield.origin, shield.oldorigin);
 for (axis = 0; axis < 3; ++axis) {
  float scale = cent->modelScale[axis];
  shield.axis[axis][axis] = scale ? scale : 1.0f;
  if (shield.axis[axis][axis] != 1.0f) shield.nonNormalizedAxes = qtrue;
 }
 memset(shield.shaderRGBA, 255, sizeof(shield.shaderRGBA));
 trap->R_AddRefEntityToScene(&shield);
}

static void CG_JAR_GalakEffects(centity_t *cent) {
 static int lastEmission[MAX_GENTITIES];
 unsigned phase;
 int number,bolt,effect;
 mdxaBone_t matrix;
 vec3_t angles,origin,direction,end;
 trace_t trace;
 refEntity_t beam;
 if(cent->currentState.NPC_class!=CLASS_GALAKMECH || !cent->ghoul2 ||
    (cent->currentState.eFlags&EF_DEAD)) return;
 number=cent->currentState.number;
 if(number<0||number>=MAX_GENTITIES) return;
 VectorCopy(cent->lerpAngles,angles); angles[PITCH]=angles[ROLL]=0;
 if (cent->currentState.surfacesOn & JAR_GALAK_SHIELD) CG_JAR_GalakShield(cent, angles);
 phase=(unsigned)cent->currentState.surfacesOn & JAR_GALAK_BEAM_MASK;
 if(!phase) { lastEmission[number]=0; return; }
 bolt=trap->G2API_AddBolt(cent->ghoul2,0,"*flashc");
 if(bolt<0 || !trap->G2API_GetBoltMatrix(cent->ghoul2,0,bolt,&matrix,
    angles,cent->lerpOrigin,cg.time,cgs.gameModels,cent->modelScale)) return;
 BG_GiveMeVectorFromMatrix(&matrix,ORIGIN,origin);
 BG_GiveMeVectorFromMatrix(&matrix,NEGATIVE_Y,direction);
 if(phase & JAR_GALAK_FIRING) {
  VectorMA(origin,1024,direction,end);
  CG_Trace(&trace,origin,NULL,NULL,end,number,MASK_SHOT);
  if(!trace.startsolid && !trace.allsolid) {
   memset(&beam,0,sizeof(beam)); beam.reType=RT_LINE;
   VectorCopy(origin,beam.origin); VectorCopy(trace.endpos,beam.oldorigin);
   beam.radius=8; beam.shaderTexCoord[0]=beam.shaderTexCoord[1]=1;
   memset(beam.shaderRGBA,255,sizeof(beam.shaderRGBA));
   beam.customShader=trap->R_RegisterShader("gfx/misc/blueLine");
   trap->R_AddRefEntityToScene(&beam);
  }
 }
 if(lastEmission[number] && cg.time>=lastEmission[number] && cg.time-lastEmission[number]<100) return;
 effect=trap->FX_RegisterEffect(phase&JAR_GALAK_FIRING?
   "galak/trace_beam_follow":"galak/beam_warmup_follow");
 trap->FX_PlayBoltedEffectID(effect,origin,cent->ghoul2,bolt,number,0,0,qtrue);
 if((phase&JAR_GALAK_FIRING) && !trace.startsolid && !trace.allsolid && trace.fraction<1)
  trap->FX_PlayEffectID(trap->FX_RegisterEffect("galak/spark"),trace.endpos,trace.plane.normal,-1,-1,qfalse);
 lastEmission[number]=cg.time;
}
