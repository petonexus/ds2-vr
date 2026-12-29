// The eye that the game did not draw, made on the card from the one it drew and from the pictures of the frames before. Both eyes get their
// depth and their motion too, so what comes after (frame_warp.hlsl) finds an ordinary pair.
//
// Source 0 is the eye drawn now, source 1 the last picture that the game drew of the eye that is made, then older ones. A surface found in
// source 0 is taken from there. What only the other eye can see comes from source 1, moved as the things in it went on since. The steps:
// Step: the way of each point of source 0 in metres a second. BackA, BackB, Follow, NearA, NearB, Spread: the way of each point of source 1
// until now. SplatA, SplatB, Cracks, Fold: where the points of a source land in the eye that is made. Holes: where older pictures are
// needed. Compose: the picture. Sides, Paint: the few places that nothing shows. Lead: depth and motion as the game writes them. Lend: what a
// larger DLSS of the drawn eyes saw beyond their pictures (eye_stops.hlsl), for the made one.
struct Cam {
    float4 r, s;     // spans as drawn, with the shift of its frame, and as shown: tangents, left, right, bottom, top
    float4 a, b, c;  // from the eye's axes (right, up, backwards) to the world's: three rows
    float4 p;        // place in metres and time in seconds, both from the eye drawn now
    float4 more;     // 1: nobody knows how things moved in it; its place in the history; its near plane; 1: a picture of the eye that is made
};
struct Limb { float4 at[4], turn[3], go[3]; };  // core/limb_moves.h: shoulder, elbow, wrist and knuckles in source 1 (the first one's fourth number: 1, they are known), and how each part went until now
cbuffer One : register(b0) {
    uint S;
    uint lentW, lentH, lends;           // Lend alone, from here on: how large that is, and which sources have it: 1 for source 0, 2 for source 1
    float4 lentTo, lentNow, lentThen;   // which part of the made eye it is, and of the eyes of the two sources: left, top, width, height, as shares
};
cbuffer All : register(b1) {
    uint w, h, W, H;           // points of the geometry and pixels of one eye
    uint count, eye, n1, n2;   // sources; which eye source 0 is; the last place of the history and of one eye
    uint n3, drawnW, drawnH, tile;  // the last place of the maps; what the game drew of an eye, and where it starts in its textures
    uint leadW, leadH, clears, leads;  // what Lead writes of an eye: as much as was drawn, but never more than its picture has. 1: Clear is asked; 1 kSky is, 2 Painted
    Cam to, src[4], old, was[2];    // the eye that is made (its fourth number: Mine is asked); where the motion of source 0 leads; both eyes in the frame before
    Limb arm[2];
};
Texture2D<float> StopsNow : register(t3);     // of source 0 and of source 1
Texture2D<float> StopsThen : register(t4);
SamplerState Smooth : register(s0);
Texture2D<float> Depth : register(t0);        // as the game wrote it: the near plane over the distance
Texture2D<float2> Motion : register(t1);
Texture2DArray<float4> Pics : register(t2);
RWStructuredBuffer<uint3> Steps : register(u0);  // way in m/s: still in depth, and with the camera. Six halves
RWStructuredBuffer<uint> BackK : register(u1);
RWStructuredBuffer<uint> BackI : register(u2);
RWStructuredBuffer<uint2> Way : register(u3);    // three halves and the kind
RWStructuredBuffer<uint2> Turn : register(u4);   // three halves and 1 found, 2 rides
RWStructuredBuffer<uint2> Way2 : register(u5);
RWStructuredBuffer<uint> MapK : register(u6);
RWStructuredBuffer<uint2> MapP : register(u7);   // how near its source saw it (sign: hidden from the drawn eye), step to the source
RWStructuredBuffer<uint> MendK : register(u8);   // of sources 0 and 1 no longer needed when Compose runs (Keep)
RWStructuredBuffer<uint2> MendP : register(u9);
RWStructuredBuffer<uint> Tiles : register(u10);
RWStructuredBuffer<uint> Deep : register(u11);   // depth with the kind in its lowest two bits
RWStructuredBuffer<uint> Side : register(u12);
RWStructuredBuffer<float> K : register(u13);     // one over the distance, a place of the history after the other
RWTexture2D<float4> Out : register(u14);
RWTexture2D<float> DepthOut : register(u15);
RWTexture2D<float2> MotionOut : register(u16);
RWTexture2D<snorm float> LentOut : register(u17);

// The buffers have no bounds and HLSL reads both sides of an `||`: every place is held inside, or the card is lost (23 December, 19:51, twice).
#ifdef COUNT  // how many places were outside before they were held, for runs on the software card
uint Hold(uint at, uint last) { uint was; if (at>last) InterlockedAdd(Tiles[32767],1,was); return min(at,last); }
#else
uint Hold(uint at, uint last) { return min(at,last); }
#endif
float3 Ray(float4 t, float2 u) { return float3(t.x+(t.y-t.x)*u.x, t.w+(t.z-t.w)*u.y, -1); }
float3 World(Cam c, float3 e) { return float3(dot(c.a.xyz,e),dot(c.b.xyz,e),dot(c.c.xyz,e))+c.p.xyz; }
float3 Eye(Cam c, float3 q) { const float3 d=q-c.p.xyz; return c.a.xyz*d.x+c.b.xyz*d.y+c.c.xyz*d.z; }
bool Uv(float4 t, float3 e, out float2 u) { const float2 f=e.xy/max(-e.z,1e-3); u=float2((f.x-t.x)/(t.y-t.x),(t.w-f.y)/(t.w-t.z)); return e.z<=-1e-3; }
bool In(float2 u) { return all(u>0) && all(u<1); }
uint At(int2 p) { p=clamp(p,0,int2(w,h)-1); return p.y*w+p.x; }
float2 Mid(uint2 p) { return (p+.5)/float2(w,h); }
uint2 Pack(float3 a, uint n) { const uint3 f=f32tof16(a); return uint2(f.x|f.y<<16,f.z|n<<16); }
float3 Unpack(uint2 a) { return f16tof32(uint3(a.x&0xffff,a.x>>16,a.y&0xffff)); }
float3 Still(uint3 s) { return f16tof32(uint3(s.x&0xffff,s.x>>16,s.y&0xffff)); }
float3 With(uint3 s) { return f16tof32(uint3(s.y>>16,s.z&0xffff,s.z>>16)); }

// Where the points of a source start in the history.
uint Old(uint n) { return uint(src[n].more.y)*w*h; }

// What the game wrote at a place of source 0, `at` in parts of its picture: how near it is, and its way.
float Ways(int2 texel, float2 at, out float3 step, out float3 with) {
    const Cam c=src[0]; const float k=max(Depth.Load(int3(texel.x+tile,texel.y,0)),0)/c.more.z; float2 mv=Motion.Load(int3(texel.x+tile,texel.y,0))*float2(tile ? -1 : -.5,.5); if (!all(abs(mv)<9)) mv=9;
    step=0; with=0; float2 u;
    if (k>=.02 && c.more.x==0) {
        const float3 q=World(c,Ray(c.r,at)/k), b=Eye(old,q); const float2 m=at+mv, size=float2(w,h); const float dt=max(1e-6,c.p.w-old.p.w);
        const float off=Uv(old.r,b,u) ? length((u-m)*size) : 1e9; float2 along;
        // His own body goes with the camera, and on a ride the world passes it by more than any thing moves in the world.
        const bool rides=k>.7 && Uv(old.r,Ray(c.r,at),along) && length((along-m)*size)<=w/4;
        if (off<=w/4 || rides) { if (k>.7) with=(q-World(old,Ray(old.r,m)/k))/dt; if (off>w/4) step=with; else if (off>(k>.7 ? .2 : .7)) step=(q-World(old,Ray(old.r,m)*-b.z))/dt; }
    }
    return k;
}
[numthreads(8,8,1)] void Step(uint3 id : SV_DispatchThreadID) {
    if (id.x>=w || id.y>=h) return;
    const uint j=Old(0)+id.y*w+id.x; float3 step, with; K[Hold(j,n1)]=Ways(int2((id.xy+.5)*float2(drawnW,drawnH)/float2(w,h)),Mid(id.xy),step,with);
    const uint3 f=f32tof16(step), g=f32tof16(with); Steps[Hold(j,n1)]=uint3(f.x|f.y<<16,f.z|g.x<<16,g.y|g.z<<16);
}
[numthreads(64,1,1)] void Wipe(uint id : SV_DispatchThreadID) { if (id<w*h) { if (S==0 && id<((w+3)/4)*((h+3)/4)) Side[Hold(id,(W*H-1))]=0; if (S==1) BackK[Hold(id,n2)]=0; MapK[Hold(S*w*h+id,n3)]=0; if (id<4096) Tiles[Hold(S*4096+id,32767u)]=0; } }

// The motion texture spans the two draws of the same eye. The other eye and the
// generator need just the last interval. A rider carries only the motion relative
// to the camera across those intervals, not the average speed of the board.
// Keep the original two-draw estimate in Steps for Passenger and Spread.
// xyz: metres per second on this interval. w: the point travels with the camera.
float4 LastStep(float3 step, float3 with) {
    const float span=src[0].p.w-old.p.w, last=src[0].p.w-was[eye].p.w;
    const float3 ride=(src[0].p.xyz-old.p.xyz)/max(span,.001), relative=with-ride;
    const float speed2=dot(ride,ride);
    if (last>=.005 && last<=.1 && span>last && span<=.15 && any(step!=0) &&
        speed2>=.16 && dot(relative,relative)<=min(.2025,.25*speed2))
        return float4((src[0].p.xyz-was[eye].p.xyz)/max(last,.001)+relative,1);
    return float4(with,0);
}

