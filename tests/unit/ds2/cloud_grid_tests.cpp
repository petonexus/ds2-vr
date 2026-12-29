// The cloud transfer uses integer columns at half resolution. Keep the projected pairs
// co-registered without trimming either edge of the rendered TurnLens guard.
#include "ds2/cloud_grid.h"
#include "ds2/turn_lens.h"
#include "decima/clouds.h"
#include "decima/sky_motion.h"
#include "decima/render_settings.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
using ds2::AlignCloudGrid;
using ds2::EyeLens;
constexpr double kRad = .017453292519943295;
int columns = 920, rows = 1040;

void Check(bool valid, const char* why) {
    if (!valid) {
        std::fprintf(stderr, "cloud grid: %s\n", why);
        std::exit(1);
    }
}

EyeLens Lens(float outer, float inner) {
    return {{{{-outer,inner,-1.2f,1.3f},{-inner,outer,-1.2f,1.3f}}},.063f};
}

double Column(const EyeLens& lens) {
    const auto &l = lens.fields[0], &r=lens.fields[1];
    return columns * .5 * (-2.*r.left+r.right+l.left)/(r.right-r.left);
}
double Residue(const EyeLens& lens) {
    const double column=Column(lens);
    return 2*std::abs(std::round(column)-column);
}
double Centre(const core::Frustum& f) {
    return -columns*static_cast<double>(f.left)/(f.right-f.left);
}
bool Same(EyeLens a, EyeLens b) {
    return std::memcmp(&a,&b,sizeof a)==0;
}

void Static() {
    Check(ds2::CloudColumns(1536,1728,.6f)==920 && ds2::CloudColumns(1536,1728,60*.01f)==920,
          "both spellings of the 60 percent reference have the same optical grid");
    Check(!ds2::CloudColumns(1536,1728,NAN) && !ds2::CloudColumns(1536,1728,.55f) &&
          !ds2::CloudColumns(1792,2016,.60f) && !ds2::CloudColumns(1536,1440,.70f),
          "foreign, lower and unknown outputs keep their previous projection");
    const auto original=Lens(1.38f,.84f);
    const auto aligned=AlignCloudGrid(original,original,columns);
    std::printf("asymmetric residual before %.6f after %.6f\n",Residue(original),Residue(aligned));
    Check(Residue(original)>.2 && Residue(aligned)<.0004,"remove the fractional band column at rest");
    Check(Column(aligned)>347.999 && Column(aligned)<348.001,"keep the native source column");
    Check(Same(aligned,AlignCloudGrid(original,original,columns)), "no time-dependent adjustment at rest");
    Check(Same(original,AlignCloudGrid(original,original,0)), "unknown raster grid stays native");
    const auto equal=Lens(1,1);
    Check(Same(equal,AlignCloudGrid(equal,equal,columns)), "a matched square diagnostic needs no change");
    auto foreign=original;
    foreign.fields[1].right+=.02f;
    Check(Same(foreign,AlignCloudGrid(foreign,foreign,columns)), "do not calibrate unmatched magnifications");
    foreign=original;
    foreign.fields[1].up+=.1f;
    Check(Same(foreign,AlignCloudGrid(foreign,foreign,columns)), "a vertical offset is not a horizontal translation");
    foreign=original;
    foreign.separation=0;
    Check(Same(foreign,AlignCloudGrid(foreign,foreign,columns)), "retain diagnostic zero");
    foreign=original;
    foreign.fields[1].down=0;
    Check(Same(foreign,AlignCloudGrid(foreign,foreign,columns)), "reject an invalid lens");
    auto wider=Lens(1.7f,1.04f);
    Check(Same(wider,AlignCloudGrid(original,wider,columns)), "do not exceed the agreed projection envelope");
}

