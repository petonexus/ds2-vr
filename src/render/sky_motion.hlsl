// A packed 16:16 motion sample goes through unchanged unless its pixel has exactly the reverse-Z clear value.
// The game neither clears nor writes the sky there: it finds what any earlier frame left, and gets the camera's vector.
// What the game draws over the sky without depth, such as snow, writes a vector of its own in its frame. That one stays.
// Where such a flake was in the last two frames, over the sky or over the ground, DLSS can still show it. Those places are
// marked for trail_clean.hlsl. Their vectors stay as they are, because frame generation reads them too.
// The host's vectors and depth are only read. What it writes is the mod's own.
cbuffer Setup : register(b0) {
    uint width;
    uint height;
    uint markPitch;
    uint keeps;    // zero when nobody wants the depth and the motion of this pair later
    float4 rows[6];
    float4 closer[2];  // what the camera's own way adds to the rows, times the depth
    uint past;     // where the game's vectors of the frame before start. Their lowest bits hold the marks
    uint now;      // where those of this frame go
    // 1: `past` is the frame before. 2 and 4: the left or the right eye was last drawn two frames ago, and `older` leads there. 8: this frame
    // has only that eye, in the left tile, and the marks of the right one keep what moved by itself. 16: `past` keeps that too.
    uint flags;
    float reach;   // as a depth: what is this near takes its own way from the mean of what is around it. 0: nothing does
    float4 beside; // that eye's `closer` without the way that the player walks
    float4 older[3];  // the rows, and in w what the camera's own way adds, times the depth
}
Texture2D<float> depth : register(t0);
Texture2D<float2> given_ : register(t1);     // the game's vectors
RWByteAddressBuffer marks : register(u0);
RWTexture2D<float2> eyes[2] : register(u1);  // the result, each eye at the corner of its own
RWTexture2D<float2> kept_motion : register(u3);
RWTexture2D<float> kept_depth : register(u4);

// In pixels. Haze at the horizon is within 1.44 of the camera (another jitter).
static const float kOwn=2;
static const int2 kAround[8]={{64,0},{-64,0},{0,64},{0,-64},{45,45},{-45,45},{45,-45},{-45,-45}};
static const int2 kBeside[4]={{24,0},{0,24},{17,17},{17,-17}};
// The mark of a pixel: 3 a flake is here, 2 and 1 one was here one and two frames ago, 0 none. One bit in each half.
static const uint kMark=0x00010001, kFlake=3;