// Each thing of now where it was then.
bool Was(uint2 p, out uint j, out float n, out uint r) {
    j=0; n=0; r=0; const uint i=Old(0)+p.y*w+p.x; const float k=K[Hold(i,n1)]; if (k<.15) return false;
    const Cam c=src[1]; const float ahead=to.p.w-c.p.w; const float3 q=World(src[0],Ray(src[0].r,Mid(p))/k); const uint3 st=Steps[Hold(i,n1)];
    int2 t[2]={int2(-1,-1),int2(-1,-1)}; float d[2]={0,0}, fit[2]={9,9}; const bool two=k>.7;
    const float4 ride=LastStep(Still(st),With(st));
    [unroll] for (uint m=0;m<2;++m) { if (m && !two) break; precise const float3 e=Eye(c,q-(m ? ride.xyz : Still(st))*ahead); float2 u; if (!Uv(c.r,e,u) || !In(u)) continue;
        t[m]=int2(u*float2(w,h)); d[m]=-1/e.z; if (two) [unroll] for (int b=-1;b<=1;++b) [unroll] for (int a=-1;a<=1;++a) fit[m]=min(fit[m],abs(K[Hold(Old(1)+At(t[m]+int2(a,b)),n1)]/d[m]-1)); }
    r=t[1].x>=0 && (fit[1]<fit[0]-.02 || (ride.w!=0 && fit[1]<.08 && fit[1]<=fit[0]+.02));
    const int2 g=r ? t[1] : t[0]; n=r ? d[1] : d[0]; j=g.y*w+g.x; return g.x>=0;
}
[numthreads(8,8,1)] void BackA(uint3 id : SV_DispatchThreadID) { uint j,r,o; float n; if (id.x<w && id.y<h && Was(id.xy,j,n,r)) InterlockedMax(BackK[Hold(j,n2)],asuint(n),o); }
[numthreads(8,8,1)] void BackB(uint3 id : SV_DispatchThreadID) { uint j,r; float n; if (id.x<w && id.y<h && Was(id.xy,j,n,r) && BackK[Hold(j,n2)]==asuint(n)) BackI[Hold(j,n2)]=(id.y*w+id.x)<<1|r; }

// His arms are posed by the mod, so how they went is known: OffLimb, PartsAt and WithLimb of core/limb_moves.cpp, the same sums.
float OffBone(float3 a, float3 b, float3 q) { const float3 d=b-a; return length(q-a-d*saturate(dot(q-a,d)/max(dot(d,d),1e-6))); }
float Past(float3 a, float3 b, float3 c, float3 q) { const float3 d=(b-a)/max(length(b-a),1e-3)+(c-b)/max(length(c-b),1e-3); return dot(q-b,d)/max(length(d),1e-3); }
float3 Part(uint n, uint i, float3 q) { const float4 t=arm[n].turn[i]; const float3 d=q-arm[n].at[i].xyz, c=2*cross(t.xyz,d); return arm[n].at[i].xyz+d+t.w*c+cross(t.xyz,c)+arm[n].go[i].xyz; }
// Where a place on one of them in source 1 is now. Not where the drawn eye looks past it: that pose is not the one of its picture.
bool OnArm(float3 q, out float3 now) {
    now=q; float least=0;
    [unroll] for (uint n=0;n<2;++n) { [branch] if (arm[n].at[0].w!=0) {
        const float3 a=arm[n].at[0].xyz, b=arm[n].at[1].xyz, c=arm[n].at[2].xyz, d=arm[n].at[3].xyz; const float off=min(min(OffBone(a,b,q),OffBone(b,c,q))-.08,OffBone(c,d,q)-.12);
        if (off<least) { least=off; const float fore=smoothstep(0,1,Past(a,b,c,q)/.1+.5), hand=smoothstep(0,1,Past(b,c,d,q)/.08+.5); now=Part(n,0,q)*(1-fore)+Part(n,1,q)*(fore*(1-hand))+Part(n,2,q)*(fore*hand); } } }
    if (least>=0) return false;
    const float3 e=Eye(src[0],now); float2 u; if (!Uv(src[0].r,e,u) || !In(u)) return true;
    const int2 g=int2(u*float2(w,h)); float most=0; [unroll] for (int y=-1;y<=1;++y) [unroll] for (int x=-1;x<=1;++x) most=max(most,K[Hold(Old(0)+At(g+int2(x,y)),n1)]);
    return most>-.95/e.z;
}

// Before the wrists are known, a sleeve unseen by the drawn eye can move with the player. Check that motion
// against two pictures of the same eye. Only its speed relative to him carries over when the board accelerates.
bool Passenger(float3 q, uint3 st, out float3 step) {
    step=0;
    if (count<4 || src[1].more.w==0 || src[3].more.w==0 || src[1].more.x!=0) return false;
    const float past=src[1].p.w-src[3].p.w, next=to.p.w-src[1].p.w;
    if (past<.01 || past>.15 || next<.005 || next>.1) return false;
    const float3 ride=(src[1].p.xyz-src[3].p.xyz)/past, relative=With(st)-ride;
    const float speed2=dot(ride,ride), swing2=dot(relative,relative);
    if (speed2<.16) return false;
    // A close sleeve can swing faster than a quarter metre per second. It must still
    // travel with the rider and appear at the predicted depth in this eye's older view.
    if (swing2>.0625 && swing2>min(.2025,.25*speed2)) return false;
    float2 u;
    const float3 then=Eye(src[3],q-With(st)*past);
    if (!Uv(src[3].r,then,u) || !In(u)) return false;
    const float k=K[Hold(Old(3)+At(int2(u*float2(w,h))),n1)];
    if (abs(1+k*then.z)>.08) return false;
    step=(to.p.xyz-src[1].p.xyz)/next+relative;
    const float3 now=Eye(src[0],q+step*next);
    if (!Uv(src[0].r,now,u)) return false;
    // Beyond 22 cm a faster swing needs a measured occluder. Outside the field there is none.
    if (u.x<0 || u.x>1) return swing2<=.0625 || Eye(src[1],q).z>=-.22;
    // Another part of his gear can hide that same patch in the drawn eye.
    // Only accept a real occluder. An uncovered patch must still agree with it.
    if (!In(u)) return false;
    return K[Hold(Old(0)+At(int2(u*float2(w,h))),n1)]>-1.08/now.z;
}

// The way of each thing of the picture before until now. Kinds: 0 stands, 1 goes as seen now, 2 not found again, 3 only something like it, 4 stood and is near, not found again.
[numthreads(8,8,1)] void Follow(uint3 id : SV_DispatchThreadID) {
    if (id.x>=w || id.y>=h) return;
    const uint i=id.y*w+id.x; const float k=K[Hold(Old(1)+i,n1)]; const uint3 st=Steps[Hold(Old(1)+i,n1)]; const bool moves=any(Still(st)!=0) || (src[1].more.x!=0 && k>.7);
    uint kind=moves ? 2 : 0, mark=0; float3 step=Still(st), turn=0, put=0; const float3 on=World(src[1],Ray(src[1].r,Mid(id.xy))/max(k,1e-5));
    [branch] if (k>.7 && OnArm(on,put)) { kind=1; mark=3; step=(put-on)/max(to.p.w-src[1].p.w,1e-3); turn=step-With(st); }  // (the last two: what lies on it goes along)
    else if (k>.15) {
        int found=-1; uint stage=0; float best=0;
        [loop] for (stage=0;stage<(moves ? 3u : k>.7 ? 2u : 1u);++stage) { const int r=stage==0 ? 1 : stage==1 ? 16 : 60, p=stage==0 ? 1 : stage==1 ? 2 : 5; best=stage==2 ? .5 : .12;
            [loop] for (int b=-r;b<=r;b+=p) [loop] for (int a=-r;a<=r;a+=p) { const int2 q=int2(id.xy)+int2(a,b); if (any(q<0) || q.x>=int(w) || q.y>=int(h)) continue; const float was=asfloat(BackK[Hold(q.y*w+q.x,n2)]); if (was<=0) continue;
                const float off=abs(was/k-1)+.004*(abs(a)+abs(b)); if (off<best) { best=off; found=q.y*w+q.x; } }
            if (found>=0) break; }
        if (found<0) {
            if (!moves && k>.7) kind=4;
            else if (moves && k>1) {
                float3 carried;
                if (Passenger(on,st,carried)) { kind=1; step=carried; }
            }
        }
        else { const uint o=BackI[Hold(found,n2)]; const uint3 sn=Steps[Hold(Old(0)+(o>>1),n1)]; const float3 now=o&1 ? LastStep(Still(sn),With(sn)).xyz : Still(sn); const bool sure=stage==0 || (stage==1 && best<.05);
            if (!sure && (moves || k>.7)) { kind=3; turn=now; }
            else { kind=any(now!=0) ? 1 : 0; mark=(k>.5 ? 1 : 0)|(o&1)<<1; turn=now-(o&1 ? With(st) : Still(st)); step=now; } }
    }
    Way[Hold(i,n2)]=Pack(step,kind); Turn[Hold(i,n2)]=Pack(turn,mark);
}
// What was not found again goes with the nearest part of its own surface that was.
static const int2 kWays[8]={{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,1},{1,-1},{-1,-1}};
static const int kFar[19]={1,2,3,4,6,8,12,16,24,32,44,60,80,104,132,164,200,240,284};
// The nearest known part, along eight straight lines. A sleeve bends, so NearB asks once more, from those that found one. 1 + its place, or 0.
bool Has(uint j, bool again, out uint from) { from=again ? BackK[Hold(j,n2)] : (Turn[Hold(j,n2)].y>>16&1) ? j+1 : 0; return from!=0; }
uint Near(uint2 p, bool again) {
    const uint i=p.y*w+p.x; uint from; if ((Way[Hold(i,n2)].y>>16)<2 || Has(i,again,from)) return Has(i,again,from) ? from : 0;
    const float k0=K[Hold(Old(1)+i,n1)]; uint best=0; float near_=1e9;
    [loop] for (uint d=0;d<8;++d) { float k=k0; int last=0; const float len=d<4 ? 1 : 1.414;
        [loop] for (uint n=0;n<19;++n) { const int2 q=int2(p)+kWays[d]*kFar[n]; if (kFar[n]*len>=near_ || any(q<0) || q.x>=int(w) || q.y>=int(h)) break; const uint j=q.y*w+q.x; const float now=K[Hold(Old(1)+j,n1)];
            if (abs(now/max(k,1e-5)-1)>min(.03*(kFar[n]-last),.2)) break; if (Has(j,again,from)) { best=from; near_=kFar[n]*len; break; } k=now; last=kFar[n]; } }
    return best;
}
[numthreads(8,8,1)] void NearA(uint3 id : SV_DispatchThreadID) { if (id.x<w && id.y<h) BackK[Hold(id.y*w+id.x,n2)]=Near(id.xy,false); }
[numthreads(8,8,1)] void NearB(uint3 id : SV_DispatchThreadID) { if (id.x<w && id.y<h) BackI[Hold(id.y*w+id.x,n2)]=Near(id.xy,true); }