decima::sky::Stereo Camera(const EyeLens& l, double yaw, unsigned frame) {
    decima::sky::Stereo result{};
    result.serial=frame;
    for (int i=0;i<2;++i) {
        auto& eye=result.eyes[i];
        eye.viewport={0,0,(1+i)*columns,rows};
        auto lens=l.fields[i];
        if (i) lens.left-=lens.right-lens.left;
        auto& m=eye.camera.camera_to_projected;
        m[0]=2/(lens.right-lens.left);
        m[10]=2/(lens.up-lens.down);
        m[4]=-(lens.left+lens.right)/(lens.right-lens.left);
        m[6]=-(lens.up+lens.down)/(lens.up-lens.down);
        m[7]=1;
        const float x=static_cast<float>(std::sin(yaw)),y=static_cast<float>(std::cos(yaw));
        const auto d=(i-.5)*l.separation;
        auto& f=eye.camera.frustum;
        f.axis_forward={x,y,0};
        f.axis_up={0,0,1};
        f.position={d*y,-d*x,0};
    }
    return result;
}

double History(const decima::sky::Stereo& last,const decima::sky::Stereo& now,
               const EyeLens& before,const EyeLens& current,double yaw_step) {
    decima::dlss::Constants a{},b{};
    const unsigned char flags[]{1,1,0,0,0,0,1};
    for (auto* c : {&a,&b}) {
        const float scale[]{c==&a ? -.5f : -1.f,.5f};
        std::memcpy(c->bytes.data()+0x148,scale,sizeof scale);
        std::memcpy(c->bytes.data()+0x198,flags,sizeof flags);
    }
    const auto warp=decima::sky::Between(last,now,{2*columns,rows},a,b);
    Check(bool(warp),"the new fields must still yield the consecutive sky transfer");
    double maximum=0;
    for (int i=0;i<2;++i) {
        const auto &old=before.fields[i], &view=current.fields[i];
        const auto* h=warp->rows.data()+12*i;
        for (double q : {-.68,0.,.68}) {
            const auto pixel=columns*(q-view.left)/(view.right-view.left);
            const auto prior=std::tan(std::atan(q)+yaw_step);
            const auto expected=columns*(prior-old.left)/(old.right-old.left);
            const auto from_rows=(h[0]*pixel+h[1]*520+h[2])/(h[8]*pixel+h[9]*520+h[10]);
            maximum=std::max(maximum,std::abs(expected-from_rows));
        }
    }
    return maximum;
}