int2 Inside(int2 at, int left) { return clamp(at,int2(left,0),int2(left+int(width),height)-1); }
float Depth(uint2 at) { return depth.Load(int3(at,0)); }
bool Clear(uint2 at) { return Depth(at)==0; }
float2 Given(uint2 at, float2 unit) { return given_.Load(int3(at,0))/unit; }
// What the thing did by itself, in pixels: `rest` of what the game gave. That is written in halves. From an eye to the other, each with a field of its
// own, all goes a quarter of the picture aside, and there a half has steps of a sixth of a pixel at 1434 across. One such step is no way of the
// thing: led by it, what stands still was looked for beside its place in the last picture, twice a pair, and came out soft.
float2 Spacing(float2 given, float2 unit) {
    return exp2(floor(log2(max(abs(given*unit),6.2e-5)))-10)/abs(unit);
}
float2 Own(float2 rest, float2 given, float2 unit, float least) {
    const float2 steps=Spacing(given,unit);
    return rest*float2(abs(rest)>least*steps);
}
// A slow hand goes less than such a step from pair to pair, and was led as if it stood still: up to a third of a pixel off in each of the two frames.
// The way from eye to eye differs from place to place on it, so the halves fall to both sides, and the mean of nine is right to a tenth of a step
// (CALCULATED from the game's own frames of 25 December 2026: .10 pixel off before, .04 so). `goes`: as in `closer`.
static const int2 kSame[8]={{1,2},{-1,-2},{2,-1},{-2,1},{5,2},{-5,-2},{2,-5},{-2,5}};
float2 Mean(int2 at, int left, float far, float2 rest, float2 unit, float3 goes) {
    const uint base=left ? 3 : 0;
    float2 sum=rest;
    float count=1;
    for (uint i=0;i<8;++i) {
        const int2 there=at+kSame[i], held=Inside(there,left);
        const float depth_=Depth(held);
        const float3 ray=float3(float2(there.x-left,there.y)+0.5,1);
        const float3 was=float3(dot(rows[base].xyz,ray),dot(rows[base+1].xyz,ray),dot(rows[base+2].xyz,ray))+goes*depth_;
        if (any(there!=held) || abs(depth_-far)>0.03*far || was.z<=0.25) continue;
        const float2 one=Given(held,unit)-(was.xy/was.z-ray.xy);
        if (!all(abs(one-rest)<1)) continue;
        sum+=one;
        ++count;
    }
    return sum/count;
}
uint Packed(float2 vector_) { return f32tof16(vector_.x)|(f32tof16(vector_.y)<<16); }
// The move of a thing that stands still in the world, as deep as `far`, by the camera alone. The sky is at 0.
bool Still(int2 at, int left, float far, out float2 move) {
    const uint base=left ? 3 : 0;
    const float2 position=float2(at.x-left,at.y)+0.5;
    const float3 ray=float3(position,1);
    const float3 was=float3(dot(rows[base].xyz,ray),dot(rows[base+1].xyz,ray),dot(rows[base+2].xyz,ray))+closer[left ? 1 : 0].xyz*far;
    move=was.xy/max(was.z,0.25)-position;
    return was.z>0.25;
}

// Neither still nor the camera's move, and not what most of the sky around it has: that is a pane with the sky behind it.
bool MovesByItself(int2 at, int left, float2 camera, float2 unit) {
    float2 move=Given(at,unit);
    if (!(all(abs(move)<4096) && length(move)>kOwn && distance(move,camera)>kOwn)) return false;
    uint sky=0, same=0;
    for (uint i=0;i<8;++i) {
        const int2 there=at+kAround[i], near=Inside(there,left);
        if (any(near!=there) || !Clear(near)) continue;
        ++sky;
        if (distance(Given(near,unit),move)<0.5+0.25*length(move)) ++same;
    }
    return same*2<sky;
}

// The vector of a flake on the depth of what is behind it: the ground on both sides stands still and goes on under it.
bool FloatsBefore(int2 at, int left, float far, float2 unit) {
    float2 still;
    const float2 move=Given(at,unit);
    if (!Still(at,left,far,still) || !all(abs(move)<4096) || distance(move,still)<=kOwn) return false;
    uint ground=0;
    for (uint i=0;i<4;++i) {
        const int2 one=at+kBeside[i], two=at-kBeside[i], a=Inside(one,left), b=Inside(two,left);
        const float da=Depth(a), db=Depth(b);
        float2 stillA, stillB;
        const bool seen=Still(a,left,da,stillA) && Still(b,left,db,stillB);
        const bool level=min(da,db)>0 && abs((da+db)*0.5-far)<0.1*far, rests=distance(Given(a,unit),stillA)<kOwn && distance(Given(b,unit),stillB)<kOwn;
        if (all(a==one) && all(b==two) && seen && level && rests) ++ground;
    }
    return ground>=2;
}

// A speck that writes depth: it moves by itself, and there is only sky all around it. A branch or a finger goes on somewhere.
bool SpeckBeforeSky(int2 at, int left, float far, float2 unit) {
    float2 still;
    const float2 move=Given(at,unit);
    if (!Still(at,left,far,still) || !all(abs(move)<4096) || distance(move,still)<=kOwn) return false;
    bool alone=true;
    for (uint i=0;i<4;++i) {
        const int2 one=at+kBeside[i], two=at-kBeside[i], a=Inside(one,left), b=Inside(two,left);
        if (any(a!=one) || any(b!=two) || !Clear(a) || !Clear(b)) alone=false;
    }
    return alone;
}