// A missed step can leave a sleeve standing as the camera goes past it.
// Only if no part of that surface was found, the still point leaves the picture
// and the drawn eye cannot see the sleeve. Check the older motion too.
uint2 RideAgain(uint2 p) {
    if (count<4 || src[1].more.w==0 || src[3].more.w==0 || src[3].more.x!=0) return 0;
    const Cam a=src[1], b=src[3];
    const float k=K[Hold(Old(1)+p.y*w+p.x,n1)], past=a.p.w-b.p.w, next=to.p.w-a.p.w;
    if (k<=1 || past<.01 || past>.15 || next<.005 || next>.1) return 0;
    const float3 q=World(a,Ray(a.r,Mid(p))/k), travel=a.p.xyz-b.p.xyz, ahead=to.p.xyz-a.p.xyz;
    const float3 ride=travel/past; const float speed2=dot(ride,ride);
    if (speed2<.16 || dot(ride,ahead)<=0) return 0;
    float2 u;
    if (Uv(to.s,Eye(to,q),u) && In(u)) return 0;
    if (!Uv(to.s,Eye(to,q+ahead),u) || !In(u)) return 0;
    if (!Uv(src[0].r,Eye(src[0],q+ahead),u) || (u.x>=0 && u.x<=1)) return 0;

    // A stationary post in the older picture rules it out, even beside its twin.
    const float3 fixedAt=Eye(b,q);
    if (Uv(b.r,fixedAt,u) && In(u)) {
        const float post=K[Hold(Old(3)+At(int2(u*float2(w,h))),n1)];
        if (abs(1+post*fixedAt.z)<=.08) return 0;
    }
    const float3 then=Eye(b,q-travel);
    if (!Uv(b.r,then,u) || !In(u)) return 0;
    const uint j=Hold(Old(3)+At(int2(u*float2(w,h))),n1);
    if (abs(1+K[j]*then.z)>.08) return 0;
    const uint3 st=Steps[j]; const float3 diff=With(st)-ride;
    if (!any(Still(st)!=0) || dot(diff,diff)>.25*speed2) return 0;
    return Pack(ahead/next,1);
}

// Spread normally borrows a change of velocity. Adding it to a bad guide
// still breaks a hidden fold. For a near point on a moving surface, also
// test the velocity actually seen on that surface in the drawn eye.
float3 FoldStep(uint2 p, uint from, float kf, float3 own, float3 spread) {
    if (count<4 || kf<=1 || src[1].more.w==0 || src[3].more.w==0 || src[1].more.x!=0 || src[3].more.x!=0) return spread;
    const Cam a=src[1], b=src[3];
    const float past=a.p.w-b.p.w, next=to.p.w-a.p.w;
    if (past<.01 || past>.15 || next<.005 || next>.1) return spread;
    const float3 ride=(a.p.xyz-b.p.xyz)/past, ahead=(to.p.xyz-a.p.xyz)/next, error=own-ride;
    const float speed2=dot(ride,ride);
    if (speed2<.16 || dot(ride,ahead)<=0 || dot(error,error)<=.2025) return spread;
    const float k=K[Hold(Old(1)+p.y*w+p.x,n1)];
    const uint2 nearWay=Way[Hold(from,n2)];
    if (k<=1 || abs(kf-k)>.2*k || (nearWay.y>>16)!=1) return spread;
    const float3 seen=Unpack(nearWay), relative=seen-ahead;
    if (dot(relative,relative)>min(.0625,.25*speed2)) return spread;
    const float3 q=World(a,Ray(a.r,Mid(p))/k), now=q+seen*next;
    float2 u;
    if (!Uv(to.s,Eye(to,now),u) || !In(u)) return spread;
    const float3 other=Eye(src[0],now);
    if (!Uv(src[0].r,other,u)) return spread;
    // Outside horizontally, or behind a measured occluder. Never cover
    // an exposed surface that the drawn eye should have seen.
    if (u.x>=0 && u.x<=1) {
        if (!In(u) || K[Hold(Old(0)+At(int2(u*float2(w,h))),n1)]<=-1.08/other.z) return spread;
    }
    // An independent load can pass at sleeve depth. Its own older motion
    // takes precedence, even when the adjacent surface spans both sides.
    const float3 back=Eye(b,q-own*past);
    if (Uv(b.r,back,u) && In(u)) {
        const uint j=Hold(Old(3)+At(int2(u*float2(w,h))),n1);
        if (abs(1+K[j]*back.z)<=.08) {
            const float3 mismatch=With(Steps[j])-own;
            if (dot(mismatch,mismatch)<=.2025) return spread;
            // A load can start sliding after the old exposure. If the
            // original guide still identifies its appearance, keep it.
            // This check never supplies the output colour.
            float2 here, there;
            if (!Uv(a.s,Ray(a.r,Mid(p)),here) || !In(here)) return spread;
            if (!Uv(b.s,back,there) || !In(there)) return spread;
            const int2 size=int2(W,H);
            const float3 first=Pics.Load(int4(clamp(int2(here*size),0,size-1),uint(a.more.y),0)).rgb;
            const float3 priorColour=Pics.Load(int4(clamp(int2(there*size),0,size-1),uint(b.more.y),0)).rgb;
            if (all(abs(first-priorColour)<=.08)) return spread;
            // A sliding load may have crossed a shadow. Keep its own guide
            // if a single modest change in brightness explains all three channels.
            const float gain=dot(first,priorColour)/max(dot(priorColour,priorColour),1e-5);
            if (gain>=.8 && gain<=1.25 && all(abs(first-gain*priorColour)<=.02)) return spread;
        }
    }
    // The two estimates cover different intervals. Carry only relative
    // motion between them, and check both depth and older velocity.
    const float3 prior=ride+relative, then=Eye(b,q-prior*past);
    if (!Uv(b.r,then,u) || !In(u)) return spread;
    const uint at=Hold(Old(3)+At(int2(u*float2(w,h))),n1);
    if (abs(1+K[at]*then.z)>.08) return spread;
    const uint3 st=Steps[at];
    const float3 diff=With(st)-prior;
    if (!any(Still(st)!=0) || dot(diff,diff)>.25*speed2) return spread;
    return seen;
}
[numthreads(8,8,1)] void Spread(uint3 id : SV_DispatchThreadID) {
    if (id.x>=w || id.y>=h) return;
    const uint i=id.y*w+id.x; uint2 way=Way[Hold(i,n2)]; const uint kind=way.y>>16;
    if (kind>=2) {
        const int from=int(BackI[Hold(i,n2)])-1;
        if (from<0) { if (kind==3 && src[1].more.x!=0) way=Pack(Unpack(Turn[Hold(i,n2)]),3); else if (kind==4) way=RideAgain(id.xy); }
        else { const int2 c=int2(uint(from)%w,uint(from)/w); const uint ride=Turn[Hold(from,n2)].y>>17&1; const float kf=K[Hold(Old(1)+from,n1)]; float n=0; float3 sum=0;
            [loop] for (int b=-6;b<=6;b+=2) [loop] for (int a=-6;a<=6;a+=2) { const int2 q=c+int2(a,b); if (any(q<0) || q.x>=int(w) || q.y>=int(h)) continue; const uint j=q.y*w+q.x; const uint2 t=Turn[Hold(j,n2)];
                if (!(t.y>>16&1) || (t.y>>17&1)!=ride || abs(K[Hold(Old(1)+j,n1)]/max(kf,1e-5)-1)>.05) continue; ++n; sum+=Unpack(t); }
            if (n>0) {
                const uint3 st=Steps[Hold(Old(1)+i,n1)];
                const float3 own=ride ? With(st) : Still(st);
                float3 step=own+sum/n;
                [branch] if (kind==2 && ride && n>=3) step=FoldStep(id.xy,uint(from),kf,own,step);
                way=Pack(step,kind);
            } }
    }
    Way2[Hold(i,n2)]=way;
}

// Where neither the eye drawn now nor this eye's own last picture shows a thing, in squares of four, with a rim: older pictures are laid only there.
uint Cell(int2 p) { p=clamp(p,0,int2(w,h)-1); return Hold(uint(p.y/4)*((w+3)/4)+uint(p.x/4),(W*H-1)); }
bool Land(uint2 p, out float2 at, out float near_, out uint2 what) {
    at=0; near_=0; what=0; const uint i=p.y*w+p.x; const float k=K[Hold(Old(S)+i,n1)]; const Cam c=src[S]; if (S>1 && k>.9) return false;
    const float3 e=Ray(c.r,Mid(p))/max(k,1e-5); float3 q=World(c,e); bool hid=false; float2 u=0;
    [branch] if (S>1) { const bool on=Uv(to.s,Eye(to,q),u); if (!on || !In(u)) return false; if (!Side[Cell(int2(u*float2(w,h)))]) return false; }
    if (S==1) { const uint2 g=Way2[Hold(i,n2)]; if (g.y>>16) q+=Unpack(g)*(to.p.w-c.p.w); }
    else if (S>1 && any(Still(Steps[Hold(Old(S)+i,n1)])!=0)) return false;
    if (S>0) { hid=true; const float3 n=Eye(src[0],q); if (Uv(src[0].r,n,u) && In(u)) { const int2 g=int2(u*float2(w,h)); const float want=-1/n.z; float most=0;
        [unroll] for (int b=-1;b<=1;++b) [unroll] for (int a=-1;a<=1;++a) most=max(most,K[Hold(Old(0)+At(g+int2(a,b)),n1)]);
        // Of a near thing also what lies on it there: its side that only this eye sees begins right at its edge.
        if (most<want*.95) return false; hid=K[Hold(Old(0)+At(g),n1)]>want*(want>.7 ? .95 : 1.08);
        if (want>.7 && !hid) { const float2 s=u*float2(w,h)-g; const int2 a=int2(s.x>.5 ? 1 : -1,s.y>.5 ? 1 : -1); hid=max(K[Hold(Old(0)+At(g+int2(a.x,0)),n1)],K[Hold(Old(0)+At(g+int2(0,a.y)),n1)])>want*.95; } } }
    // Both passes must find the very same number.
    float2 su=0; precise const float3 d=Eye(to,q); const bool seen=Uv(c.s,e,su), lands=Uv(to.s,d,u); if (!seen || !lands) return false;
    precise const float near2=-1/d.z; near_=near2; at=u*float2(w,h)-.5; const int2 step=int2(round(clamp((su-u)*2,-1,1)*32767)); what=uint2(asuint(hid ? -k : k),(step.x&0xffff)|step.y<<16); return near_>0;
}
// A point is laid on up to four places. Its place is kept in sixteenths, so that the second pass asks for the same four without the sums.
void Lay(uint2 g, float n, uint2 what, bool second) {
    const int2 o=int2(g>>4)-1; const float2 f=(g&15)/16.;
    [unroll] for (int b=0;b<2;++b) [unroll] for (int a=0;a<2;++a) { const int2 c=o+int2(a,b); if ((a ? f.x<.1 : f.x>.9) || (b ? f.y<.1 : f.y>.9) || any(c<0) || c.x>=int(w) || c.y>=int(h)) continue;
        const uint j=S*w*h+c.y*w+c.x; uint was; if (!second) InterlockedMax(MapK[Hold(j,n3)],asuint(n),was); else if (MapK[Hold(j,n3)]==asuint(n)) MapP[Hold(j,n3)]=what; }
}
[numthreads(8,8,1)] void SplatA(uint3 id : SV_DispatchThreadID) {
    if (id.x>=w || id.y>=h) return;
    const uint i=S*w*h+id.y*w+id.x; float2 at; float n; uint2 what; if (!Land(id.xy,at,n,what) || any(at<=-1) || at.x>=w || at.y>=h) { MendK[Hold(i,n3)]=0; return; }
    const uint2 g=min(uint2((at+1)*16+.5),32767); MendK[Hold(i,n3)]=asuint(n); MendP[Hold(i,n3)]=uint2(g.x|g.y<<16|(what.x&0x80000000),what.y); Lay(g,n,0,false);
}
[numthreads(8,8,1)] void SplatB(uint3 id : SV_DispatchThreadID) {
    if (id.x>=w || id.y>=h) return;
    const uint i=S*w*h+id.y*w+id.x; const float n=asfloat(MendK[Hold(i,n3)]); if (n<=0) return;
    const uint2 e=MendP[Hold(i,n3)]; Lay(uint2(e.x&0x7fff,e.x>>16&0x7fff),n,uint2(asuint(K[Hold(Old(S)+id.y*w+id.x,n1)])|(e.x&0x80000000),e.y),true);
}

