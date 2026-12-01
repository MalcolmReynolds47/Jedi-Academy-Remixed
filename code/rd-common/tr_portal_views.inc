// Rend2 dynamic-poly portal traversal. GPL-2.0-only.
#include "tr_portal_monitor_feeds.h"

static qboolean R_AddPortablePortalView(const trRefdef_t*refdef,
                                        PortablePortalOrder order = PortablePortalOrder::Submission){
 PortablePanelCandidates<srfPoly_t> directViews(order);
 PortablePanelCandidates<srfPoly_t> candidates;
 for(int i=0;i<refdef->numPolys;++i){
  auto& poly=refdef->polys[i];
  if(!poly.jarPortal)continue;
  poly.jarSelected=false;
  poly.jarMonitorShader=0;
  if(!poly.jarPortal->mirror){
   candidates.Add(poly,*poly.jarPortal);
  }else{
   directViews.Add(poly,*poly.jarPortal);
  }
 }
 const auto* chosen=directViews.FirstAvailable([](srfPoly_t& poly){
  msurface_t surface{};
  surface.shader=R_GetShaderByHandle(poly.hShader);
  surface.data=reinterpret_cast<surfaceType_t*>(&poly);
  poly.jarSelected=R_MirrorViewBySurface(&surface,REFENTITYNUM_WORLD)!=qfalse;
  return poly.jarSelected;
 });
 if(chosen)R_SetupViewParms(refdef);
 PortableMonitorFeeds feeds;
 candidates.VisitAll([&](srfPoly_t& poly){
  msurface_t surface{};
  surface.shader=R_GetShaderByHandle(poly.hShader);
  surface.data=reinterpret_cast<surfaceType_t*>(&poly);
  const auto feed=feeds.Select(*poly.jarPortal,[&](int slot){
   return R_MirrorViewBySurface(&surface,REFENTITYNUM_WORLD,slot);
  });
  poly.jarMonitorShader=feed.shader;
  poly.jarSelected=feed.shader!=0;
  // Restore the player's clock and PVS for the next capture or authored mirror.
  if(feed.rendered)R_SetupViewParms(refdef);
 });
 return chosen?qtrue:qfalse;
}
