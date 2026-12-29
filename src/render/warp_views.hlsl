// What all passes of frame_warp.hlsl know: how the two eyes saw, and where a point was in the frame before. From FS25VR too, whose
// licence is at the end of frame_warp.hlsl.
//
// "n" is the newest pair and "n-1" the one before. A field is one eye's motion and distance, at the size the game draws at.
cbuffer C : register(b0)
{
    float4 tanCur;    // what n's picture spans, as tangents: left, right, bottom, top
    float4 tanPrev;   // n-1's
    float4 rel0;      // n's eye to n-1's eye, as the head moved (rows, metres, OpenXR axes)
    float4 rel1;
    float4 rel2;
    float2 mvScale;   // a motion vector to a share of the eye's picture
    float invZ1;      // 1 / distance at depth 1. At depth 0 it is 0
    float maxShift;   // the largest motion, as a share of the picture
    float2 size;      // of the eye's picture, in pixels
    float2 ext;       // of the field, in texels
    float f;          // how far from n-1 (0) to n (1)
    float eye;        // 0 left, 1 right: which half of the pictures, the motion and the depth
    float2 drawn;     // field: what the game drew of the eye, in its own texels
    float4 cam[3];    // the centre of a texel that the game drew to its place in the frame before by the camera alone, w: what 1 of depth adds. 0: not known
    float4 body[4];   // left hand, right hand, shoulders and neck motion. w: `came`, cargo (1, 2) and camera translation across the view (4)
    float3 up;        // in the room, in the same axes. 0: nobody knows where his body is
};
Texture2D<float4> t0 : register(t0);  // field: motion vectors; then n's picture
Texture2D<float4> t1 : register(t1);  // field: depth; then n's field
SamplerState lin : register(s0);

struct V { float4 pos : SV_Position; };

V vs(uint id : SV_VertexID)
{
    V o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}

// Where (uv, y down) a point at 'uv' with 1/distance 'iz', static in the tracking space (moving
// only with the head), was in the previous game frame's image, minus uv. ok: false
// for a point behind the previous camera.
float2 HeadFlow(float2 uv, float iz, out bool ok)
{
    float z = 1.0 / max(iz, 1e-6);
    float3 p = float3(lerp(tanCur.x, tanCur.y, uv.x) * z, lerp(tanCur.w, tanCur.z, uv.y) * z, -z);
    float3 q = float3(dot(rel0.xyz, p) + rel0.w, dot(rel1.xyz, p) + rel1.w, dot(rel2.xyz, p) + rel2.w);
    ok = q.z < -1e-4;
    float2 t = q.xy / max(-q.z, 1e-4);
    float2 prev = float2((t.x - tanPrev.x) / (tanPrev.y - tanPrev.x), (tanPrev.w - t.y) / (tanPrev.w - tanPrev.z));
    return prev - uv;
}

// Where a point that stands still relative to the head, at p in n's view, is in n-1's image.
float2 ToPrev(float2 p, float iz)
{
    bool ok;
    const float2 h = HeadFlow((p + 0.5) / ext, iz, ok);
    return ok ? p + h * ext : p;
}
// Its 1/distance there: a turning head changes that too, towards the sides of the view.
float PrevZ(float2 p, float iz)
{
    const float2 uv = (p + 0.5) / ext;
    const float3 d = float3(lerp(tanCur.x, tanCur.y, uv.x), lerp(tanCur.w, tanCur.z, uv.y), -1);
    return iz / max(-(dot(rel2.xyz, d) + rel2.w * iz), 1e-4);
}
// The other way: from n-1's image to n's view; iz becomes the 1/distance there.
float2 FromPrev(float2 p, inout float iz)
{
    const float2 uv = (p + 0.5) / ext;
    const float z = 1.0 / max(iz, 1e-6);
    const float3 q = float3(lerp(tanPrev.x, tanPrev.y, uv.x) * z, lerp(tanPrev.w, tanPrev.z, uv.y) * z, -z)
                     - float3(rel0.w, rel1.w, rel2.w);
    const float3 c = rel0.xyz * q.x + rel1.xyz * q.y + rel2.xyz * q.z;  // (a rotation: its transpose)
    if (c.z > -1e-4) return p;
    iz = iz > 0 ? -1 / c.z : 0;  // (the sky stays the sky)
    const float2 t = c.xy / -c.z;
    return float2((t.x - tanCur.x) / (tanCur.y - tanCur.x), (tanCur.w - t.y) / (tanCur.w - tanCur.z)) * ext - 0.5;
}

static const int2 kDir[8] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};

static const float kAlike = 0.06;  // 1/distance of one surface in the two frames, relative
// ... of one that moves by v (texels): it may come closer or go away too, by 0.3 of what it moves across the view
// (a tilted steering wheel's rim; all of it also pairs reel parts with what is behind them)
float AlikeZ(float2 v)
{
    const float2 t = v / ext * float2(tanCur.y - tanCur.x, tanCur.w - tanCur.z);
    return min(kAlike + 0.3 * length(t), 0.3);
}