float2 Off(uint2 p) { return float2(int(p.y<<16)>>16,int(p.y)>>16)/65534.; }
uint2 Whats(float ks, bool hid, float2 off) { const int2 s=int2(round(clamp(off*2,-1,1)*32767)); return uint2(asuint(hid ? -ks : ks),(s.x&0xffff)|s.y<<16); }
uint2 Mix(uint2 a, uint2 b, float f, bool both) { const float x=asfloat(a.x), y=asfloat(b.x); return Whats(lerp(abs(x),abs(y),f),both ? x<0 && y<0 : x<0 || y<0,lerp(Off(a),Off(b),f)); }
uint Tile(uint2 p) { return S*4096+min(p.y/32,63)*64+min(p.x/32,63); }
// A far texel between two near ones that go together.
[numthreads(8,8,1)] void Cracks(uint3 id : SV_DispatchThreadID) {
    if (id.x>=w || id.y>=h) return;
    const uint i=S*w*h+id.y*w+id.x; [branch] if (S>1 && !Side[Cell(id.xy)]) { MendK[Hold(i,n3)]=0; return; } float k=asfloat(MapK[Hold(i,n3)]); uint2 what=MapP[Hold(i,n3)]; uint was;
    if (id.x>0 && id.y>0 && id.x<w-1 && id.y<h-1) [unroll] for (uint n=0;n<2;++n) { const uint d=n ? w : 1; const float a=asfloat(MapK[Hold(i-d,n3)]), b=asfloat(MapK[Hold(i+d,n3)]);
        if (a>0 && b>0 && k<min(a,b)*.9 && abs(a-b)<.1*max(a,b)) { k=(a+b)/2; what=Mix(MapP[Hold(i-d,n3)],MapP[Hold(i+d,n3)],.5,true); break; } }
    MendK[Hold(i,n3)]=asuint(k); MendP[Hold(i,n3)]=what; if (k>.7) InterlockedMax(Tiles[Hold(Tile(id.xy),32767u)],asuint(k),was);
}
// A near thing that the edge of the picture before cut off goes on past that edge, as a sleeve that moved in since: its colour is mirrored
// there. Never where the drawn eye shows something or looks past it.
static const int2 kIn[3]={{0,-1},{-1,0},{1,0}};
bool Beyond(uint2 p, inout float k, inout uint2 what) {
    [loop] for (uint d=0;d<3;++d) { if (d==0 ? p.y+128<h : d==1 ? p.x+128<w : p.x>=128) continue;
        int m=1; float near_=0; [loop] for (;m<=128;++m) { const int2 q=int2(p)+kIn[d]*m; if (any(q<0) || q.x>=int(w)) break; near_=asfloat(MendK[Hold(w*h+At(q),n3)]); if (near_>max(.7,k*1.2)) break; near_=0; }
        if (near_<=0) continue;
        const float2 one=1/float2(w,h), edge=Mid(int2(p)+kIn[d]*m)+Off(MendP[Hold(w*h+At(int2(p)+kIn[d]*m),n3)]);
        if (d==0 ? edge.y<1-3*one.y : d==1 ? edge.x<1-3*one.x : edge.x>3*one.x) continue;
        const float3 q=World(to,Ray(to.s,Mid(p))/near_), n=Eye(src[0],q); float2 u; bool hid=true;
        if (Uv(src[0].r,n,u) && In(u)) { const int2 g=int2(u*float2(w,h)); const float want=-1/n.z; float most=0;
            [unroll] for (int b=-1;b<=1;++b) [unroll] for (int a=-1;a<=1;++a) most=max(most,K[Hold(Old(0)+At(g+int2(a,b)),n1)]);
            if (most<want*.95) continue; hid=K[Hold(Old(0)+At(g),n1)]>want*1.08; }
        const float ke=K[Hold(Old(1)+At(int2(edge/one)),n1)]; float2 su=edge+kIn[d]*min(m,64)*one; float ks=K[Hold(Old(1)+At(int2(su/one)),n1)];
        if (abs(ks/max(ke,1e-5)-1)>.3) { su=edge; ks=ke; }
        k=near_; what=Whats(ks,hid,su-Mid(p)); return true; }
    return false;
}
// Whether something far is seen between two places of the row `p` that lie side by side in source S, by that source, or by the made eye's own last
// picture where the drawn eye has nothing: a thumb before a palm is no fold (SEEN in the simulator, 26 December: the ground between them was black).
bool Parts(uint2 p, uint2 pa, uint2 pb, float a, float b, float least) {
    const Cam c=src[S]; const float one=(c.s.y-c.s.x)/(c.r.y-c.r.x), at=(c.s.x-c.r.x)/(c.r.y-c.r.x), from=(at+one*((a+.5)/w+Off(pa).x))*w-.5, until=(at+one*((b+.5)/w+Off(pb).x))*w-.5;
    const float3 t=float3(0,c.s.w+(c.s.z-c.s.w)*((p.y+.5)/h+Off(pa).y),-1); const int row=int((c.r.w-t.y)/(c.r.w-c.r.z)*h); const float seen=min(abs(asfloat(pa.x)),abs(asfloat(pb.x)))*.8;
    [loop] for (int x=int(round(from))+1;x<=int(round(until))-1 && x<=int(round(from))+6;++x) if (K[Hold(Old(S)+At(int2(x,row)),n1)]<seen) return true;
    if (S) return false;
    const float own=asfloat(MendK[Hold(w*h+p.y*w+p.x,n3)]); return own>0 && own<least*.8;
}
// A fold that opened: both sides touched in the source, so the cloth is stretched between them.
[numthreads(8,8,1)] void Fold(uint3 id : SV_DispatchThreadID) {
    if (id.x>=w || id.y>=h) return;
    const uint row=S*w*h+id.y*w, i=row+id.x; float k=asfloat(MendK[Hold(i,n3)]); uint2 what=MendP[Hold(i,n3)]; const int x=id.x;
    const float most=asfloat(max(Tiles[Hold(Tile(id.xy),32767u)],Tiles[Hold(Tile(uint2(max(x-28,0),id.y)),32767u)]));
    // Beyond writes coordinates in source 1. HLSL evaluates both sides of &&, so keep the call inside the branch.
    // A distant wall at this pixel in source 0 can be behind the sleeve. Beyond checks visibility at the sleeve's depth.
    [branch] if (S==1 && k<=.7) {
        if (Beyond(id.xy,k,what)) { MapK[Hold(i,n3)]=asuint(k); MapP[Hold(i,n3)]=what; return; }
    }
    if (k<=most*.8) { int a=x-1; float high=k, ka=0; [loop] for (;a>=0 && x-a<28;--a) { ka=asfloat(MendK[Hold(row+a,n3)]); if (ka>=.7 && high<=ka*.8) break; high=max(high,ka); }
        if (a>=0 && x-a<28) { int b=x+1; float kb=0; [loop] for (;b<int(w) && b-a-1<28;++b) { kb=asfloat(MendK[Hold(row+b,n3)]); if (kb>ka*.8) break; }
            if (b<int(w) && b-a-1<28 && abs(kb/ka-1)<=.2) { const uint2 pa=MendP[Hold(row+a,n3)], pb=MendP[Hold(row+b,n3)]; const float2 oa=Off(pa), ob=Off(pb); const float gap=(b-a)+(ob.x-oa.x)*w;
                if (gap>=-1 && gap<=4 && abs(oa.y-ob.y)*h<=4 && !Parts(id.xy,pa,pb,a,b,min(ka,kb))) { const float f=float(x-a)/(b-a); k=lerp(ka,kb,f); what=Mix(pa,pb,f,false); } } } }
    MapK[Hold(i,n3)]=asuint(k); MapP[Hold(i,n3)]=what;
}

