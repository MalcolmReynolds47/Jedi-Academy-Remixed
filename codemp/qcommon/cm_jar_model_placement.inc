// Stationary model test using native map leaves, brush sides and patch facets.
// Included after CM_WalkBoxLeafs. GPL-2.0-only.
#include "jar_mp_hull_position.h"
#include "cm_patch.h"

bool CM_ModelPlacement(const JarSweepHull& shape, const vec3_t origin, clipHandle_t model,
                       const vec3_t brushOrigin, const vec3_t brushAngles, int mask, float tolerance) {
    clipMap_t* map;
    const cmodel_t* cmod = CM_ClipHandleToModel(model,&map);
    if (!map->numNodes) return true;

    vec3_t basis[3], delta, localOrigin, bounds[2];
    AnglesToAxis(brushAngles,basis);
    VectorSubtract(origin,brushOrigin,delta);
    for (int axis=0; axis<3; ++axis) {
        localOrigin[axis]=DotProduct(delta,basis[axis]);
        float low=DotProduct(shape.points[0],basis[axis]), high=low;
        for (int i=1; i<shape.pointCount; ++i) {
            const float p=DotProduct(shape.points[i],basis[axis]);
            low=std::min(low,p); high=std::max(high,p);
        }
        bounds[0][axis]=localOrigin[axis]+low;
        bounds[1][axis]=localOrigin[axis]+high;
    }
    jar::placement::Hull hull(shape);
    const auto plane=[&](const float* n, float dist, int sign) {
        jar::placement::Plane p;
        for (int a=0; a<3; ++a)
            p.normal[a]=sign*(n[0]*basis[0][a]+n[1]*basis[1][a]+n[2]*basis[2][a]);
        p.dist=sign*(dist-DotProduct(localOrigin,n));
        return p;
    };
    const auto near=[&](const vec3_t low,const vec3_t high) {
        for (int a=0; a<3; ++a)
            if (low[a]>bounds[1][a] || high[a]<bounds[0][a]) return false;
        return true;
    };
    ++map->checkcount;
    const auto blocked=[&](const cLeaf_t& leaf) {
        for (int i=0; i<leaf.numLeafBrushes; ++i) {
            auto& b=map->brushes[map->leafbrushes[leaf.firstLeafBrush+i]];
            if (b.checkcount==map->checkcount || !(b.contents&mask)) continue;
            b.checkcount=map->checkcount;
            if (near(b.bounds[0],b.bounds[1]) && hull.Overlaps(b.numsides,[&](int s) {
                const auto& p=*b.sides[s].plane;
                return plane(p.normal,p.dist,1);
            },tolerance)) return true;
        }
        if (cm_noCurves->integer) return false;
        for (int i=0; i<leaf.numLeafSurfaces; ++i) {
            auto* patch=map->surfaces[map->leafsurfaces[leaf.firstLeafSurface+i]];
            if (!patch || patch->checkcount==map->checkcount || !(patch->contents&mask)) continue;
            patch->checkcount=map->checkcount;
            const auto& pc=*patch->pc;
            if (!near(pc.bounds[0],pc.bounds[1])) continue;
            for (int f=0; f<pc.numFacets; ++f) {
                const auto& facet=pc.facets[f];
                if (hull.Overlaps(facet.numBorders+1,[&](int s) {
                    const int index=s?facet.borderPlanes[s-1]:facet.surfacePlane;
                    const float* p=pc.planes[index].plane;
                    return plane(p,p[3],s && facet.borderInward[s-1]?-1:1);
                },tolerance)) return true;
            }
        }
        return false;
    };
    if (model) return blocked(cmod->leaf);
    bool hit=false;
    for (int a=0; a<3; ++a) { bounds[0][a]-=1; bounds[1][a]+=1; }
    CM_WalkBoxLeafs(bounds[0],bounds[1],0,[&](int node) {
        if (!hit) hit=blocked(map->leafs[-1-node]);
    });
    return hit;
}