// One surface in the two frames: its motion may turn and change by a part of itself.
bool AlikeP(float4 a, float4 b)
{
    const float2 d = a.xy - b.xy;
    return abs(a.z - b.z) <= AlikeZ(a.xy) * a.z && dot(d, d) <= max(4, 0.1 * dot(a.xy, a.xy));
}

static const float kPlain = 1;  // what moves alike to this (texels) counts as one surface
// Stricter than AlikeP, whose allowance grows with the speed: a sleeve that moves fast over a glove would count as the glove.
bool Shows(float4 a, float4 o)
{
    const float2 d = a.xy - o.xy;
    return dot(d, d) <= kPlain * kPlain || (o.w == 0 && dot(d, d) <= 1.5 * 1.5 && abs(a.z - o.z) <= kAlike * a.z);
}

// How far before its place in n a point is at f, when it moved by v from n-1 to n while its surroundings turned
// by -'turn' in the image (turn: from n back to n-1): back along the arc between its two ends, which stay exact (turn 0: the straight line).
// A steering wheel turns by tens of degrees a game frame: on the chords its rim would shrink.
float2 Back(float2 v, float turn)
{
    const float s = 1 - f;
    if (abs(turn) < 0.01) return s * v;
    const float a = 0.5 * (s - 1) * turn, k = sin(0.5 * s * turn) / sin(0.5 * turn);
    const float co = cos(a) * k, si = sin(a) * k;
    return float2(co * v.x - si * v.y, si * v.x + co * v.y);
}

// Half a word of t6. x: the turn (radians, 11 bits), y: how far the texel keeps its shading in place (0..1, 5 bits; see Hold).
float2 Way(uint h) { return float2(int(h >> 5 & 2047) - 1024, h & 31) * float2(2 / 1023.0, 1 / 31.0); }
uint PackW(float2 w) { return uint(round(clamp(w.x * 0.5, -1, 1) * 1023) + 1024) << 5 | uint(round(saturate(w.y) * 31)); }
// Offsets of up to 511 texels: the field's limit (kMaxFieldInterp) at 2044 texels, a wheel's rim (0.15 uv) at 3400.
int2 OffI(uint s) { return int2(s >> 10 & 1023, s & 1023) - 512; }
bool FitsI(int2 off) { return all(off > -512) && all(off < 512); }
uint PackO(int2 off) { return uint(off.x + 512) << 10 | uint(off.y + 512); }

static const float kShear = 0.25;

// A picture holds both eyes side by side. Half a pixel is kept from the seam: the other eye must not bleed in.
float2 Half(float2 p)
{
    const float2 uv = clamp((p + 0.5) / ext, 0.5 / size, 1 - 0.5 / size);
    return float2((uv.x + eye) * 0.5, uv.y);
}