// Which place of its source each pixel of the made eye came from, and which source: for Lead. In what sources 0 and 1 have left of one buffer,
// and older ones of the other.
uint2 Kept(uint j) { [branch] if (j<2*w*h) return MendP[Hold(j,n3)]; return MapP[Hold(j,n3)]; }
void Keep(uint j, uint2 what) { [branch] if (j<2*w*h) MendP[Hold(j,n3)]=what; else MapP[Hold(j,n3)]=what; }
// How much of a pixel is a thing as near as k, by all the depth that the game wrote of the drawn eye. The points are half as fine as the
// picture, and an outline of theirs goes in steps. Only what comes to lie at u: a side that the made eye sees along its edge does not.
float Share(float2 u, float2 su, float k) {
    const Cam c=src[0]; const float2 t=float2(c.s.x+(c.s.y-c.s.x)*su.x,c.s.w+(c.s.z-c.s.w)*su.y), p=float2((t.x-c.r.x)/(c.r.y-c.r.x),(c.r.w-t.y)/(c.r.w-c.r.z))*float2(drawnW,drawnH)-.5; const int2 o=int2(floor(p)); const float2 r=p-o;
    float sum=0; [unroll] for (int i=0;i<4;++i) { const int2 q=clamp(o+int2(i&1,i>>1),0,int2(drawnW,drawnH)-1); const float z=Depth.Load(int3(q.x+tile,q.y,0))/c.more.z; float2 at; if (z>k*.9 && Uv(to.s,Eye(to,World(c,Ray(c.r,(q+.5)/float2(drawnW,drawnH))/z)),at) && all(abs((at-u)*float2(drawnW,drawnH))<1)) sum+=(i&1 ? r.x : 1-r.x)*(i>>1 ? r.y : 1-r.y); }
    return sum;
}
// `bare`: a pixel past the outline of the only thing that a point shows there. `beside`: in its source a nearer thing stands next to it, and the two
// eyes see past that one's edge by a pixel and a half or more. `ks`: how near the source saw it.
struct Found { float k, fringe; int good; bool rim; bool hid; bool soiled; bool bare; bool beside; float ks; float2 su; uint from, at; };
Found Look(uint n, float2 u, bool nearer) {
    Found f=(Found)0; f.from=n; const uint base=n*w*h; const float2 g=u*float2(w,h)-.5; const int2 o=int2(floor(g)); const float2 r=g-o; uint j[4]; float q[4], best=0; const float ww[4]={(1-r.x)*(1-r.y),r.x*(1-r.y),(1-r.x)*r.y,r.x*r.y};
    [unroll] for (int i=0;i<4;++i) { j[i]=base+At(o+int2(i&1,i>>1)); [branch] if (n<2) q[i]=asfloat(MapK[Hold(j[i],n3)]); else q[i]=asfloat(MendK[Hold(j[i],n3)]); best=max(best,q[i]); }
    // The nearest thing has the pixel only where it covers half of it. Its outline would go in steps of a point otherwise, and stand out by half of one.
    float cover=0, next=0; [unroll] for (int v=0;v<4;++v) if (q[v]>best*.96) cover+=ww[v]; else next=max(next,q[v]);
    if (!n && cover<.999 && next<2e-5 && best>=.02 && best<=.7) f.fringe=best;
    [branch] if (n==0 && cover<.999 && next<best*.9) {
        float a_=0, ks_=0; float2 to_=0; [unroll] for (int e=0;e<4;++e) if (q[e]>best*.96) { const uint2 p=MapP[Hold(j[e],n3)]; const float a=ww[e]+1e-3; a_+=a; to_+=a*Off(p); ks_+=a*abs(asfloat(p.x)); }
        if (Share(u,u+to_/a_,ks_/a_)<.5) { if (next>0) best=next; else f.bare=true; }
    } else if (cover<.5 && next>0) best=next;
    if (best<=0 || (nearer && best<=.7)) return f;
    float all_=0, ks=0, hidden=0; float2 off=0;
    [unroll] for (int m=0;m<4;++m) if (q[m]>best*.96 && q[m]<=best) { const float a=ww[m]+1e-3; uint2 p; [branch] if (n<2) p=MapP[Hold(j[m],n3)]; else p=MendP[Hold(j[m],n3)]; const float s=asfloat(p.x); all_+=a; off+=a*Off(p); ks+=a*abs(s); if (s<0) hidden+=a; }
    f.hid=hidden>all_*.5; f.su=u+off/all_; ks/=all_; if (any(f.su<0) || any(f.su>=1) || (nearer && !f.hid)) return f;
    const Cam c=src[n]; const float2 t=float2(c.s.x+(c.s.y-c.s.x)*f.su.x,c.s.w+(c.s.z-c.s.w)*f.su.y); const int2 p=int2(float2((t.x-c.r.x)/(c.r.y-c.r.x),(c.r.w-t.y)/(c.r.w-c.r.z))*float2(w,h)); f.at=At(p);
    // Its way is that of a point of the same thing: at an outline the nearest one may be the ground.
    float most=0, least=1e9, apart=abs(K[Hold(Old(n)+f.at,n1)]-ks)-.02*ks; bool seen=false; [unroll] for (int b=-1;b<=1;++b) [unroll] for (int a=-1;a<=1;++a) { const uint g_=At(p+int2(a,b)); const float z=K[Hold(Old(n)+g_,n1)]; most=max(most,z); least=min(least,z); if (abs(z-ks)<=.06*max(ks,.02)) seen=true; if (abs(z-ks)<apart) { apart=abs(z-ks); f.at=g_; } }
    f.k=best; f.rim=least<ks*.75; f.good=!seen ? 0 : most>ks*1.25+.01 ? 1 : 2; f.soiled=f.good==1 && most>.7 && ks<most*.5; f.beside=most>ks*1.07 && most>ks+.03; f.ks=ks;
    if (!n && least==0 && most>=.02 && most<=.7 && (ks==0 || abs(ks-most)<.06*most)) f.fringe=most;
    if (f.good==2 && n) { [loop] for (int y=-3;y<=3;y+=3) [loop] for (int x=-3;x<=3;++x) if (K[Hold(Old(n)+At(p+int2(x,y)),n1)]>ks*1.25+.3) f.good=1; }
    return f;
}
[numthreads(8,8,1)] void Holes(uint3 id : SV_DispatchThreadID) {
    if (id.x>=w || id.y>=h || Look(0,Mid(id.xy),false).good==2 || Look(1,Mid(id.xy),false).good==2) return;
    uint was; [unroll] for (int b=-3;b<=3;b+=3) [unroll] for (int a=-3;a<=3;a+=3) InterlockedMax(Side[Cell(int2(id.xy)+int2(a,b))],1,was);
}
float4 Weights(float f) { return float4(f*(-.5+f*(1-.5*f)),1+f*f*(-2.5+1.5*f),f*(.5+f*(2-1.5*f)),f*f*(-.5+.5*f)); }
float3 Take(uint n, float2 u) {
    const float2 p=u*float2(W,H)-.5; const int2 o=int2(floor(p)); const float4 a=Weights(p.x-o.x), b=Weights(p.y-o.y); float3 s=0, lo=1, hi=0;
    [unroll] for (int y=0;y<4;++y) [unroll] for (int x=0;x<4;++x) { const float3 t=Pics.Load(int4(clamp(o+int2(x-1,y-1),0,int2(W,H)-1),uint(src[n].more.y),0)).rgb; s+=a[x]*b[y]*t; if ((x==1 || x==2) && (y==1 || y==2)) { lo=min(lo,t); hi=max(hi,t); } }
    return clamp(s,lo-.15*(hi-lo),hi+.15*(hi-lo));
}
// A place of up to three points with the same near thing on both sides of it is a crack in that.
bool Crack(int2 p, float k) {
    float a=0, b=0; [unroll] for (int i=1;i<3;++i) [unroll] for (uint n=0;n<2;++n) { a=max(a,asfloat(MapK[Hold(n*w*h+At(p-int2(i,0)),n3)])); b=max(b,asfloat(MapK[Hold(n*w*h+At(p+int2(i,0)),n3)])); }
    return min(a,b)>max(.7,k*1.4) && abs(a-b)<.2*max(a,b);
}
// Where a place of the world, seen as near as k, lies in the picture of source n: false where that shows something else, or an edge beside it.
bool Shows(uint n, float3 q, out float2 su, out uint at) {
    const Cam c=src[n]; const float3 e=Eye(c,q); float2 u; su=0; at=0; if (!Uv(c.s,e,su) || !In(su) || !Uv(c.r,e,u) || !In(u)) return false;
    const int2 g=int2(u*float2(w,h)); const float want=-1/e.z; float most=0, least=1e9; at=At(g);
    [unroll] for (int i=0;i<5;++i) { const float z=K[Hold(Old(n)+At(g+int2(i==1 ? 1 : i==2 ? -1 : 0,i==3 ? 1 : i==4 ? -1 : 0)),n1)]; most=max(most,z); least=min(least,z); }
    // The fine colour of a twig can fall between the five coarse points of the cross in the last eye.
    // Once it moves, that colour must not be accepted as a stationary mark in open sky.
    [branch] if (n==1 && want<2e-5) {
        [unroll] for (int i=4;i<8;++i) most=max(most,K[Hold(Old(n)+At(g+kWays[i]),n1)]);
    }
    return most<want*1.08+.004 && least>want*.92-.004;
}
float3 Dot(uint n, int2 p) { return Pics.Load(int4(clamp(p,0,int2(W,H)-1),uint(src[n].more.y),0)).rgb; }
// Whether source n shows this colour there, give or take a pixel and a half.
bool Has(uint n, float2 su, float3 is, float3 other) {
    const int2 p=int2(su*float2(W,H)); float3 lo=1, hi=0, centre=0;
    [unroll] for (int y=-1;y<=1;++y) [unroll] for (int x=-1;x<=1;++x) {
        const float3 t=Dot(n,p+int2(x,y)); lo=min(lo,t); hi=max(hi,t); if (x==0 && y==0) centre=t;
    }
    const float3 give=.01+.05*is;
    if (all(is>=lo-give) && all(is<=hi+give)) return true;
    // On the fractional side a sample one pixel away can still straddle a stroke beyond the three nearest texels.
    // Check its actual contribution, not the full colour of a texel two places away.
    const float2 size=float2(W,H), edge=su+sign(frac(su*size)-.5)/size;
    const float3 part=Pics.SampleLevel(Smooth,float3(edge,src[n].more.y),0).rgb;
    if (all(is>=min(lo,part)-give) && all(is<=max(hi,part)+give)) return true;
    // A stroke that brightens can exceed every previous sample. Where only this eye sees it against a wall,
    // subtract the other eye's wall colour. Require light of the same hue already at the centre, up to a modest gain.
    const float3 was=centre-other, now=is-other;
    const float low=max(was.r,max(was.g,was.b)), high=max(now.r,max(now.g,now.b));
    return low>.15 && high>low && high<=1.55*low && all(min(was,now)>=-.02) && all(abs(low*now-high*was)<=.035*high);
}
// What has no depth of its own, as a strand of light, a spark on snow or a gleam on wet rock, has another place in each eye, and that of the
// drawn one is wrong in the made one: it jumped aside and back with every pair, 13 pixels in his recording of 25 December, 61:14. Where a thing
// stands still and each eye by itself goes on showing what it showed, they differ by where they are and not by when: then the made eye's own
// last picture is right. Rain, a flash or water does not go on so, and comes from the drawn eye as everything did.
#include "eye_lights.hlsl"