void Sweep(EyeLens base, int id, double tilt, long long age) {
    ds2::TurnLens turn;
    EyeLens prev{},raw_prev{};
    double yaw=0, max_gain=0, max_history=0, max_step=0, max_centre=0, max_residual=0, max_return=0;
    unsigned n=0, aligned=0;
    double raw_x=0,raw_y=0,last_gain=0,ramp=0;
    const auto initial=AlignCloudGrid(base,base,columns);
    for (double speed : {0.,15.,-15.,60.,-60.,150.,-150.,240.,-240.,0.}) {
        for (int j=0;j<80;++j) {
            const auto step=speed*kRad/90;
            yaw+=step;
            const core::Quat y{0,static_cast<float>(std::sin(yaw*.5)),0,static_cast<float>(std::cos(yaw*.5))};
            const core::Quat t{static_cast<float>(std::sin(tilt*.5)),0,0,static_cast<float>(std::cos(tilt*.5))};
            ++n;
            const auto raw=turn.FromHead(base,core::Multiply(y,t),n*11'111'111LL,true,age);
            const auto& c=raw.fields[0];
            const auto& b=base.fields[0];
            const double gain=(c.right-c.left)/(b.right-b.left);
            raw_x=std::max(raw_x,gain);
            raw_y=std::max(raw_y,static_cast<double>((c.up-c.down)/(b.up-b.down)));
            if (n>1 && gain>1.10) ramp=std::max(ramp,std::abs(gain-last_gain));
            last_gain=gain;
            const auto lens=AlignCloudGrid(base,raw,columns,core::Multiply(y,t));
            const auto& f=lens.fields;
            Check(lens.separation==base.separation && f[0].left==-f[1].right && f[0].right==-f[1].left,
                  "same pose convention, physical separation and mirrored optics");
            for (int i=0;i<2;++i) {
                const auto& a=raw.fields[i];
                Check(f[i].left<=a.left && f[i].right>=a.right && f[i].up==a.up && f[i].down==a.down,
                      "do not trim any rendered ray or alter vertical coverage");
                const double w=f[i].right-f[i].left;
                Check(w <= 1.15001*(base.fields[i].right-base.fields[i].left),"respect the coverage budget");
                max_gain=std::max(max_gain,w/(a.right-a.left)-1.);
                const auto forward=Centre(f[i]);
                const auto tangent=f[i].left+forward*w/columns;
                Check(std::abs(tangent)<1.e-6,"the projection submitted to XR still maps the central ray to zero");
                max_centre=std::max(max_centre,std::abs(forward-Centre(a)));
                if (n>1) max_step=std::max(max_step,std::abs((forward-Centre(a))-
                                            (Centre(prev.fields[i])-Centre(raw_prev.fields[i]))));
                if (speed==0 && j>=76) max_return=std::max(max_return,std::abs(forward-Centre(initial.fields[i])));
            }
            if (n>1) max_history=std::max(max_history,History(Camera(prev,yaw-step,n-1),Camera(lens,yaw,n),prev,lens,step));
            if (Residue(lens)<.0004) ++aligned;
            max_residual=std::max(max_residual,Residue(lens));
            prev=lens;
            raw_prev=raw;
        }
    }
    std::printf("lens=%d tilt=%.0f age=%lld n=%u aligned=%u density_cost=%.6f%% centre_delta=%.5f step=%.5f "
                "return=%.5f history_max=%.6f residual_max=%.5f raw_x=%.6f raw_y=%.6f ramp=%.6f\n",id,tilt/kRad,age,n,aligned,
                100*(1-1/(1+max_gain)),max_centre,max_step,max_return,max_history,max_residual,raw_x,raw_y,ramp);
    Check(max_gain<.00151 && max_centre<.501 && max_step<.501 && max_history<.001 && max_return<.001,
          "bounded density, source displacement, movement and projection history");
    Check(max_step<.125, "do not pop the principal point at a saturated, tilted reversal");
}

}  // namespace

int main() {
    Static();
    for (int percent=60;percent<=100;percent+=5) {
        const auto scale=decima::SnapEyeScale(percent*.01f,3072,1728);
        columns=decima::DrawnLength(3072,scale)/2;
        rows=decima::DrawnLength(1728,scale);
        Check(ds2::CloudColumns(1536,1728,percent/100.f)==static_cast<unsigned>(columns),
              "the XR head publishes the same input grid as the game");
        const decima::dlss::Size input{2*columns,rows}, shown{3072,1728};
        const auto left=decima::dlss::TileOf(input,shown,decima::dlss::Eye::Left);
        const auto right=decima::dlss::TileOf(input,shown,decima::dlss::Eye::Right);
        Check(left.drawn_left==0 && right.drawn_left==columns && left.shown_left==0 && right.shown_left==1536 &&
              left.drawn==right.drawn && left.drawn==decima::dlss::Size{columns,rows} &&
              left.shown==right.shown && left.shown==decima::dlss::Size{1536,1728},
              "the two native histories keep equal inputs, fixed outputs and the correct origins");
        std::printf("profile=%d columns=%d rows=%d\n",percent,columns,rows);
        const auto test=Lens(1.38f,.84f);
        Check(Residue(AlignCloudGrid(test,test,columns))<.001,"a balanced raster at higher input density keeps the same paired ray");
        for (int pitch : {0,1,2,3,4,5,6,7,8,10,12,15,20,25,30,40}) {
            const double tilt=pitch*kRad;
            for (auto age : {22'222'222LL,33'333'333LL}) {
                Sweep(Lens(std::tan(54.f*static_cast<float>(kRad)),std::tan(44.f*static_cast<float>(kRad))),0,tilt,age);
                Sweep(Lens(1.38f,.84f),1,tilt,age);
            }
        }
    }
}
