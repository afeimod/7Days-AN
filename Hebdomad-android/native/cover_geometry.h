#pragma once
#include <algorithm>
#include <cmath>

// Segment/AABB in world coordinates. Endpoints inside a prop do not count as
// cover: a shooter or target touching its own collision box must remain hittable.
inline bool cover_intersects(const float *from,const float *to,const float *box){
    float enter=0.f,leave=1.f;
    bool insideFrom=true,insideTo=true;
    for(int axis=0;axis<3;++axis){
        const float lo=box[axis],hi=box[axis+3];
        if(!std::isfinite(lo)||!std::isfinite(hi)||lo>=hi)return false;
        insideFrom&=from[axis]>=lo&&from[axis]<=hi;
        insideTo&=to[axis]>=lo&&to[axis]<=hi;
        const float delta=to[axis]-from[axis];
        if(std::fabs(delta)<1.e-6f){if(from[axis]<lo||from[axis]>hi)return false;}
        else {
            float a=(lo-from[axis])/delta,b=(hi-from[axis])/delta;
            if(a>b)std::swap(a,b);
            enter=std::max(enter,a);leave=std::min(leave,b);
            if(enter>leave)return false;
        }
    }
    return !insideFrom&&!insideTo&&enter>0.001f&&leave<0.999f;
}