// The last ground beside a figure holds some of the figure's colour. Where the made eye sees the ground go on there, that stood by itself as a dark dash,
// two to eight pixels off the figure, and came and went with the pairs (SEEN in his recording of 25 December, 9:23 to 9:30). It belongs next to the
// figure and nowhere else: elsewhere the same ground is taken a step or two farther from it. In the game it did no harm; that it helps is not proven.
bool Clear(float2 u, inout Found pick) {
    if (!clears || !pick.beside || !pick.good) return false;
    const int2 g=int2(pick.at%w,pick.at/w), here=int2(u*float2(w,h)); int2 away=0; float most=0;
    [unroll] for (int b=-1;b<=1;++b) [unroll] for (int a=-1;a<=1;++a) { if (K[Hold(Old(pick.from)+At(g+int2(a,b)),n1)]>pick.ks*1.07) away-=int2(a,b);
        [unroll] for (uint n=0;n<2;++n) most=max(most,asfloat(MapK[Hold(n*w*h+At(here+int2(a,b)),n3)])); }
    if (all(away==0) || most>pick.k*1.07) return false;
    const Cam c=src[pick.from]; const float2 one=float2(c.r.y-c.r.x,c.r.w-c.r.z)/float2(c.s.y-c.s.x,c.s.w-c.s.z)/float2(w,h);
    [unroll] for (int i=2;i>0;--i) { const int2 d=sign(away)*i; const float2 su=pick.su+d*one;
        // The sky behind a silhouette has zero depth in the source. Only another zero can match it.
        if (abs(K[Hold(Old(pick.from)+At(g+d),n1)]-pick.ks)<=.06*pick.ks && In(su)) { pick.su=su; return true; } }
    return false;
}
// The rim of a near thing holds some of the ground behind it, and there the made eye sees another one: that of the drawn eye stood around an arm as a
// row of dots, bright ones before a slope in the shade (SEEN in the simulator, 26 December, S099, trial 004). Its share goes, and the made
// eye's own ground beside the arm takes its place, or the arm where that is not known.
bool Rimmed(float2 u, Found pick, inout float3 is) {
    if (!clears || pick.from || pick.good!=2 || !pick.rim || pick.k<=.7) return false;
    const int2 g=int2(pick.at%w,pick.at/w); int2 away=0;
    [unroll] for (int b=-1;b<=1;++b) [unroll] for (int a=-1;a<=1;++a) if (K[Hold(Old(0)+At(g+int2(a,b)),n1)]<pick.ks*.75) away+=int2(a,b);
    if (all(away==0)) return false;
    const int2 d=sign(away); const Cam c=src[0]; const float2 one=float2(c.r.y-c.r.x,c.r.w-c.r.z)/float2(c.s.y-c.s.x,c.s.w-c.s.z)/float2(w,h), in_=pick.su-2*d*one, out_=pick.su+3*d*one;
    if (!In(in_) || !In(out_) || abs(K[Hold(Old(0)+At(g-2*d),n1)]-pick.ks)>.1*pick.ks || K[Hold(Old(0)+At(g+3*d),n1)]>pick.ks*.75) return false;
    const float3 thing=Dot(0,int2(in_*float2(W,H))), ground=Dot(0,int2(out_*float2(W,H))), apart=ground-thing; const float far_=dot(apart,apart); if (far_<.003) return false;
    const float share=saturate(dot(is-thing,apart)/far_); if (share<.04) return false;
    const float2 beyond=u+3*d/float2(w,h); float3 own=thing; Found f=Look(0,beyond,false); if (f.good<2 || f.k>pick.k*.75) f=Look(1,beyond,false);
    if (In(beyond) && f.good==2 && f.k<pick.k*.75) own=Dot(f.from,int2(f.su*float2(W,H)));
    is=saturate(is+share*(own-ground)); return true;
}
// In sky both sides of a narrow silhouette, sample the whole soft edge at its own disparity.
// Taking the sky at its disparity here can put a second outline a few pixels aside. Going back
// to the older picture there leaves the old outline behind as the wind takes the branch along.
float OnSky(int2 p) {
    const int2 q=clamp(p,0,int2(drawnW,drawnH)-1);
    return Depth.Load(int3(q.x+tile,q.y,0))/src[0].more.z;
}
bool Thin(float2 u, inout Found f) {
    if (!clears || f.k>.7 || (f.good && f.fringe<=0)) return false;
    const Cam c=src[0]; const float3 ray=Ray(to.s,u);
    float2 sky; if (!Uv(c.r,Eye(c,World(to,ray*1e5)),sky) || !In(sky)) return false;
    const int2 a=int2(sky*float2(drawnW,drawnH));
    const float behind=OnSky(a), k=f.fringe>0 ? f.fringe : behind;
    if (k<.02 || k>.7 || (behind>0 && abs(behind-k)>.08*k)) return false;
    const float3 e=Eye(c,World(to,ray/k)); float2 at, su;
    if (!Uv(c.r,e,at) || !In(at) || !Uv(c.s,e,su) || !In(su)) return false;
    if (abs(at.x-sky.x)*drawnW>12 || (f.good && f.ks>0 && abs(f.ks-k)>.08*k)) return false;
    const int2 b=int2(at*float2(drawnW,drawnH)); const float near_=OnSky(b);
    if (near_>0 && abs(near_-k)>.08*k) return false;
    const int2 p=near_>0 ? b : a;
    if (p.x<5 || p.x+5>=int(drawnW) || OnSky(p-int2(5,0))!=0 || OnSky(p+int2(5,0))!=0) return false;
    // Keep the motion of the right surface. The picture is finer than the map of points.
    const float cover=Share(u,su,k);
    const bool solid=cover>=.5;
    const int2 g=int2(at*float2(w,h)); const float want=solid ? k : 0;
    uint mark=At(g); float off=abs(K[Hold(Old(0)+mark,n1)]-want);
    [branch] if (off>.06*want) { [unroll] for (int i=0;i<8;++i) {
        const uint j=At(g+kWays[i]); const float d=abs(K[Hold(Old(0)+j,n1)]-want);
        if (d<off) { mark=j; off=d; }
    } }
    if (off>.06*want) return false;
    // When both views see open sky, leave its detail at infinity, including breaks in the clouds.
    [branch] if (cover<.1 && behind==0 && near_==0 && OnSky(a-int2(1,0))==0 && OnSky(a+int2(1,0))==0) {
        float2 far_; if (!Uv(c.s,Eye(c,World(to,ray*1e5)),far_) || !In(far_)) return false;
        su=far_;
    }
    f=(Found)0; f.k=solid ? k : 1e-5; f.ks=want; f.su=su; f.at=mark; f.good=2;
    return true;
}
// The far edge check can reject an otherwise clean patch just outside the drawn field.
bool StillPatch(float2 u, Found f) {
    if (count<4 || src[1].more.x!=0 || src[3].more.w==0 || src[1].p.w<-.05 || src[1].p.w>=0 ||
        src[3].p.w<-.125 || src[3].p.w>=src[1].p.w || any(abs((f.su-u)*float2(W,H))>.125)) return false;
    const float3 q=World(to,Ray(to.s,u)/f.k);
    float2 a,b; uint j;
    if (!Uv(src[0].r,Eye(src[0],q),a) || (a.x>=0 && a.x<=1)) return false;
    if (any(Still(Steps[Hold(Old(1)+f.at,n1)])!=0) || any(Unpack(Way2[Hold(f.at,n2)])!=0)) return false;
    if (!Shows(3,q,b,j) || any(abs((b-u)*float2(W,H))>.125)) return false;
    return all(abs(Dot(1,int2(f.su*float2(W,H)))-Dot(3,int2(b*float2(W,H))))<.024);
}
// A bar hides the road in the drawn eye. The other eye sees it, but taking the
// previous colour at the road's depth carries the rider's shadow away with the
// road. In two draws of this eye, look for the same light beside the rider
// and a change of light on the very same patch of road. Paint fails the latter.
float Peak(float3 rgb) { return max(rgb.r,max(rgb.g,rgb.b)); }
float3 RiderShade(float2 u, Found f, float3 ground) {
    if (count<4 || src[1].more.w==0 || src[3].more.w==0 || src[1].more.x!=0 || src[3].more.x!=0 ||
        src[1].p.w<-.05 || src[1].p.w>=0 || src[3].p.w<-.125 || src[3].p.w>=src[1].p.w) return ground;
    const float3 step=to.p.xyz-src[1].p.xyz, past=src[1].p.xyz-src[3].p.xyz;
    if (dot(step,step)<.0025 || dot(step,past)<=0 || any(Still(Steps[Hold(Old(1)+f.at,n1)])!=0) || (Way2[Hold(f.at,n2)].y>>16)) return ground;
    // Look(0) rejects ground colour if a near object reaches any of nine depth samples.
    // Check that same footprint. Only visibility comes from neighbours, never illumination.
    const float3 q=World(to,Ray(to.s,u)/f.k);
    float2 at;
    if (!Uv(src[0].r,Eye(src[0],q),at) || !In(at)) return ground;
    const int2 g=int2(at*float2(w,h));
    [branch] if (K[Hold(Old(0)+At(g),n1)]<=.7) {
        float most=0;
        [unroll] for (int n=0;n<8;++n) most=max(most,K[Hold(Old(0)+At(g+kWays[n]),n1)]);
        if (most<=max(.7,f.k*1.25+.01)) return ground;
    }
    float2 here, then, there; uint i;
    if (!Shows(1,q-step,here,i) || any(Still(Steps[Hold(Old(1)+i,n1)])!=0)) return ground;
    const float3 first=Pics.SampleLevel(Smooth,float3(here,src[1].more.y),0).rgb;
    const float difference=abs(Peak(first)-Peak(ground));
    [branch] if (difference<.04) return ground;
    if (!Shows(3,q-step-past,then,i) || !Shows(3,q-step,there,i)) return ground;
    const float3 other=Pics.SampleLevel(Smooth,float3(then,src[3].more.y),0).rgb;
    const float3 earlier=Pics.SampleLevel(Smooth,float3(there,src[3].more.y),0).rgb;
    if (abs(Peak(first)-Peak(other))>.08) return ground;
    const float gap=abs(Peak(ground)-Peak(earlier));
    // Only carry the change in illumination. Leave the road's grain, depth and
    // motion at their projected positions. All channels must change together.
    const float3 gain=first/max(earlier,.05);
    if (any(gain<.28) || any(gain>3.5) || !(all(gain<.88) || all(gain>1.14)) ||
        Peak(gain)>1.45*min(gain.r,min(gain.g,gain.b))) return ground;
    // The old penumbra may already have changed the light on this patch of road.
    // Ask for this very point on the older draw. All channels must agree on how
    // far its light has travelled. Undo only that fraction, keeping today's grain.
    [branch] if (gap>.03 || difference<.15) {
        float2 same;
        if (abs(Peak(first)-Peak(earlier))>=.15 && Shows(3,q,same,i)) {
            const float3 base=Pics.SampleLevel(Smooth,float3(same,src[3].more.y),0).rgb;
            const float3 span=base*(gain-1);
            const float part=dot(ground-base,span)/max(dot(span,span),.001);
            if (!any(Still(Steps[Hold(Old(3)+i,n1)])!=0) && abs(Peak(base)-Peak(earlier))<=.08 && part>.04 && part<1 &&
                Peak(abs(ground-base-part*span))<=.04)
                return saturate(ground*gain/(1+part*(gain-1)));
        }
        if (gap>.08 || difference<.15) return ground;
    }
    return saturate(ground*gain);
}
[numthreads(8,8,1)] void Compose(uint3 id : SV_DispatchThreadID) {
    if (id.x>=W || id.y>=H) return;
    const float2 u=(id.xy+.5)/float2(W,H); Found pick=Look(0,u,false);
    // A twig thinner than one point of the map can fall between the four nearest points.
    // Ask along both axes one step farther. The drawn depth will have the last word.
    [branch] if (clears && pick.k<2e-5 && pick.fringe<=0) {
        const int2 g=int2(u*float2(w,h)); float nearest=0;
        [unroll] for (int i=0;i<4;++i) nearest=max(nearest,asfloat(MapK[Hold(At(g+2*kWays[i]),n3)]));
        if (nearest>=.02 && nearest<=.7) pick.fringe=nearest;
    }
    bool thin=false; [branch] if (pick.fringe>0 || !pick.good) thin=Thin(u,pick);
    float behind=pick.good==1 ? pick.k : 0;  // what stands there by a picture whose colour is not taken so near an edge: painted from that, then
    // At the rim of a near thing the drawn eye's point may hold the ground's colour. Where the picture before shows the same thing, that one is right.
    [loop] for (uint i=1;i<count;++i) { const bool clean=pick.good==2 && !pick.bare, rim=clean && i==1 && pick.rim && pick.k>.7; if (clean && i>1) break; Found f=Look(i,u,clean && !rim);
        [branch] if (i==1 && !pick.good && pick.k==0 && f.good==1 && f.hid && f.k>4.5 && !f.beside && !f.rim) {
            if (StillPatch(u,f)) f.good=2;
        }
        if (f.good==1 && behind<=0) behind=f.k; if (f.good<2 || (pick.bare && pick.good==2 && !f.hid && f.k>pick.k*.9)) continue;
        if (!clean || (f.k>pick.k*1.1 && f.hid && f.k>.7) || (rim && abs(f.k/pick.k-1)<.1)) pick=f; }
    float layer=1; bool steady=false, own=false; [branch] if (!thin || pick.from) own=Mine(u,pick,steady,layer);  // (what the drawn eye has beside it says nothing of that one)
    // Only the edge of a hand's own colour on the ground beside it: painted from the ground instead.
    if (pick.soiled || (pick.good && pick.from>1 && Crack(int2(u*float2(w,h)),pick.k))) pick.good=0;
    // (256: what a larger DLSS saw there is the figure's outline too, and is not lent)
    bool cleared=thin && !pick.from && pick.ks==0; [branch] if (!own && !cleared) cleared=Clear(u,pick);  // (a statement: the compiler calls both sides of an &&, and Clear moves the pick)
    if (!pick.good && Crack(int2(u*float2(w,h)),behind)) behind=0;
    float3 is=0; [branch] if (pick.good) { is=Take(pick.from,pick.su); if (Rimmed(u,pick,is)) cleared=true; }
    [branch] if (pick.from==1 && pick.good==2 && !cleared && !own && pick.k>.125 && pick.k<.667)
        is=RiderShade(u,pick,is);
    // Only a fixed light has no motion index. Store its distance along the
    // output ray instead, after all surface tests have used the real index.
    const uint j=id.y*W+id.x, source=pick.good ? pick.from+(cleared ? 256 : steady ? kSteadyDetail : 0) : 99;
    Keep(j,uint2(source==kFixedLight ? asuint(layer) : pick.at,source)); Out[id.xy]=float4(is,1);
    Deep[Hold(j,(W*H-1))]=pick.good ? (asuint(pick.k)&~3)|(pick.from ? 2 : 1) : (asuint(behind)&~3)|3;
}