// How far the eye has gone on by the time that this picture is seen, from where the picture has it: metres to the right, up and back, in n's own
// axes. The headset turns a picture to the newest look but cannot move it, so each thing is moved here, by its own distance: a point at p.
static const float3 later = cam[0].xyz;
static const float3 came = float3(body[0].w, body[1].w, body[2].w);  // the same from n-1 to n. (rel0 to rel2 have the head's turn alone)
// How far a point at p that stands still goes across the view while the eye goes by `way`.
float2 Passes(float2 p, float iz, float3 way)
{
    const float2 uv = (p + 0.5) / ext, d = float2(lerp(tanCur.x, tanCur.y, uv.x), lerp(tanCur.w, tanCur.z, uv.y));
    return ((d - way.xy * iz) / max(1 + way.z * iz, 0.25) - d) / float2(tanCur.y - tanCur.x, tanCur.z - tanCur.w) * ext;
}
// How much of the neck's way a point at p in n goes along with (0..1), by its place alone: all of it at his chest and down his trunk, none at a hand and
// at what it holds, which stay where they are in the room, and an elbow by half. How far a sleeve comes along was told by its motion once, a little
// differently from pair to pair, and moved by that it trembled (SEEN 25 December).
float OnBody(float2 p, float iz)
{
    [branch] if (iz < 1 / 1.6 || !any(up)) return 0;
    const float2 uv = (p + 0.5) / ext;
    const float3 at = float3(lerp(tanCur.x, tanCur.y, uv.x), lerp(tanCur.w, tanCur.z, uv.y), -1) / iz, chest = body[2].xyz, below = at - chest;
    float nearest = length(below + up * clamp(-dot(below, up), 0, 0.55)), off = max(nearest - 0.1, 0), w = 1 / (off * off + 4e-4);
    float2 sum = w * w;
    nearest -= 0.25 * smoothstep(-0.05, 0.1, dot(below, up));  // (above his shoulders is what he has on them: a crate goes as one, to its far side)
    [unroll] for (int k = 0; k < 2; k++) {
        const float3 arm = chest - body[k].xyz, from = at - body[k].xyz;
        const float whole = max(length(arm), 1e-3), x = dot(from, arm) / whole, aside = length(from - arm * saturate(x / whole));
        // (the glove goes as one, and the shoulder as the chest; the elbow hangs beside this line, so it is a wide one)
        nearest = min(nearest, aside), off = max(aside - 0.04, 0), w = 1 / (off * off + 4e-4);
        sum += w * w * float2(saturate((x - 0.1) / max(whole - 0.25, 0.05)), 1);
        if (uint(body[3].w) >> k & 1) off = max(length(from) - 0.25, 0), w = 1 / (off * off + 4e-4), sum.y += w * w;  // (cargo in it stays as one too)
    }
    return sum.x / sum.y * (1 - smoothstep(0.3, 0.45, nearest));
}
// How far a point goes across the view by the way of the eye since the pair: it is at p in the picture and at in_ in n, and `stands` is Stands() there.
float2 GoesBy(float2 p, float2 in_, float iz, float stands) { return Passes(p, iz, later - (1 - stands) * OnBody(in_, iz) * body[3].xyz); }
// The w of the field has two things: how much a texel stands in the world, in fifteenths and four to each, and its flag (-1 to 1).
float PackF(float flag, float stands) { return 4 * round(15 * stands) + min(flag, 1); }
float StandsOf(float w) { return floor((w + 1.5) / 4) / 15; }
float FlagOf(float w) { return w - 4 * floor((w + 1.5) / 4); }
// A bright coloured projection over a moving surface can lie between two of the samples
// that voted on its motion. Both pictures must agree on the colour at the fixed location.
bool FixedLight(Texture2D<float4> previous, float2 at, float4 surface)
{
    // Use the surface at the stationary spot. The moving sample may have come from a different depth.
    [branch] if (abs(surface.x) <= 2 || surface.z <= 1.0 / 8 || surface.z >= 1.0 / 1.5) return false;
    const float3 now = t0.SampleLevel(lin, Half(at), 0).rgb;
    const float high = max(now.r, max(now.g, now.b)), low = min(now.r, min(now.g, now.b));
    [branch] if (high < 0.5 || high - low < 0.2) return false;
    const float2 back = ToPrev(at, surface.z);
    if (any(back < 0) || any(back > ext - 1)) return false;
    const float3 then = previous.SampleLevel(lin, Half(back), 0).rgb;
    return all(abs(now - then) <= 0.04);
}
// When neither moving sample is usable, a fixed projection can be borrowed from
// the next texel even though the two images agree on the darker place beside it.
// Require a local vote for fixed shading and the same surface at this place.
bool FixedGap(Texture2D<float4> previous, Texture2D<float4> field, Texture2D<uint> turn, int2 at, float4 here, float iz, out float4 both)
{
    both = 0;
    if (here.z <= 1.0 / 8 || abs(here.z - iz) > kAlike * iz || abs(here.x) <= max(2, 2 * abs(here.y))) return false;
    const float2 back = ToPrev(at, here.z);
    if (!all(back >= 0) || !all(back <= ext - 1)) return false;
    const int3 was = int3(int2(round(clamp(back, 0, ext - 1))), 0);
    const uint local = turn.Load(int3(at, 0)) & 31, old = (turn.Load(was) >> 16) & 31;
    [branch] if (max(local, old) < 16 || !(abs(field.Load(was).z - PrevZ(at, here.z)) <= kAlike * here.z)) return false;
    const float3 now = t0.SampleLevel(lin, Half(at), 0).rgb;
    const float3 then = previous.SampleLevel(lin, Half(back), 0).rgb;
    both = float4(at, back);
    return all(abs(now - then) <= 0.04);
}
// The four texels around the pixel each tell where their surface is in the two images; blended by their closeness to it.
// Toward its own border a picture counts for less and less. While the view turns the two do not end at the same place, and the
// game darkens its corners, so a picture that stops at once leaves a line. Where both stand still this changes nothing.
float Inner(float2 p)
{
    const float2 at = (p + 0.5) / ext, side = min(at, 1 - at);
    return saturate(min(side.x, side.y) / 0.06) + 1e-3;
}
// The way w of a point at p, less and less of it towards the side of the picture that it goes away from: nothing is there to come in from
// outside, so an arm that reaches past the picture is stretched a little and stays whole.
float2 Kept(float2 p, float2 w)
{
    return w * saturate((w < 0 ? ext - 1 - p : p) / max(4 * abs(w), 1e-3));
}
// The same in whole pixels nearly everywhere, so that the texels are taken as the game drew them: read between them, the pair's own picture lost 3 to 10 %
// of its finest detail while he walked. It goes over from one pixel to the next within a sixth of the way, not at a line.
float2 Whole(float2 w)
{
    const float2 px = w / ext * size;
    const float2 low = floor(px);
    return (low + smoothstep(0.42, 0.58, px - low)) / size * ext;
}
// Where a point of n is at f. Past n nothing shows what a quick thing uncovers: a swung handle that went on by 85 pixels left a comb of itself, and
// an arm that came in from the side was cut off. So there it goes on by a few pixels only, and stays whole at the side.
static const float kOnward = 12;  // pixels
float2 PlaceOf(float2 in_, float2 v, float turn)
{
    const float2 back = Back(v, turn);
    [branch] if (f <= 1) return in_ - back;
    return in_ + Kept(in_, -back * min(1, kOnward / max(length(back / ext * size), 1e-3)));
}
