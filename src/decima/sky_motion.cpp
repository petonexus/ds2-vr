#include "decima/sky_motion.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace decima::sky {
namespace {
using V = std::array<double, 3>;
double Dot(V a, V b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
V Cross(V a, V b) {
    return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
}
V Scale(V a, double b) { return {a[0]*b,a[1]*b,a[2]*b}; }
V Plus(V a, V b) { return {a[0]+b[0],a[1]+b[1],a[2]+b[2]}; }

struct Lens {
    V x,y,z;
    double fx,fy,cx,cy;
    V place;
    double near_plane;
};

// The same picture drawn into a larger or smaller part of the targets. An eye drawn alone may be up to half as wide again as its tile
// (BuildEyeRecords), and both records tell of it alike.
bool SameShape(const std::array<int,4>& v, const std::array<int,4>& left, int width, int height) {
    const double wider=static_cast<double>(v[2])*height/(static_cast<double>(v[3])*width);
    return !v[0] && !v[1] && v[2]>=64 && v[2]<=8192 && v[3]>=16 && v[3]<=4096 && wider>1/1.53 && wider<1.53 &&
           (&v==&left || (!left[0] && !left[1] && v[3]==left[3] && std::abs(v[2]-2*left[2])<=16));
}

std::optional<Lens> At(const ProducedCamera& c, int width, int height, int offset) {
    const auto& m=c.camera.camera_to_projected;
    if (!(std::ranges::all_of(m, [](float f){return std::isfinite(f);}) &&
          std::abs(m[3])<1.e-6 && m[7]==1 && std::abs(m[11])<1.e-6 && std::abs(m[15])<1.e-6 &&
          std::abs(m[8])<1.e-6 && std::abs(m[2])<1.e-6 && std::abs(m[12])<1.e-6 && std::abs(m[14])<1.e-6 &&
          m[0]>.05 && m[0]<5 && m[10]>.05 && m[10]<5 && std::abs(m[4])<1 && std::abs(m[6])<1)) return {};
    const auto& f=c.camera.frustum;
    const auto vector=[](auto v) {return V{v[0],v[1],v[2]};};
    const V forward=vector(f.axis_forward), up=vector(f.axis_up);
    if (!(std::abs(Dot(forward,forward)-1)<.001 && std::abs(Dot(up,up)-1)<.001 &&
          std::abs(Dot(forward,up))<.001)) return {};
    return Lens{Cross(forward,up),forward,up,.5*width*m[0],.5*height*m[10],
                .5*width*(1.+m[4])-offset,.5*height*(1.-m[6]),vector(f.position),-m[13]};
}

bool Warp(const Lens& old, const Lens& eye, float* rows, float* closer, int width, int height, const VectorScale& scale, double alike) {
    if (!(Dot(old.y,eye.y)>alike && Dot(old.z,eye.z)>alike)) return false;

    // A direction, not a nearby world point. Translation and the interocular offset drop out.
    const V x=Scale(eye.x,1./eye.fx), y=Scale(eye.z,-1./eye.fy);
    const V z=Plus(eye.y,Plus(Scale(x,-eye.cx),Scale(y,-eye.cy)));
    const V axes[]{x,y,z};
    const V u=Plus(Scale(old.x,old.fx),Scale(old.y,old.cx));
    const V v=Plus(Scale(old.z,-old.fy),Scale(old.y,old.cy));
    for (int i=0;i<3;++i) {
        rows[i]=static_cast<float>(Dot(u,axes[i]));
        rows[i+4]=static_cast<float>(Dot(v,axes[i]));
        rows[i+8]=static_cast<float>(Dot(old.y,axes[i]));
    }
    rows[3]=1.f/(static_cast<float>(width)*scale[0]);
    rows[7]=1.f/(static_cast<float>(height)*scale[1]);
    rows[11]=0;
    // The depth is the near plane over the distance. Twenty metres in a frame is another place, not a step.
    const V way{eye.place[0]-old.place[0],eye.place[1]-old.place[1],eye.place[2]-old.place[2]};
    const bool step=eye.near_plane>1.e-4 && Dot(way,way)<400;
    const V* from[]{&u,&v,&old.y};
    for (int i=0;i<3;++i) closer[i]=step ? static_cast<float>(Dot(*from[i],way)/eye.near_plane) : 0.f;
    closer[3]=0;
    return true;
}

std::array<float,4> Spans(const Lens& eye, int width, int height) {
    return {static_cast<float>(-eye.cx/eye.fx), static_cast<float>((width-eye.cx)/eye.fx),
            static_cast<float>((eye.cy-height)/eye.fy), static_cast<float>(eye.cy/eye.fy)};
}
}  // namespace

std::optional<Stereo> Read(const EyeRecords& eyes, std::uint32_t serial) noexcept {
    const auto l=ProducedFromCopy(eyes.left().bytes), r=ProducedFromCopy(eyes.right().bytes);
    if (!l || !r) return {};
    return Stereo{serial,{*l,*r}};
}

std::optional<Sight> SightOf(const Stereo& eyes, std::size_t tile, dlss::Size drawn) noexcept {
    if (tile > 1 || drawn.width<64 || drawn.height<16) return {};
    const int width=drawn.width/2, side=static_cast<int>(tile);
    const auto eye=At(eyes.eyes[tile],(side+1)*width,drawn.height,side*width);
    if (!eye) return {};
    return Sight{eye->x,eye->z,eye->y,eye->place,Spans(*eye,width,drawn.height),static_cast<float>(eye->near_plane/2)};
}

std::optional<Transfer> Between(const Stereo& previous, const Stereo& current, dlss::Size drawn,
                                const dlss::Constants& left, const dlss::Constants& right, double alike) noexcept {
    const auto read=[](const dlss::Constants& constants, VectorScale& scale) {
        const auto* bytes=constants.bytes.data();
        const unsigned char flags[]{1,1,0,0,0,0,1};
        if (std::memcmp(bytes+0x198,flags,sizeof flags)) return false;
        std::memcpy(scale.data(),bytes+0x148,sizeof scale);
        return true;
    };
    Motion motion{{},{},true,true,true};
    if (!read(left,motion.left) || !read(right,motion.right)) return {};
    return Between(previous,current,drawn,motion,alike);
}

std::optional<Transfer> Between(const Stereo& previous, const Stereo& current, dlss::Size drawn,
                                const Motion& motion, double alike) noexcept {
    if (!motion.inverted_depth || !motion.jittered || !motion.render_resolution ||
        motion.left!=kLeftScale || motion.right!=kRightScale) return {};
    if (previous.serial+1!=current.serial || drawn.width<64 || drawn.width>8192 || drawn.height<16 ||
        drawn.height>4096 || EyeSplit(drawn.width)*2!=drawn.width) return {};
    Transfer out{drawn,{},{},current.serial};
    for (int i=0;i<2;++i) {
        const int width=drawn.width/2;
        // Motion is a part of the picture. The lens before counts in the pixels of now, whatever size it was drawn at.
        if (current.eyes[i].viewport!=std::array<int,4>{0,0,(i+1)*width,drawn.height} ||
            !SameShape(previous.eyes[i].viewport,previous.eyes[0].viewport,(i+1)*width,drawn.height)) return {};
        const auto prev=At(previous.eyes[i],(i+1)*width,drawn.height,i*width);
        const auto now=At(current.eyes[i],(i+1)*width,drawn.height,i*width);
        if (!prev || !now || !Warp(*prev,*now,out.rows.data()+12*i,out.closer.data()+4*i,width,drawn.height,i ? motion.right : motion.left,alike)) return {};
        out.views[i]={Spans(*now,width,drawn.height),Spans(*prev,width,drawn.height),static_cast<float>(now->near_plane/2),
                      {static_cast<float>(now->x[2]),static_cast<float>(now->z[2]),static_cast<float>(now->y[2])},now->place[2]};
    }
    return out;
}

}  // namespace decima::sky