// The few places that no picture shows, from what lies behind them in the row or in the column.
bool Known(int2 p) { return (Deep[Hold(p.y*W+p.x,(W*H-1))]&3)!=3; }
float Far(int2 p) { return asfloat(Deep[Hold(p.y*W+p.x,(W*H-1))]&~3); }
float2 Rim(int2 c, int2 d, int first, int last) { float2 r=float2(1e9,-1); [loop] for (int i=first;i<=last;++i) { const int2 p=c+d*i; if (any(p<0) || p.x>=int(W) || p.y>=int(H) || !Known(p)) break; const float z=Far(p);
    if ((first==4 || i<4) ? z<r.x*.9 : z<=r.x*1.05) r=float2(z,d.x ? p.x : p.y); } return r; }
bool Shown(int2 p) { [branch] if (any(p<0) || p.x>=int(W) || p.y>=int(H)) return false; return Known(p); }
// The last place of the hole on this side: four at a time, then back.
int2 End(int2 c, int2 d, int most) { int i=1; [loop] while (i<most && all(c+d*i>=0) && all(c+d*i<int2(W,H)) && !Known(clamp(c+d*i,0,int2(W,H)-1))) i+=4;
    int to_=i; [unroll] for (int r=1;r<4;++r) if (i-r>0 && Shown(c+d*(i-r))) to_=i-r; return c+d*(to_-1); }
// A hole between two arms: the ground on the other side of one of them, or what a picture told that stands there (Compose, `behind`).
float2 Past(float2 rim, int2 c, int2 d) {
    if (rim.y<0 || rim.x<=.7) return rim;
    const int from=abs((d.x ? c.x : c.y)-int(rim.y)); const float want=Far(c); if (want>0 && abs(rim.x-want)<.25*want) return rim;
    [loop] for (int i=from+8;i<from+640;i+=8) { const int2 p=c+d*i, q=p+d*8; if (any(q<0) || q.x>=int(W) || q.y>=int(H)) break; if (Known(p) && Known(q) && (want>0 ? abs(Far(p)-want)<.25*want && abs(Far(q)-want)<.25*want : max(Far(p),Far(q))<rim.x*.6)) return float2(Far(q),d.x ? q.x : q.y); }
    return rim;
}
// Whether a thing as near as k would lie past the edge of the drawn eye's picture here. Nothing hid it then: what stands beside it goes on.
bool Outside(int2 c, float k) { float2 u; if (k<=0) return false; const bool ahead=Uv(src[0].r,Eye(src[0],World(to,Ray(to.s,(c+.5)/float2(W,H))/k)),u); return !(ahead && In(u)); }
[numthreads(8,8,1)] void Sides(uint3 id : SV_DispatchThreadID) {
    if (id.x>=W || id.y>=H || Known(id.xy)) return;
    const int2 c=id.xy; const int2 from=End(c,int2(-1,0),512), until=End(c,int2(1,0),512); float2 l=Rim(from,int2(-1,0),1,7), r=Rim(until,int2(1,0),1,7);
    // A crack of up to a ninetieth of the picture is one of the cloth where that lies on both sides of it.
    const float want=Far(c); const bool cloth=(want<=0 || want>.75*max(l.x,r.x)) && l.y>=0 && r.y>=0 && abs(l.x-r.x)<.1*max(l.x,r.x) && until.x-from.x<int(W/90);
    if ((l.y<0 || l.x>.7) && (r.y<0 || r.x>.7) && !cloth) { l=Past(l,c,int2(-1,0)); r=Past(r,c,int2(1,0)); }
    const float2 side=l.y<0 ? r : r.y<0 ? l : want>0 ? (abs(l.x-want)<=abs(r.x-want) ? l : r) : l.x<=r.x ? l : r;
    const float2 t=Rim(End(c,int2(0,-1),256),int2(0,-1),4,9), g=Rim(End(c,int2(0,1),256),int2(0,1),4,9), col=t.x<=g.x ? t : g;
    const bool rim=side.y>=0 && (l.y<0 || r.y<0) && Outside(c,side.x);
    // Along an edge that lies flat the same ground stands right above or below, and in the row it may be a hundred pixels off: there the sun lit it, and
    // here it lies in the shade (SEEN in the simulator, 26 December, S136, trial 003: pale strokes around a hand).
    const bool closer=clears && col.y>=0 && side.y>=0 && abs(col.x-side.x)<.15*max(col.x,side.x)+.02 && 3*abs(int(col.y)-c.y)<abs(int(side.y)-c.x);
    const bool use=col.y>=0 && !rim && (side.y<0 || side.x>col.x*1.4+.05 || closer); Side[Hold(c.y*W+c.x,(W*H-1))]=(side.y<0 ? 0xffff : uint(side.y))|(use ? uint(col.y) : 0xffff)<<16;
}
[numthreads(8,8,1)] void Paint(uint3 id : SV_DispatchThreadID) {
    if (id.x>=W || id.y>=H || Known(id.xy)) return;
    const int2 c=id.xy; const uint own=Side[Hold(c.y*W+c.x,(W*H-1))]; const int side=own&0xffff, col=own>>16; float n=0; float3 sum=0;
    if (col!=0xffff) { const int d=col>c.y ? 1 : -1; const float k0=Far(int2(c.x,col)); [loop] for (int m=0;m<6;++m) [loop] for (int t=-6;t<=6;t+=2) { const int2 p=clamp(int2(c.x+t,col+d*m),0,int2(W,H)-1); if (Known(p) && abs(Far(p)-k0)<.3*k0+.02) { ++n; sum+=Out[p].rgb; } } }
    if (n==0 && side!=0xffff) { const int far_=abs(side-c.x), reach=min(24,1+far_/3); const float k0=Far(int2(side,c.y));
        [loop] for (int t=-4;t<=4;++t) { const int y=clamp(c.y+t*reach/4,0,int(H)-1); int s0=Known(int2(c.x,y)) ? c.x : int(Side[Hold(y*W+c.x,(W*H-1))]&0xffff); if (s0==0xffff) continue; const int d=s0>c.x ? 1 : -1;
            [loop] for (int m=0;m<4;++m) { const int2 p=int2(s0+d*(m*(1+far_/8)),y); if (p.x<0 || p.x>=int(W) || !Known(p) || abs(Far(p)-k0)>.3*k0+.02) continue;
                bool rim=false; [loop] for (int q=-3;q<=3;++q) if (!Known(int2(clamp(p.x+q,0,int(W)-1),p.y))) rim=true; if (rim) continue; const float g=exp(-.12*t*t-.3*m); n+=g; sum+=g*Out[p].rgb; } }
        if (n==0) { n=1; sum=Out[int2(side,c.y)].rgb; } }
    if (n>0) Out[c]=float4(sum/n,1);
}

