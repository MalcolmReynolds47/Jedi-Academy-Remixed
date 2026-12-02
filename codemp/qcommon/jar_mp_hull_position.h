// Stationary convex intersection in brush-local coordinates. GPL-2.0-only.
#pragma once
#include "../../shared/qcommon/jar_sweep_hull.h"
#include <array>
#include <limits>
#include <vector>

namespace jar { namespace placement {
using Vector = std::array<double, 3>;
struct Plane { Vector normal; double dist; };

inline double Dot(const Vector& a, const Vector& b) {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}
inline Vector AddScaled(Vector a, const Vector& b, double scale) {
    for (int i=0; i<3; ++i) a[i] += b[i]*scale;
    return a;
}
inline Vector Cross(const Vector& a, const Vector& b) {
    return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
}
inline Vector V(const float* point) { return {point[0], point[1], point[2]}; }

// The previous half-spaces have a common point, but it falls beyond the new
// plane. A common point for all constraints must then exist on this plane.
// Intersecting a second boundary reduces the remaining search to an interval.
inline bool FitToPlane(const std::vector<Plane>& planes, size_t i, Vector& point) {
    constexpr double epsilon = 1e-7;
    const Plane& a = planes[i];
    const double length2 = Dot(a.normal, a.normal);
    point = AddScaled(point, a.normal, (a.dist-Dot(a.normal,point))/length2);
    for (size_t j=0; j<i; ++j) {
        const Plane& b = planes[j];
        const double outside = Dot(b.normal,point)-b.dist;
        if (outside <= epsilon) continue;
        const Vector direction = Cross(a.normal,b.normal);
        const Vector tangent = Cross(direction,a.normal);
        const double denom = Dot(direction,direction);
        if (denom < 1e-18) return false;
        point = AddScaled(point,tangent,-outside/denom);
        double low = -std::numeric_limits<double>::infinity(), high = -low;
        for (size_t k=0; k<j; ++k) {
            const Plane& p = planes[k];
            const double room = p.dist-Dot(p.normal,point);
            const double speed = Dot(p.normal,direction);
            if (std::fabs(speed)<1e-14) {
                if (room < -epsilon) return false;
            } else if (speed>0) {
                high = std::min(high,(room+epsilon)/speed);
            } else {
                low = std::max(low,(room+epsilon)/speed);
            }
        }
        if (low>high) return false;
        point = AddScaled(point,direction,std::max(low,std::min(high,0.0)));
    }
    return true;
}

class Hull {
    std::vector<Plane> planes;
    size_t modelFaces;
    std::vector<Vector> points;
    Vector center{};
public:
    explicit Hull(const JarSweepHull& shape) {
        for (int i=0; i<shape.pointCount; ++i) {
            points.push_back(V(shape.points[i]));
            center=AddScaled(center,points.back(),1.0/shape.pointCount);
        }
        for (int i=0; i<shape.faceCount; ++i) {
            const Vector normal=V(shape.faces[i]);
            double high=Dot(normal,points.front());
            for (const auto& p:points) high=std::max(high,Dot(normal,p));
            planes.push_back({normal,high});
        }
        modelFaces=planes.size();
    }
    template<class Side>
    bool Overlaps(int count, const Side& side, double tolerance) {
        planes.resize(modelFaces);
        for (int i=0; i<count; ++i) {
            Plane p=side(i);
            double low=Dot(p.normal,points.front()), high=low;
            for (const auto& point:points) {
                const double projection=Dot(p.normal,point);
                low=std::min(low,projection);
                high=std::max(high,projection);
            }
            const double depth=p.dist-low;
            // Solver contact must cross the boundary. A small object wholly
            // behind a wall stays blocked even if buried by less than the slop.
            if (depth < 0 || (tolerance>0 && depth<=tolerance && high>=p.dist)) return false;
            planes.push_back(p);
        }
        // Brush-face support alone misses separating model faces and edges.
        // Test the actual unshrunk volumes after the shallow-contact check.
        Vector witness=center;
        for (size_t i=modelFaces; i<planes.size(); ++i) {
            if (Dot(planes[i].normal,witness)>planes[i].dist+1e-7 &&
                !FitToPlane(planes,i,witness)) return false;
        }
        return count>0;
    }
};
} }