uint Mark(int2 at, int left) {
    const int2 near=Inside(at,left);
    const uint kept=marks.Load(past+near.y*markPitch+near.x*4);  // (this buffer has no bounds: outside, the card is lost)
    return (kept&1)|((kept>>15)&2);
}
// What is around the place too: DLSS spreads a flake over the pixels beside it.
uint MarkAround(int2 at, int left) {
    uint most=0;
    for (int y=-1;y<=1;++y) for (int x=-1;x<=1;++x) most=max(most,Mark(at+int2(x,y),left));
    return most;
}

// How a thing moved by itself since the frame before, and how near it is, for the frame after: 11 bits each in 1/32 pixel, 8 in sixteenths of
// a power of two. 0: nothing is known. In the unused tile alone both mark bits
// together mean the step is relative to the rider. Neither 0 nor 3 cleans a trail.
static const int2 kNext[5]={{0,0},{1,0},{-1,0},{0,1},{0,-1}};
float Nearness(float far) { return 16*log2(far)+256; }
uint Kept(float2 rest, float far) {
    if (far<=0 || !all(abs(rest)<31)) return 0;
    const uint2 steps=uint2(round(rest*32)+1024);
    const uint packed=steps.x|(steps.y<<11)|(uint(clamp(Nearness(far),0,255))<<22);
    return ((packed&0x7fff)<<1)|((packed>>15)<<17);
}
// The same thing in the frame before, which showed the other eye. What that eye did not have in its picture takes the way of what is
// nearest at its edge, about as near: the rest of the arm, mostly.
bool Before(float2 position, float2 move, float far, bool tied, inout bool rider, out float2 rest) {
    const int2 last=int2(width,height)-1, place=int2(floor(position+move)), edge=clamp(place,0,last);
    const float within=any(place!=edge) ? 6.5 : 1.5;
    rest=0;
    for (uint i=0;i<5;++i) {
        const int2 at=clamp(edge+kNext[i],0,last);
        const uint kept=marks.Load(past+at.y*markPitch+(at.x+width)*4), packed=((kept>>1)&0x7fff)|((kept>>17)<<15);
        if (!packed || (!tied && rider!=((kept&kMark)==kMark)) || abs((packed>>22)+0.5-Nearness(far))>within) continue;
        rider=(kept&kMark)==kMark;
        rest=(float2(packed&2047,(packed>>11)&2047)-1024)/32;
        return true;
    }
    return false;
}