// How near what a place was painted from is.
float Ground(int2 p) { const uint side=Side[Hold(p.y*W+p.x,(W*H-1))]; return (side&0xffff)!=0xffff ? Far(int2(side&0xffff,p.y)) : (side>>16)!=0xffff ? Far(int2(p.x,side>>16)) : 0; }
// The same in the order of Paint, which takes the column wherever Sides names one. There a nearer thing may stand beside the hole in the row, and the
// colour of the ground above went along with that (READ, 26 December: what it does to a picture is not known). Lend keeps Ground.
float Painted(int2 p) { const uint col=Side[Hold(p.y*W+p.x,(W*H-1))]>>16; return col!=0xffff ? Far(int2(p.x,col)) : Ground(p); }

// The sky has no depth, and here it is laid as a thing 100 km away. For the made eye it came out as one: right on the line where the generator asks
// whether a place is sky at all (Near in frame_warp.hlsl), where a rounding may decide it from pixel to pixel (READ, not seen). Nearer than
// this it is a thing: a sky taken from an older picture, whose eye looked elsewhere, comes to lie up to half as near again.
static const float kSky=2e-5;
// Depth and motion of both eyes as the game writes them for a pair, and as finely, up to the size of the picture: S is 0 for the drawn eye, 1 for the made one. The motion
// leads to the same eye in the frame before, whose spans count without the shift inside a pixel.
[numthreads(8,8,1)] void Lead(uint3 id : SV_DispatchThreadID) {
    if (id.x>=leadW || id.y>=leadH) return;
    const uint side=S ? 1-eye : eye; const float2 at=(id.xy+.5)/float2(leadW,leadH); float k; float3 q, way=0;
    if (!S) {
        float3 step, with; k=Ways(min(int2(at*float2(drawnW,drawnH)),int2(drawnW,drawnH)-1),at,step,with); q=World(src[0],Ray(src[0].r,at)/max(k,1e-5));
        if (any(step!=0)) way=k>.7 ? LastStep(step,with).xyz : step;
    } else {
        const int2 full=min(int2(at*float2(W,H)),int2(W,H)-1); uint2 kept=Kept(full.y*W+full.x); const bool light=kept.y==kFixedLight;
        const float layer=light ? asfloat(kept.x) : 1;
        kept.x=light ? 0 : kept.x; kept.y&=255;
        if (kept.y<4) { k=Far(full); if (kept.y==0) { const uint3 st=Steps[Hold(Old(0)+kept.x,n1)]; if (any(Still(st)!=0)) way=k>.7 ? LastStep(Still(st),With(st)).xyz : Still(st); } else if (kept.y==1 && !light) way=Unpack(Way2[Hold(kept.x,n2)]); }
        else k=(leads&2) ? Painted(full) : Ground(full);
        // Keep the wall depth for occlusion. Project the same point that supplied the colour.
        q=World(to,Ray(to.s,at)*layer/max(k,1e-5));
    }
    float2 u; const bool seen=Uv(was[side].s,Eye(was[side],q-way*(to.p.w-was[side].p.w)),u);
    const uint2 place=uint2(id.x+side*leadW,id.y); DepthOut[place]=S && (leads&1) && k<kSky ? 0 : k*(S ? to.more.z : src[0].more.z); MotionOut[place]=(seen ? u-at : 4)/float2(side ? -1 : -.5,.5);
}

// Each pixel of the made eye takes along what is known of the place that it came from. None where it came from an older picture or was painted, and
// less and less towards such a place, so that no line shows where it ends. The eyes are not shown the same part of what is drawn: what the
// larger picture of source 0 leaves out, the last one of the made eye itself has.
bool Lends(uint kept) { const uint from=kept&~kSteadyDetail; return from<2 && (lends>>(from&1)&1); }
// Catmull-Rom in five samples, as dense_eyes.hlsl takes it.
float Fine(Texture2D<float> t, float2 in_) {
    const float2 whole=float2(lentW,lentH), at=in_*whole, c=floor(at-.5)+.5, r=at-c, w0=r*(r*(1-.5*r)-.5), w3=r*r*(.5*r-.5), m=1-w0-w3;
    const float2 a=max(c-1,.5)/whole, b=(c+r*(.5+r*(2-1.5*r))/m)/whole, d=min(c+2,whole-.5)/whole; const float4 k=float4(w0.x*m.y,w3.x*m.y,w0.y*m.x,w3.y*m.x);
    return (m.x*m.y*t.SampleLevel(Smooth,b,0)+k.x*t.SampleLevel(Smooth,float2(a.x,b.y),0)+k.y*t.SampleLevel(Smooth,float2(d.x,b.y),0)
        +k.z*t.SampleLevel(Smooth,float2(b.x,a.y),0)+k.w*t.SampleLevel(Smooth,float2(b.x,d.y),0))/(m.x*m.y+dot(k,1));
}
// Where the thing as near as k that a place shows is in the larger picture of source n, by the points around it that show the same thing. How much
// that counts: all of it, and less towards a border of that picture where its eye goes on.
float Place(uint n, float2 u, float k, float4 part, out float2 at) {
    const float2 g=u*float2(w,h)-.5; const int2 o=int2(floor(g)); const float2 r=g-o; float all_=0; float2 off=0;
    [unroll] for (int i=0;i<4;++i) { const uint j=n*w*h+At(o+int2(i&1,i>>1)); const float q=asfloat(MapK[Hold(j,n3)]); if (abs(q-k)>k*.04) continue; const float a=(i&1 ? r.x : 1-r.x)*(i>>1 ? r.y : 1-r.y)+1e-3; all_+=a; off+=a*Off(MapP[Hold(j,n3)]); }
    at=0; if (all_<=0) return 0;
    at=(u+off/all_-part.xy)/part.zw; const float2 end=part.xy+part.zw; float in_=1;
    if (part.x>1e-3) in_=min(in_,at.x); if (part.y>1e-3) in_=min(in_,at.y); if (end.x<.999) in_=min(in_,1-at.x); if (end.y<.999) in_=min(in_,1-at.y);
    at=saturate(at); return smoothstep(0,.03,in_);
}
// Places around a pixel, near ones only: a hole is a strip of a few pixels beside a near thing as a rule, and would take far more than itself.
static const float2 kAround[16]={float2(1.4,0),float2(.7,1.21),float2(-.7,1.21),float2(-1.4,0),float2(-.7,-1.21),float2(.7,-1.21),float2(2.47,.8),float2(1.53,2.1),
    float2(0,2.6),float2(-1.53,2.1),float2(-2.47,.8),float2(-2.47,-.8),float2(-1.53,-2.1),float2(0,-2.6),float2(1.53,-2.1),float2(2.47,-.8)};
[numthreads(8,8,1)] void Lend(uint3 id : SV_DispatchThreadID) {
    if (id.x>=lentW || id.y>=lentH) return;
    LentOut[id.xy]=0;
    const float2 u=lentTo.xy+(id.xy+.5)/float2(lentW,lentH)*lentTo.zw; const int2 p=clamp(int2(u*float2(W,H)),0,int2(W,H)-1);
    const uint2 kept=Kept(p.y*W+p.x); const uint from=kept.y;
    if (!Lends(from)) return;
    // It fades towards that place, and hardly where what lies there is behind this thing: there the thing ends anyway.
    const float k=Far(p); float near_=4;
    [loop] for (int i=0;i<16;++i) { const int2 q=clamp(int2(floor(u*float2(W,H)+kAround[i])),0,int2(W,H)-1); [branch] if (!Lends(Kept(q.y*W+q.x).y)) near_=min(near_,length(kAround[i])*((Known(q) ? Far(q) : Ground(q))<k*.96 ? 2 : 1)); }
    float share=0, has=0; float2 at;
    [branch] if (from==kFixedLight && (lends&2)) {
        // The wall's motion must not shift the fine detail of this light either.
        float2 su; const float layer=asfloat(kept.x);
        if (Uv(src[1].s,Eye(src[1],World(to,Ray(to.s,u)*layer/max(k,1e-5))),su)) {
            at=(su-lentThen.xy)/lentThen.zw;
            if (In(at)) { has=Fine(StopsThen,at); share=1; }
        }
        // Beyond the crop a nearer stroke cannot borrow the wall's detail.
        if (layer<1 && share==0) return;
    }
    [branch] if (from==kSteadyDetail && (lends&2)) {
        // Keep the ordinary blend at the edge of the map or when the old depth no longer fits.
        [branch] if (Place(1,u,k,lentThen,at)==1) { has=Fine(StopsThen,at); share=1; }
    }
    [branch] if (share==0 && (from&~kSteadyDetail)==0) { share=Place(0,u,k,lentNow,at); [branch] if (share>0) has=share*Fine(StopsNow,at); }
    [branch] if (share<1 && (lends&2)) { const float rest=(1-share)*Place(1,u,k,lentThen,at); [branch] if (rest>0) has+=rest*Fine(StopsThen,at); }
    LentOut[id.xy]=clamp(has*saturate((near_-.7)/2.6),-1,1);
}