[numthreads(8,8,1)]
void main(uint3 pixel : SV_DispatchThreadID) {
    if (pixel.x>=2*width || pixel.y>=height) return;
    const uint at=pixel.y*markPitch+pixel.x*4;
    float2 result=given_.Load(int3(pixel.xy,0));
    const uint given=Packed(result);
    const int left=pixel.x>=width ? width : 0;
    const uint base=left ? 3 : 0;
    const float2 unit=float2(rows[base].w,rows[base+1].w);
    const bool follows=(flags&1) && !(left && (flags&16)), written=follows && ((marks.Load(past+at)^given)&~kMark);
    const float far=Depth(pixel.xy);
    float2 move=Given(pixel.xy,unit), camera;
    const bool seen=Still(pixel.xy,left,0,camera);
    bool flake=false;
    if (far==0) {
        const float2 encoded=camera*unit;
        if (seen && all(abs(encoded)<2.0)) {
            flake=written && MovesByItself(pixel.xy,left,camera,unit);
            if (!flake) {
                result=float2(f16tof32(f32tof16(encoded.x)),f16tof32(f32tof16(encoded.y)));
                move=camera;
            }
        }
    } else flake=FloatsBefore(pixel.xy,left,far,unit) || SpeckBeforeSky(pixel.xy,left,far,unit);
    uint mark=flake ? kFlake : 0;
    if (follows && !flake && all(abs(move)<4096)) {
        const uint was=MarkAround(int2(floor(float2(pixel.xy)+0.5+move)),left);
        mark=max(was,1)-1;
    }
    uint moved=0;
    if (flags&(left ? 4 : 2)) {
        // The camera's part over both frames is known, and what moves by itself told its step at the frame before. No two steps of a hand are
        // the same: with the last one taken twice, gloves were led 0.2 to 0.7 pixels off and came out soft (S112).
        // Where nothing was told it went on as it does now. The player's arms go with the camera: what stands still seems to pass them, and
        // a sleeve at 30 cm would be led 60 pixels away by that. The smaller rest tells which.
        const float3 ray=float3(float2(pixel.x-left,pixel.y)+0.5,1);
        const float3 turned=float3(dot(older[0].xyz,ray),dot(older[1].xyz,ray),dot(older[2].xyz,ray)), was=turned+float3(older[0].w,older[1].w,older[2].w)*far;
        float2 once;
        // Looking back on a ride, the world point at this depth can lie behind
        // the older camera. The rider was still in view. Leaving the raw vector
        // here would send a sleeve to the other eye in each successive pair.
        const bool recent=Still(pixel.xy,left,far,once), world=recent && was.z>.25;
        const float3 then=float3(dot(rows[base].xyz,ray),dot(rows[base+1].xyz,ray),dot(rows[base+2].xyz,ray))+beside.xyz*far;
        const float2 given_now=Given(pixel.xy,unit);
        const bool own=(far!=0 || flake) && all(abs(given_now)<4096);
        const bool carried=own && far>0 && !flake && then.z>.25 && turned.z>.25;
        // A receding wall can still match the last interval even when the
        // older projection is lost. Keep its input vector in that case.
        const float2 rest=given_now-once, along=given_now-(then.xy/max(then.z,.25)-ray.xy);
        bool rider=carried && (!recent || dot(along,along)<dot(rest,rest));
        if (world || rider) {
            const bool close=reach>0 && far>=reach && own && !flake;
            bool told=false;
            float2 before=0;
            if (own && far>0 && (flags&16)) {
                // On stopping, wall and sleeve agree to a stored step (1/32 px).
                // Only the other eye's mark can tell which moved on the first interval.
                // At large disparities a half can span several such steps.
                // If both predictions fit the sample, keep its earlier reference.
                // A vertical lift tells us nothing about a tie in the horizontal projection, and vice versa.
                const bool2 rounds=max(abs(rest),abs(along))<=.5*Spacing(given_now,unit);
                const bool2 same=abs(along-rest)<1./32;
                const bool tied=world && carried && (same.x || rounds.x) && (same.y || rounds.y);
                told=Before(ray.xy,given_now,far,tied,rider,before);
            }
            // Store and add the two steps in the same frame of reference. A valid
            // world step from the other eye does not describe a passenger's swing.
            float2 step=rider ? along : rest;
            if (close) step=Mean(pixel.xy,left,far,step,unit,rider ? beside.xyz : closer[left ? 1 : 0].xyz);
            step=Own(step,given_now,unit,close ? .2 : 1.01);
            if (own) moved=Kept(step,far);
            if (rider && moved) moved|=kMark;
            const float3 there=rider ? turned : was;
            const float2 twice=(there.xy/there.z-ray.xy+(own ? step+(told ? before : step) : 0))*unit;
            if (all(abs(twice)<2)) result=float2(f16tof32(f32tof16(twice.x)),f16tof32(f32tof16(twice.y)));
        }
    }
    if (left) eyes[1][uint2(pixel.x-width,pixel.y)]=result;
    else eyes[0][pixel.xy]=result;
    if (keeps) {
        kept_motion[pixel.xy]=result;
        kept_depth[pixel.xy]=far;
    }
    if (left && (flags&8)) return;
    marks.Store(now+at,(given&~kMark)|(mark&1)|((mark&2)<<15));
    if (flags&8) marks.Store(now+at+width*4,moved);
}
