// Makes the pictures between two real pairs, for one eye at a time. Adapted from the shaders in src/warp.cpp of FS25VR at
// d7fa2a17 (https://github.com/206airmail/FS25VR), whose licence is at the end of this file.
// The field of each pair comes from warp_motion.hlsl, iflow from warp_flow.hlsl.
//
// Once for a pair, however many pictures are made in it: iclear, icurve and imark, iflow. For each picture: isplat and isplatp, iplan, ilight,
// then iwarp. What stands side by side here needs no order: both write other textures, or the nearest wins.
#include "warp_hands.hlsl"

static const int kTurnStep[3] = {4, 9, 17};  // (icurve)
static const int kHoldStep[5] = {1, 2, 4, 8, 14};
static const int kStep[14] = {1, 2, 3, 4, 5, 6, 8, 10, 13, 17, 22, 29, 38, 50};
static const float kLen[8] = {1, 1, 1, 1, 1.4, 1.4, 1.4, 1.4};
// What each picture counts for. Past n (f over 1, when the next pair is late) everything goes on as it went, and n-1 only shows what n lacks.
static const float kNow = min(f, 1), kThen = max(1 - f, 1e-3);

float3 Image(float2 p) { return t0.SampleLevel(lin, Half(p), 0).rgb; }

Texture2D<float4> t3 : register(t3);       // the eye image of n-1
Texture2D<float4> t4 : register(t4);       // the field of n-1 (its motion n-2 -> n-1)
Texture2D<float4> t5 : register(t5);       // n-1's texels as t4, but with the motion n-1 -> n (iflow; texels)
RWTexture2D<uint> splatRW : register(u2);  // empty when a picture begins: ilight leaves it so
RWTexture2D<uint> markRW : register(u3);   // per texel of n-1: n's texel that shows the same (as the splat)
Texture2D<uint> t6 : register(t6);         // how n's (low half) / n-1's texel turns from n-1 to n and whether it keeps its
                                           // shading in place: see Way (icurve, iflow)
RWTexture2D<uint> turnRW : register(u5);   // t6 while it is written; the high half first holds Differ's
RWTexture2D<float4> flowRW : register(u4); // t5 while it is written
// Per texel of the view (iplan): where the surface there is in n's image (xy) and in n-1's (zw), minus the texel; and the
// bits kInCur.. below (in the texture of the marks, whose first use is over by then).
Texture2D<float4> t7 : register(t7);
RWTexture2D<float4> planRW : register(u6);
Texture2D<uint> t8 : register(t8);
static const uint kInCur = 1, kInPrev = 2;  // n / n-1 shows it there (none: nothing is known)
static const uint kDirty = 4;               // only with something else mixed into it
static const uint kLight = 3, kLit = (1u << 27) - 1;  // the 27 bits from there on: what ilight adds to the colour of a texel that only one of them shows
// This texel, the next, the one below and the one between those are one surface that both images show (ilightq).
static const uint kEven = 1u << 30;

float2 WayOf(int2 s, bool cur)
{
    const uint h = t6.Load(int3(clamp(s, 0, int2(ext) - 1), 0));
    return Way(cur ? h & 0xffff : h >> 16);
}

// A field's flag without what is only for RimP.
float Flag(float w) { w = FlagOf(w); return w < 0 ? w + 1 : w; }
// A field texel: motion per game frame (texels), 1/distance, flag (rim speed, 0.5 edge, 0).
float4 Cur(int2 t)
{
    const float4 v = t1.Load(int3(clamp(t, 0, int2(ext) - 1), 0));
    return all(isfinite(v)) ? float4(v.xy * ext, v.z, Flag(v.w)) : 0;
}
// The same of n-1: its motion to n (as iflow found it; texels), 1/distance in n-1's view, flag.
float4 Prev(int2 t) { const float4 v = t5.Load(int3(clamp(t, 0, int2(ext) - 1), 0)); return float4(v.xyz, FlagOf(v.w)); }
// 1/distance of a field texel of n or n-1, and how much it stands in the world (see Stands).
float2 Rests(int2 t, bool cur) { t = clamp(t, 0, int2(ext) - 1); const float2 v = cur ? t1.Load(int3(t, 0)).zw : t5.Load(int3(t, 0)).zw; return float2(v.x, StandsOf(v.y)); }
// As the field has it: the motion of the game frame before.
float4 PrevRaw(int2 t)
{
    const float4 v = t4.Load(int3(clamp(t, 0, int2(ext) - 1), 0));
    return all(isfinite(v)) ? float4(v.xy * ext, v.z, Flag(v.w)) : 0;
}
// How near, from 16 km (257) to 6 cm (8190), so many steps to a doubling. 1: the sky, behind everything that has a depth.
static const float kSteps = 7933 / 18.0;
uint Near(float iz) { return iz < 1e-5 ? 1 : 257 + uint(clamp(log2(iz) + 14, 0, 18) * kSteps); }
// A mark: 12 bits nearness (0: none) | the offset to n's texel.
uint PackM(uint near, int2 off) { return max(near >> 1, 1) << 20 | PackO(off); }
bool AlikeM(uint m, uint near, float2 v)  // (a mark has half of Near's steps)
{
    return m && abs(int(m >> 20) - int(near >> 1)) <= int(ceil(log2(1 + AlikeZ(v)) * kSteps / 2));
}

// How many metres the camera went into the view from n-1 to n, his ride and his walk in it. 0: not known, or "set own.ride 0". Only for the passes that
// make a picture: the field has its largest motion in the same number.
static const float kRide = maxShift;
// The 1/distance in n-1 of what stands, by its own in n, and the other way. On a board at 12.7 m/s the ground before him comes 0.42 m closer from pair to
// pair, a fifth to a third of its distance: by AlikeZ alone it was another thing in each of the two, and from 6 m/s on nobody saw that a shadow on it stays.
float Before(float iz) { return iz / clamp(1 + kRide * iz, 0.5, 2); }
float After(float iz) { return iz / clamp(1 - kRide * iz, 0.5, 2); }
// Whether `was` is the 1/distance in n-1 of a thing that is at iz in n and went by v (texels): it goes along with him, or it stands.
bool Was(float was, float iz, float2 v)
{
    const float most = AlikeZ(v), stood = Before(iz);
    return abs(was - iz) <= most * iz || (kRide != 0 && abs(was - stood) <= most * stood);
}

// The splat: 11 bits nearness (0: nothing landed) | 1: the source texel is n's, 0: n-1's | its offset.
uint PackI(uint near, bool cur, int2 off) { return (near ? max(near >> 2, 1) : 0) << 21 | (cur ? 1u << 20 : 0) | PackO(off); }
bool IsCur(uint s) { return (s >> 20 & 1) != 0; }

// A splatted texel: where it is at f and for the eye as it is seen (xy) and its 1/distance in n's view; v: its field texel; in_: its place in n.
// seen: false for the eye as the pair has it.
static float2 held;  // of what goes with a hand: its 1/distance at f, and how far the hand turns. 0: it does not
float3 Land(int2 s, bool cur, out float4 v, out float2 in_, bool seen = true)
{
    v = cur ? Cur(s) : Prev(s);
    float iz = v.z;
    in_ = s;
    if (!cur) in_ = FromPrev(s, iz) + v.xy;
    float2 p;
    held = ByHand(in_, v.xy, iz, cur, p);
    [branch] if (held.x == 0) p = PlaceOf(in_, v.xy, WayOf(s, cur).x);
    [branch] if (!seen || !any(later)) return float3(p, iz);
    return float3(p + Whole(Kept(p, GoesBy(p, in_, iz, Rests(s, cur).y))), iz);
}

void Put(float2 l, int2 s, uint near, bool cur)
{
    const int2 n = int2(ext), b = floor(l);
    const float2 w = l - b;
    const int2 lo = int2(w > 0.9), hi = int2(w >= 0.1);
    [loop] for (int y = lo.y; y <= hi.y; y++)
        [loop] for (int x = lo.x; x <= hi.x; x++) {
            const int2 t = b + int2(x, y), off = s - t;
            if (all(t >= 0) && all(t < n) && FitsI(off)) InterlockedMax(splatRW[t], PackI(near, cur, off));
        }
}

// The 1/distance to put texel s at, which Land has just placed; iz: its own. Where a finger curves out of sight a texel is seen aslant: turned to the
// front it is stretched, with the ground in its colour. The other pair sees that place from the front, so there it wins, by less than what lies between two fingers.
float Front(int2 s, bool cur, float iz, float placed)
{
    [branch] if (held.x == 0) return placed;
    bool edge = false;
    [branch] if (held.y > 0.05) [loop] for (int k = 0; k < 16 && !edge; k++) edge = Rests(s + kDir[k & 7] * (1 + (k >> 3)), cur).x < iz * 0.9;
    return held.x * (edge ? 0.97 : 1);
}

// Whether the way of the eye takes a nearer thing beside texel s, whose field texel is a, off it by more than `far` pixels: then the colour of both
// that it has is no use, and it would stay behind as a dotted line where the edge was. An edge's colour reaches two texels.
bool Left(int2 s, bool cur, float4 a, float far)
{
    const float2 own = GoesBy(s, s, a.z, Rests(s, cur).y);
    bool left = false;
    [loop] for (int k = 0; k < 16 && !left; k++) {
        const int2 c = s + kDir[k & 7] * (2 - (k >> 3));
        const float2 b = Rests(c, cur);
        [branch] if (b.x > a.z * (1 + kAlike)) left = any(abs(GoesBy(s, c, b.x, b.y) - own) / ext * size > far);
    }
    return left;
}

float3 ImageP(float2 p) { return t3.SampleLevel(lin, Half(p), 0).rgb; }

// How much the two images differ along the motion of n's texel s (x) and in place (y): a turning tube's highlight
// stays where it is. Two bytes; 0xffff: n-1 does not show it at both places.
uint Differ(int2 s)
{
    const float4 a = Cur(s);
    if (a.w != 0 || dot(a.xy, a.xy) < 0.8) return 0xffff;
    const float2 h = ToPrev(s, a.z), q = h - a.xy;
    if (any(min(h, q) < 0) || any(max(h, q) > ext - 1)) return 0xffff;
    const float2 m = PrevRaw(int2(round(q))).zw, o = PrevRaw(int2(round(h))).zw;
    if (m.y != 0 || o.y != 0 || !Was(m.x, a.z, a.xy) || abs(o.x - a.z) > kAlike * a.z) return 0xffff;
    const float3 i = Image(s), x = abs(i - ImageP(q)), y = abs(i - ImageP(h));
    const uint2 e = min(uint2(sqrt(float2(x.r + x.g + x.b, y.r + y.g + y.b) / 3) * 255 + 0.5), 254);
    return e.x << 8 | e.y;
}
float2 Diff(uint e) { const float2 v = float2(e >> 8, e & 255) / 255; return 3 * v * v; }

[numthreads(8, 8, 1)]
void iclear(uint3 id : SV_DispatchThreadID)
{
    markRW[id.xy] = 0;
    splatRW[id.xy] = 0;  // (ilight leaves it so, but new memory may hold anything: the first picture then came out wrong now and then)
    turnRW[id.xy] = all(id.xy < uint2(ext)) ? Differ(id.xy) << 16 : 0;
}

// Searches around a texel are made once for each surface in a block of 4x4 texels, by its first texel there (a
// root), for all its texels. A group's threads share them out: one search in one direction each (the GPU waits for
// texture reads that depend on each other, not for the sheer number).
static const uint kRoots = 16;         // per group; a surface beyond them gets no result
groupshared float4 gS[64];             // the group's texels: motion, 1/distance, 1: wants a result
groupshared uint gLead[64];            // which texel's result it takes
groupshared uint gSlot[64];            // the search of a root (else kRoots)
groupshared uint gRoot[kRoots];
groupshared uint gRoots;
groupshared float4 gP[kRoots * 8];     // the searches' sums, per direction
groupshared float4 gQ[kRoots * 8];
groupshared float2 gE[kRoots * 8];
groupshared float gF[kRoots * 8];

// Whether field texel r is of a's surface (the same frame's), so many texels away: an arm comes closer all along
bool Goes(float4 a, float4 r, int away = 0)
{
    const float2 e = r.xy - a.xy;
    return abs(r.z - a.z) <= (kAlike + 0.002 * away) * a.z && dot(e, e) <= max(4, 0.1 * dot(a.xy, a.xy));
}
// After gS is filled: finds the roots.
void Lead(uint i)
{
    uint lead = i;
    if (i == 0) gRoots = 0;
    gSlot[i] = kRoots;
    GroupMemoryBarrierWithGroupSync();
    [branch] if (gS[i].w != 0) {
        const uint i0 = i & 36;  // (bits 0..2: x, 3..5: y)
        [loop] for (uint k = 0; k < 16; k++) {
            const uint j = i0 + (k & 3) + (k >> 2) * 8;
            if (j >= i) break;
            if (gS[j].w != 0 && Goes(gS[i], gS[j])) { lead = j; break; }
        }
        if (lead == i) {
            uint slot;
            InterlockedAdd(gRoots, 1, slot);
            if (slot < kRoots) gRoot[slot] = i, gSlot[i] = slot;
        }
    }
    gLead[i] = lead;
    GroupMemoryBarrierWithGroupSync();
}
// Whose search texel i takes the result of (kRoots: none)
uint Slot(uint i)
{
    if (gS[i].w == 0) return kRoots;
    const uint l = gLead[i], s = gSlot[l];
    return s < kRoots ? s : gSlot[gLead[l]];  // (the one taken from may itself take another's)
}

// How n's texels turn (radians, from n back to n-1): the turn that fits how the motion changes over the same
// surface around; 0 unless the motion does change like that, and for what hardly moves. And how far they keep
// their shading in place (0..1): where the images agree clearly better there than along the motion, over the same surface.
[numthreads(8, 8, 1)]
void icurve(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint gi : SV_GroupIndex)
{
    const int2 s = id.xy, n = int2(ext);
    const bool in_ = all(s < n);
    const float4 a = in_ ? Cur(s) : 0;
    gS[gi] = float4(a.xyz, dot(a.xy, a.xy) >= 1);
    Lead(gi);
    [loop] for (uint it = gi; it < min(gRoots, kRoots) * 8; it += 64) {
        const uint root = gRoot[it >> 3];
        const int2 r = int2(gid.xy) * 8 + int2(root & 7, root >> 3), dir = kDir[it & 7];
        const float4 ra = gS[root];
        float4 p = 0, q = 0;  // p: the sums of the motion's change over the offset (as complex numbers), of both squared
        float2 e = 0;         // q: Diff's sums and the number of samples, q.w: p's; close by; e: ... further out
        [branch] if (dot(ra.xy, ra.xy) > 9)
            [unroll] for (int i = 0; i < 3; i++) {
                const int2 o = dir * int(kTurnStep[i]), c = r + o;
                const float4 b = Cur(c);
                const float2 v = b.xy - ra.xy;
                const float oo = dot(o, o), vv = dot(v, v);
                if (any(c < 0) || any(c >= n) || b.w >= 0.75 || abs(b.z - ra.z) > kAlike * ra.z || vv > 1.5 * oo + 1) continue;
                p += float4(dot(o, v), o.x * v.y - o.y * v.x, oo, vv);
                q.w++;
            }
        float far = 0;
        [unroll] for (int k = 0; k < 5; k++) {
            const int2 c = r + dir * kHoldStep[k];
            const uint u = any(c < 0) || any(c >= n) ? 0xffff : turnRW[c] >> 16;
            if (u == 0xffff || !Goes(ra, Cur(c))) continue;
            if (k < 2) q.xyz += float3(Diff(u), 1);
            else e += Diff(u), far++;
        }
        gP[it] = p;
        gQ[it] = q;
        gE[it] = e;
        gF[it] = far;
    }
    GroupMemoryBarrierWithGroupSync();
    if (!in_) return;
    const uint slot = Slot(gi);
    float2 way = 0;
    [branch] if (slot < kRoots) {
        float4 p = 0, q = 0;
        float3 e = 0;
        [loop] for (uint k = slot * 8; k < slot * 8 + 8; k++) p += gP[k], q += gQ[k], e += float3(gE[k], gF[k]);
        if (q.w >= 5) {
            const float2 z = p.xy / p.z;
            // (the share of the change that this explains)
            const float fit = dot(z, z) * p.z / max(p.w, 1e-4);
            if (z.x < 0.9) way.x = clamp(atan2(-z.y, 1 - z.x), -2, 2) * smoothstep(0.5, 0.8, fit) * smoothstep(0.5, 0.5 + 1, length(a.xy) * abs(z.y) / 8);
        }
        if (q.z < 12) q.xyz += e;
        // (in place only if that is clearly better, and the motion clearly wrong)
        if (q.z >= 4) way.y = smoothstep(0.3, 0.6, (q.x - q.y) / max(q.x, 1e-4)) * smoothstep(0.02, 0.05, q.x / q.z);
    }
    turnRW[s] = (turnRW[s] & 0xffff0000) | PackW(way);
}

// n's texels go back along their motion ...
[numthreads(8, 8, 1)]
void isplat(uint3 id : SV_DispatchThreadID)
{
    const int2 s = id.xy;
    if (any(s >= int2(ext))) return;
    float4 a;
    float2 in_;
    const float3 l = Land(s, true, a, in_);
    Put(l.xy, s, Near(Front(s, true, a.z, l.z)), true);
}

// ... and mark what they show in n-1.
[numthreads(8, 8, 1)]
void imark(uint3 id : SV_DispatchThreadID)
{
    const int2 s = id.xy, n = int2(ext);
    if (any(s >= n)) return;
    const float4 a = Cur(s);
    const uint near = Near(a.z);
    const float2 q = ToPrev(s, a.z) - a.xy;
    const int2 b = floor(q);
    const float2 w = q - b;
    const int2 lo = int2(w > 0.9), hi = int2(w >= 0.1);
    [loop] for (int y = lo.y; y <= hi.y; y++)
        [loop] for (int x = lo.x; x <= hi.x; x++) {
            const int2 t = b + int2(x, y);
            if (all(t >= 0) && all(t < n) && FitsI(s - t)) InterlockedMax(markRW[t], PackM(near, s - t));
        }
}

// n-1's texel c (its motion and 1/distance: r) and, from n's texel that landed there (its mark m), how its motion
// changes from the frame before to n (d.xy) and how it goes (d.zw: Way). False: n does not show it.
bool Change(int2 c, uint m, float4 r, out float4 d)
{
    float zn = r.z;
    FromPrev(c, zn);
    const int2 to = c + OffI(m);
    const float4 a = Cur(to);
    const float2 vn = a.xy;
    d = float4(vn - r.xy, Way(turnRW[to] & 0xffff));
    const bool match = AlikeM(m, Near(zn), vn);
    // imark reaches up to four texels. Where motion allows a change of depth too, the sleeve can mark the strap
    // beside it and carry a strip of it along. The closest texel of the mark still shows the sleeve.
    [branch] if (match && a.z > zn * (1 + kAlike)) {
        const int2 at = int2(round(ToPrev(to, a.z) - vn));
        const float z = PrevZ(to, a.z);
        if (any(at != c) && abs(PrevRaw(at).z - z) < 0.5 * abs(r.z - z)) return false;
    }
    return match || (kRide != 0 && AlikeM(m, Near(After(zn)), vn));
}

// n-1's texels go on to n: they cover what n does not show, or shows smaller.
[numthreads(8, 8, 1)]
void isplatp(uint3 id : SV_DispatchThreadID)
{
    const int2 s = id.xy;
    if (any(s >= int2(ext))) return;
    float4 v;
    float2 in_;
    const float3 l = Land(s, false, v, in_);
    if (v.w >= 1) return;  // (mixed with what is in front of it)
    // where it would be in n, n must show it or something nearer: else its motion is not known well enough
    // (n placed the surface elsewhere), and it would be drawn twice
    float iz = v.z;
    const int2 e = int2(round(FromPrev(s, iz) + v.xy));
    if (all(e >= 0) && all(e < int2(ext))) {
        // (in the pair's own picture n-1 only has what n hides: leaves that are gone by now would lie over what n shows between them)
        if (f == 1 && Cur(e).z <= iz * (1 + AlikeZ(v.xy))) return;
        const float least = iz * (1 - AlikeZ(v.xy));
        bool there = false;
        [loop] for (int k = 0; k < 9 && !there; k++) there = Cur(e + int2(k % 3, k / 3) - 1).z >= least;
        if (!there) return;
        // (nor alone to where another thing is, when both pictures show the same where it was: a blade of grass that one frame hit)
        [branch] if (dot(v.xy, v.xy) > 1) {
            const float3 i = ImageP(s);
            int alike = 0;
            [loop] for (int j = 0; j < 8; j++) { const float2 d = Prev(s + kDir[j]).xy - v.xy; alike += dot(d, d) < 1; }
            if (alike <= 2 && all(abs(Image(FromPrev(s, iz)) - i) < 0.06) && any(abs(Image(FromPrev(s, iz) + v.xy) - i) > 0.08)) return;
        }
    }
    Put(l.xy, s, Near(Front(s, false, v.z, l.z)), false);
}

// What neither frame shows: from the closest texel around that is the background (in its own frame something nearer is where the
// hole would come from; not its own edge, it ends there), or from what a nearer one's own picture shows beside it at the hole's
// place (between two fingers all around is finger), else the closest. Nearness 0 marks a fill.
uint Fill(int2 t)
{
    const int2 n = int2(ext);
    float best = 1e9;
    uint src = 0;
    [loop] for (int k = 0; k < 8; k++) {
        [loop] for (int i = 0; i < 14; i++) {
            const int2 c = t + kDir[k] * kStep[i];
            if (any(c < 0) || any(c >= n)) break;
            const uint v = splatRW[c];
            if (!(v >> 21)) continue;
            const int2 s = c + OffI(v);
            const bool cur = IsCur(v);
            float4 a;
            float2 in_;
            const float3 l = Land(s, cur, a, in_);
            if (a.w >= 0.75) continue;  // (a mixed colour: the next one out)
            int2 o = int2(round(s + (t - l.xy))), from = s;  // (the hole's place, as this surface moves)
            float4 there = cur ? Cur(o) : Prev(o);
            float score = kStep[i] * kLen[k];
            if (there.z > a.z * 1.03) score = score * (a.z < there.z * 0.7 ? 1.5 : 1) + (a.w > 0 ? 40 : 0);
            else {  // (this surface ends before the hole: then it is what its picture shows beside it, a few texels on where that is mixed)
                [loop] for (int j = 0; j < 4 && there.w > 0; j++) { o -= kDir[k]; there = cur ? Cur(o) : Prev(o); }
                const bool ends = there.w == 0 && there.z < a.z * 0.97 && all(o >= 0) && all(o < n);
                if (ends) from = o;
                score += ends ? 8 : 1000;
            }
            if (score < best && FitsI(from - t)) { best = score; src = PackI(0, cur, from - t); }
            break;
        }
    }
    return src;
}

// What the way of the eye uncovers beside a near thing, as one piece: the ground beside that thing, taken from as far on as the two went apart, so that
// neighbours in the hole are neighbours on the ground. Fill looks in eight directions for each texel by itself, and where two answers met the ground was
// dotted (SEEN 25 December). p: the place in the picture that has it (cur: n's). False: it is not the eye's way that took them apart here.
bool Beside(int2 t, out float2 p, out bool cur)
{
    p = t, cur = true;
    const float2 way = Passes(t, 1, later), dir = way / max(length(way), 1e-6);
    if (length(way) < 0.25) return false;
    float4 a[2] = {(float4)0, (float4)0};
    float2 to[2] = {(float2)0, (float2)0}, now[2] = {(float2)0, (float2)0}, then[2] = {(float2)0, (float2)0};  // where each of the two is here, in n and in n-1
    int far[2] = {0, 0};
    bool its[2] = {true, true};
    [loop] for (int e = 0; e < 2; e++) {
        [loop] for (int i = 1; i <= 40 && !far[e]; i++) {
            const int2 c = t + int2(round((e ? -dir : dir) * i)), s = c + OffI(splatRW[c]);
            if (any(c < 0) || any(c >= int2(ext))) return false;
            [branch] if (!(splatRW[c] >> 21)) continue;
            its[e] = IsCur(splatRW[c]);
            to[e] = Land(s, its[e], a[e], now[e]).xy;
            then[e] = its[e] ? ToPrev(now[e], a[e].z) - a[e].xy : s;
            if (a[e].w < 0.75) far[e] = i;
        }
        if (!far[e]) return false;
    }
    const int g = a[0].z > a[1].z, o = 1 - g;  // the ground, and what is nearer
    cur = its[g];
    const float2 u = g ? -dir : dir, ground = to[g] - (cur ? now[g] : then[g]), nearer = to[o] - (cur ? now[o] : then[o]);
    const float apart = dot(ground - nearer, u);
    if (a[o].z < a[g].z * 1.15 || apart < 0.5) return false;
    p = t - ground + round(u * (apart + 2.5) / ext * size) / size * ext;  // (2.5: an edge's colour reaches two texels)
    if (any(p < 0) || any(p > ext - 1)) return false;
    const float there = (cur ? Cur(int2(round(p))) : Prev(int2(round(p)))).z;
    return there * there < a[g].z * a[o].z && there > a[g].z * 0.7 - 0.05;  // (nor from beyond a narrow strap: its end would open a crack)
}

// The way of the eye since the pair can open a gap between two near things that touch, a sleeve and the strap under it, and what lies far behind
// would shine through: a bright crack. The further one of the two goes on under the nearer: it fills the gap. g as it is: there is no such gap.
uint Under(int2 t, uint g)
{
    const uint nearer = (g >> 21) + uint(kSteps * 0.15);  // (by half)
    [loop] for (int k = 0; k < 2; k++) {
        const int2 dir = kDir[2 * k];
        int e, i, steps = 0;
        bool beside = true;
        [loop] for (e = 0; e < 2 && beside; e++) {  // (a quick look first: hardly anything has something near on both sides)
            beside = false;
            [loop] for (i = 4; i <= 12 && !beside; i += 4) beside = splatRW[clamp(t + (e ? -dir : dir) * i, 0, int2(ext) - 1)] >> 21 > nearer;
        }
        if (!beside) continue;
        int2 s[2] = {t, t};
        float3 at[2] = {(float3)0, (float3)0};
        [loop] for (e = 0; e < 2; e++)
            [loop] for (i = 1; i <= 14 && at[e].z == 0; i++) {
                const int2 c = clamp(t + (e ? -dir : dir) * i, 0, int2(ext) - 1);
                const uint v = splatRW[c];
                if (v >> 21 <= nearer || !IsCur(v)) continue;
                float4 a;
                float2 in_;
                s[e] = c + OffI(v);
                const float3 l = Land(s[e], true, a, in_, false);
                if (a.w < 0.75) at[e] = l, steps += i;
            }
        const float2 d = at[0].xy - at[1].xy;
        const float apart = dot(d, dir);  // before that way (under 0: the one lay over the other). In n they touch, or all but in this picture
        const int2 from = s[at[0].z > at[1].z] - t;
        if (min(at[0].z, at[1].z) > 0.5 * max(at[0].z, at[1].z) && min(apart, dot(s[0] - s[1], dir)) <= 3 && apart <= min(6, steps - 1) &&
            all(abs(d - apart * dir) <= 6) && FitsI(from))
            return PackI(0, true, from);
    }
    return g;
}

// Whether a frame shows surface a at p: not where something nearer covers it or is mixed into it (the
// other frame shows it clean, usually). 1: at its own edge, where what is behind it is in its colour; 2: within it.
uint Clear(bool cur, float2 p, float4 a)
{
    if (any(p < 0) || any(p > ext - 1)) return 0;
    const float2 b = floor(p), w = p - b;
    float c = 0, dirt = 0, edge = 0;
    [unroll] for (int k = 0; k < 4; k++) {
        const int2 o = int2(b) + int2(k & 1, k >> 1);
        const float4 s = cur ? Cur(o) : Prev(o);
        const float wt = ((k & 1) ? w.x : 1 - w.x) * ((k >> 1) ? w.y : 1 - w.y);
        const bool m = Shows(a, s) && s.z <= a.z * (1 + AlikeZ(a.xy));  // (nothing moves but the head: all move alike)
        // (the sky behind a branch in the wind moves alike, within a texel: it is not the branch, and branch in its colour is no dirt)
        const bool own = m && s.z >= a.z * 0.7;  // (a.z is the larger one where a moving head changed it)
        if (own) c += wt;
        if (m && s.w != 0) edge += wt;
        if (m ? own && s.w >= 0.75 : s.z > a.z) dirt += wt;
    }
    return c > 0.02 && dirt < 0.15 ? edge < 0.02 ? 2 : 1 : 0;
}

// Which of the two images to take a texel from. An edge in one that lies within the surface in the other (it turned) would
// draw a line of what was behind it across the surface: only the other then.
uint Both(uint now, uint then) { return (now && now >= then ? kInCur : 0) | (then && then >= now ? kInPrev : 0); }

// The colour around a place, without its grain.
float3 Around(bool cur, float2 p)
{
    float3 sum = 0;
    [unroll] for (int k = 0; k < 4; k++) {
        const float2 o = p + float2(kDir[k].x + 0.2 * kDir[k].y, kDir[k].y - 0.2 * kDir[k].x) * 2;
        sum += cur ? Image(o) : ImageP(o);
    }
    return sum / 4;
}
float Most(float3 d) { d = abs(d); return max(d.r, max(d.g, d.b)); }
uint PackL(float3 light)  // (what a mark has from kLight on)
{
    const uint3 bits = uint3(round(clamp(light, -1, 1) * 255) + 256);
    return (bits.r << 18 | bits.g << 9 | bits.b) << kLight;
}

// Ground that goes by fast under a light that stays in its place: his shadow before the board. It went along with the ground in both made pictures, 64
// and 31 of 1104 rows too far, and fell back with each one that the game drew; where the newest picture ends a level line cut it (SEEN 26 December).
// One of the two has this piece of ground dark and the other light: the one counts that is as this place is by now (h: the place, in both), and what is
// left goes the way from the one to the other, so that paint on the ground keeps its colour (a green stripe took that of the ground beside it, MEASURED).
// Where only the wrong one shows it, near the lower edge, it is the ground that n has at this place. q: the texel's two places, w: which of them show it.
// placed: the place itself shows this ground too, as far as motion tells. Gives the mark, 0: it is not such ground.
static const float kOther = 0.2;  // (of the picture's own steps: less is made up for by light alone)
uint Lit(float4 h, inout float4 q, uint w, float z, bool placed)
{
    if (any(min(h.xy, h.zw) < 0) || any(max(h.xy, h.zw) > ext - 1)) return 0;
    const float4 g = Cur(int2(round(h.xy))), gp = Prev(int2(round(h.zw)));
    if (g.w != 0 || gp.w != 0 || abs(g.z - gp.z) > kAlike * g.z) return 0;  // (at this place both pairs have to show one plane, that goes by)
    const float3 here = Around(true, h.xy), then = Around(false, h.zw), place = lerp(then, here, kNow);
    const float3 now = Around(true, q.xy) - place, before = Around(false, q.zw) - place, shade = now - before;
    [branch] if ((w & (kInCur | kInPrev)) == (kInCur | kInPrev)) {
        const float was = Prev(int2(round(q.zw))).z;
        if (abs(was - Before(z)) > abs(was - z)) return 0;  // (it went along with him: no ground)
        const float3 goes = lerp(ImageP(h.zw), Image(h.xy), kNow) - ImageP(q.zw);  // from what n-1 has of it to what is seen here
        // (no shadow has gone over it: what it shows is its own, unless a thin one lies between its two places)
        if (Most(shade) < 0.05) return all(goes < -0.05) ? 0 : w;
        const float at = saturate(dot(goes, shade) / dot(shade, shade));  // (how far from before to now)
        return at > 0.5 ? kInCur | PackL((at - 1) * shade) : kInPrev | PackL(at * shade);
    }
    if (placed) return 0;
    const float3 off = w & kInCur ? now : before;
    [branch] if (Most(off) > kOther) {
        if (Most(here - then) > kOther) return 0;
        q = h;
        return kInCur | PackL(place - here);
    }
    const float least = min(abs(off.r), min(abs(off.g), abs(off.b)));  // (light changes all three)
    return (w & (kInCur | kInPrev)) | PackL(all(off > 0) ? -least : all(off < 0) ? least : 0);
}

// What iwarp reads (t7, t8).
[numthreads(8, 8, 1)]
void iplan(uint3 id : SV_DispatchThreadID)
{
    const int2 t = id.xy;
    if (any(t >= int2(ext))) return;
    uint g = splatRW[t];
    bool piece = false, by = true;
    float2 beside = t;
    [branch] if (!(g >> 21)) {
        [branch] if (any(later)) piece = Beside(t, beside, by);
        [branch] if (!piece) g = Fill(t);
    } else if (any(later)) g = Under(t, g);
    uint w = 0, lit = 0;
    float4 q = t.xyxy;
    [branch] if (g && !piece) {
        const int2 s = t + OffI(g);
        const bool cur = IsCur(g);
        const float2 way = WayOf(s, cur);
        float4 a;
        float2 in_;
        const float3 l = Land(s, cur, a, in_);
        const float z = l.z;  // (in n's view)
        q.xy = in_ + (t - l.xy);
        q.zw = cur ? ToPrev(q.xy, a.z) - a.xy : s + (t - l.xy);
        const float4 an = float4(a.xy, z, a.w), ap = cur ? float4(a.xy, max(a.z, PrevZ(q.xy, a.z)), a.w) : a;  // (as n / n-1 sees it)
        w = Both(Clear(true, q.xy, an), Clear(false, q.zw, ap));
        const bool fastSide = a.w == 0 && a.z > 1.0 / 8 && a.z < 1.0 / 1.5 &&
                              abs(a.x) > max(max(2, 2 * abs(a.y)), 0.05 * ext.x * a.z);
        // Lateral travel is measured independently of forward travel. On a diagonal the shadow still stays beside him.
        const bool across = (uint(body[3].w) & 4u) != 0 && fastSide;
        const bool road = kRide != 0 || across;
        bool held = way.y > 0.5;
        [branch] if (!road && f < 1 && !any(later) && FixedLight(t3, t, Cur(t)))
            held = false, q = float4(t, ToPrev(t, Cur(t).z)), w = kInCur | kInPrev;
        bool near = held;  // icurve answers for blocks of four. A shadow may lie in the next one.
        [branch] if (!held && road) [loop] for (int j = 0; j < 4 && !near; j++) near = WayOf(s + kDir[j] * 4, cur).y > 0.5;
        [branch] if (across && !near) near = WayOf(t, true).y > 0.5;
        [branch] if (near) {  // its shading stays in place: the colour from there, if the surface is there
            const float2 still = t - (l.xy - PlaceOf(in_, a.xy, way.x));
            const float4 h = float4(still, ToPrev(still, z));
            const uint wh = Both(Clear(true, h.xy, an), Clear(false, h.zw, ap));
            // A narrow shadow disappears in Lit's surrounding samples. When both images agree
            // on the light here, take the pigment from the road and match its strongest channel.
            // At the bottom only one image may have this patch. Keep its paint.
            const bool both = w == (kInCur | kInPrev);
            [branch] if (across && (g >> 21) && (both || (w && kRide != 0))) {
                // Approaching a plane, the motion at h can differ from q's by more than Clear's single texel.
                bool plane = wh == (kInCur | kInPrev);
                [branch] if (!plane && kRide != 0 && all(min(h.xy, h.zw) >= 0) && all(max(h.xy, h.zw) <= ext - 1)) {
                    const float4 here = Cur(int2(round(h.xy))), then = Prev(int2(round(h.zw)));
                    plane = here.w == 0 && then.w == 0 && abs(here.z - then.z) <= kAlike * here.z &&
                            AlikeP(an, here) && AlikeP(ap, then);
                }
                const float3 now = Image(h.xy), past = ImageP(h.zw);
                const float here = Most(now), then = Most(past);
                // FixedLight's colour test on a panel moving forward with the camera. The road changes depth.
                [branch] if (both && wh == w && abs(kRide) * a.z >= 0.025 && here >= 0.5 &&
                             here - min(now.r, min(now.g, now.b)) >= 0.2 && all(abs(now - past) <= 0.04)) {
                    const float other = Rests(int2(round(cur ? q.zw : q.xy)), !cur).x;
                    if (abs(other - a.z) < abs(other - (cur ? Before(a.z) : After(a.z)))) q = h, lit = w;
                }
                [branch] if (!lit && plane && abs(here - then) < 0.05) {
                    const float3 ground = Image(q.xy), old = ImageP(q.zw);
                    const float x = Most(ground), y = Most(old), light = lerp(then, here, kNow);
                    const bool newer = w == kInCur || (both && abs(x - light) <= abs(y - light));
                    const float value = newer ? x : y;
                    const float gain = clamp(light / max(value, 0.05), 0.33, 3);
                    lit = both && !held && abs(x - y) < 0.05 && light >= min(x, y) - 0.05 ? w :
                        (newer ? kInCur : kInPrev) | PackL((newer ? ground : old) * (gain - 1));
                }
            }
            [branch] if (!lit && road && g >> 21 && abs(Cur(int2(round(h.xy))).z - a.z) < 0.3 * a.z) lit = Lit(h, q, w, a.z, held && wh != 0);
            if (lit) w = lit & (kInCur | kInPrev);
            else if (held && wh) q = h, w = wh;
        }
        const bool filled = !(g >> 21);
        const float2 from = cur ? q.xy : q.zw;
        bool stained = false;
        [branch] if (any(later)) stained = Left(int2(round(from)), cur, a, 2);
        if (stained) w = lit = 0;
        [branch] if (stained) piece = Beside(t, beside, by);
        [branch] if (f == 1 && cur && !filled && !lit && !(w & kInCur)) { [branch] if (!Left(s, true, a, 0.5)) w = kInCur; }
        [branch] if (!w && !road && f < 1 && !any(later) && z < kArm) {
            const float4 here = Cur(t);
            float4 atRest;
            [branch] if (here.z < kArm && FixedGap(t3, t4, t6, t, here, z, atRest)) q = atRest, w = kInCur | kInPrev;
        }
        if (!w) {
            w = cur ? kInCur : kInPrev;
            [branch] if (filled) {  // a piece of what lies beside the hole, not one place again and again
                const float2 d = round(l.xy - t);
                const float far = max(1, max(abs(d.x), abs(d.y)));
                const int2 o = s + int2(round(d * ((exp2(ceil(log2(far))) + 2 * any(later)) / far - 1)));  // (2 on, off an edge that the eye alone uncovers: its colour is mixed in there)
                q = ((cur ? Clear(true, o, an) : Clear(false, o, ap)) ? o : s).xyxy;
            }
            else {
                w |= kDirty;
                [loop] for (int k = 0; k < (stained ? 24 : 16); k++) {  // (the same surface's a step or two further on, if it is clean; between two texels three)
                    const int2 o = kDir[k & 7] * (1 + (k >> 3));
                    [branch] if (!(cur ? Clear(true, from + o, an) : Clear(false, from + o, ap))) continue;
                    bool again = false;
                    [branch] if (stained) again = Left(int2(round(from)) + o, cur, a, 2);
                    [branch] if (!again) { q += o.xyxy; w &= ~kDirty; break; }
                }
            }
        }
    }
    if (piece) q = beside.xyxy, w = by ? kInCur : kInPrev, lit = 0;
    planRW[t] = q - t.xyxy;
    markRW[t] = w | (lit & ~7u);
}

// A light that came or went between the two pictures (a shot) lies over everything around it. What only one of them shows needs its share too:
// without it each edge stands out in the light as a crack. How much brighter n-1 is than n around such a texel, where the picture that shows it
// has the same colour: the edge of a gun is in the colour of the light behind it.
// Gives the bits for it, 0: none. (t: a texel, mark: its own)
uint Flash(int2 t, uint mark)
{
    const uint shown = mark & (kInCur | kInPrev);
    if ((shown != kInCur && shown != kInPrev) || (mark >> kLight & kLit)) return 0;  // (the latter has its light: see Lit)
    const bool cur = shown == kInCur;
    const float4 q = t7.Load(int3(t, 0));
    const float inner = min(Inner(t + q.xy), Inner(t + q.zw));  // (not where the other picture ends: its corners are darker)
    if (inner < 0.01) return 0;
    const float3 colour = cur ? Image(t + q.xy) : ImageP(t + q.zw);
    float3 more = 0, less = 0;
    float ups = 0, downs = 0, n = 0;
    [loop] for (int k = 0; k < 24 && n < 8 && (n != 3 || ups + downs > 0); k++) {
        const int3 c = int3(clamp(t + kDir[k & 7] * (k < 8 ? 3 : k < 16 ? 6 : 12), 0, int2(ext) - 1), 0);
        [branch] if ((markRW[c.xy] & (kInCur | kInPrev | kDirty)) != (kInCur | kInPrev)) continue;
        const float4 o = t7.Load(c);
        const float3 then = ImageP(c.xy + o.zw), now = Image(c.xy + o.xy);
        if (any(abs((cur ? now : then) - colour) > 0.12)) continue;
        const float g = dot(then - now, 1 / 3.0), w = saturate((abs(g) - 0.08) / 0.06);
        if (g > 0) more += w * (then - now), ups += w;
        else less += w * (then - now), downs += w;
        n++;
    }
    const float most = max(ups, downs);
    if (n < 3 || most <= 0) return 0;
    // (most of them must say so: else it is no light)
    const float3 light = (ups > downs ? more : less) / most * saturate((most / n - 0.7) * 5) * inner * (cur ? kThen : -kNow);
    return PackL(light);
}
[numthreads(8, 8, 1)]
void ilight(uint3 id : SV_DispatchThreadID)
{
    splatRW[id.xy] = 0;
    if (any(id.xy >= uint2(ext))) return;
    const uint mark = markRW[id.xy], light = Flash(id.xy, mark);
    if (light) markRW[id.xy] = mark | light;
}
// The same, and kEven: one look here in place of eight reads for every pixel of the picture and of its detail (iwarpq, idetailq).
#define BESIDE 9  // eight, and one after them
groupshared float4 gPlaced[BESIDE * BESIDE];
groupshared uint gShown[BESIDE * BESIDE];
[numthreads(8, 8, 1)]
void ilightq(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 at : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    for (uint n = index; n < BESIDE * BESIDE; n += 64) {
        const int3 c = int3(min(int2(group.xy * 8 + uint2(n % BESIDE, n / BESIDE)), int2(ext) - 1), 0);
        gPlaced[n] = t7.Load(c);
        gShown[n] = markRW[c.xy];  // (another group may have added its own bits by now, but these three stay)
    }
    GroupMemoryBarrierWithGroupSync();
    splatRW[id.xy] = 0;
    if (any(id.xy >= uint2(ext))) return;
    const uint i = at.y * BESIDE + at.x, mark = gShown[i];
    const float4 a = gPlaced[i], b = gPlaced[i + 1], c = gPlaced[i + BESIDE], d = gPlaced[i + BESIDE + 1];
    uint more = 0;
    [branch] if ((mark & gShown[i + 1] & gShown[i + BESIDE] & gShown[i + BESIDE + 1] & (kInCur | kInPrev)) == (kInCur | kInPrev)) {
        const float4 e = max(max(abs(b - a), abs(c - a)), max(abs(b - d), abs(c - d)));
        if (all(e <= kPlain)) more = kEven;
    } else more = Flash(id.xy, mark);
    if (more) markRW[id.xy] = mark | more;
}

// A picture between its pixels, in five samples; where its texels are taken whole (nothing moves but the head), in one. The weights are a cubic's of -0.75:
// at Catmull-Rom's -0.5 thin leaves kept 88 of 100 half way between pixels, now 96.
static const float kSharp = -0.75;
float3 Fine(Texture2D<float4> t, float2 p)
{
    const float2 at = clamp((p + 0.5) / ext * size, 0.5, size - 0.5), whole = floor(at) + 0.5, k = float2(0.5, 1) / size, o = float2(eye * size.x, 0);
    [branch] if (all(abs(at - whole) < 0.05)) return t.SampleLevel(lin, (whole + o) * k, 0).rgb;
    const float2 c = floor(at - 0.5) + 0.5, r = at - c, w0 = kSharp * r * (1 - r) * (1 - r), w3 = kSharp * r * r * (1 - r), m = 1 - w0 - w3;
    const float2 a = (max(c - 1, 0.5) + o) * k, b = (c + r * (r * (2 * kSharp + 3 - (kSharp + 2) * r) - kSharp) / m + o) * k, d = (min(c + 2, size - 0.5) + o) * k;
    const float4 w = float4(w0.x * m.y, w3.x * m.y, w0.y * m.x, w3.y * m.x);
    const float3 mid = t.SampleLevel(lin, b, 0).rgb, left = t.SampleLevel(lin, float2(a.x, b.y), 0).rgb - mid, right = t.SampleLevel(lin, float2(d.x, b.y), 0).rgb - mid;
    const float3 up = t.SampleLevel(lin, float2(b.x, a.y), 0).rgb - mid, down = t.SampleLevel(lin, float2(b.x, d.y), 0).rgb - mid;
    // It goes past what it read only where both sides fall away: a leaf's top may lie between the pixels. Beside an edge only one side differs, and
    // there it would ring, on the even ground beside the edge too.
    const float3 low = min(0, min(min(left, right), min(up, down))) - 0.25 * (max(0, min(left, right)) + max(0, min(up, down)));
    const float3 high = max(0, max(max(left, right), max(up, down))) - 0.25 * (min(0, max(left, right)) + min(0, max(up, down)));
    return saturate(mid + clamp((w.x * left + w.y * right + w.z * up + w.w * down) / (m.x * m.y + dot(w, 1)), low, high));
}

// His shadow goes over ground that stands: at the ground's own place one picture shows it dark and the other light, and mixed they are two half
// edges in every made picture (SEEN 24 December), with a clean one in every third. There one of the two counts, and which is told by what lies
// around in both: a smooth measure of how light it is there goes from pair to pair, and is half way where the edge is by now. `is` and `was`: the
// two at that place, which must both be found around it, sharply apart. Leaves in the wind change both ways around there, a light everywhere, and a
// soft shade or the dark corners of the picture have all that is between the two: they mix as before. Gives n-1's share.
static const float kReach = 48;  // pixels: a faster edge is mixed again
static const float2 kAround[16] = {{.18, .00}, {-.23, .21}, {.03, -.39}, {.28, .37}, {-.52, -.09}, {.49, -.31}, {-.17, .62}, {-.32, -.61},
                                  {.68, .25}, {-.71, .29}, {.34, -.73}, {.25, .81}, {-.76, -.44}, {.90, -.20}, {-.55, .78}, {-.13, -.98}};
float OneEdge(Texture2D<float4> t, Texture2D<float4> tp, float2 now, float2 before, float3 is, float3 was, float then)
{
    const float3 change = (was - is) / dot(was - is, was - is);
    float n = 1, light = then, up = 0.75, down = 0, between = 0;  // (the place itself)
    float2 kept = 0;  // how many show the one, and the other, in both
    [loop] for (int k = 0; k < 16; k++) {
        if (k == 7 && (down > 0.5 * up || !any(kept))) return then;  // (leaves and a light everywhere: most of them end here)
        const float2 o = kAround[k] * kReach * ext / size;
        const float a = dot(t.SampleLevel(lin, Half(now + o), 0).rgb - is, change), b = dot(tp.SampleLevel(lin, Half(before + o), 0).rgb - is, change);
        if (min(a, b) < -0.4 || max(a, b) > 1.4) continue;  // (neither: something else lies there)
        n++, light += lerp(a, b, then), up += max(b - a - 0.25, 0), down += max(a - b - 0.25, 0);
        kept += float2(max(a, b) < 0.35, min(a, b) > 0.65), between += any(abs(float2(a, b) - 0.5) < 0.3);
    }
    // (a twig or a thin shadow has little of the one around it, and most would win over it: it would beat in width from pair to pair)
    const float less = min(kept.x, kept.y), all_ = kept.x + kept.y;
    const float edge = min(1, less) * saturate(all_ / 4 - 1) * saturate(8 * less / max(all_, 1) - 1) * saturate(2 - 11 * between / n);
    const float inside = saturate(2 * min(then / kThen, (1 - then) / max(kNow, 1e-3)) - 1);  // (not where one of the pictures ends: see Inner)
    const float one = saturate((up - down) / (up + down) * 2.5 - 1) * saturate(4 - 4 * up / (0.75 * n)) * saturate(n / 4 - 0.75) * edge * inside * (f < 1);
    return lerp(then, saturate((light / n - 0.5) * 16 + 0.5), one);
}

static const float kSame = 0.04;  // (of the picture's own steps, over about four pixels: twice that is another thing, or its edge)

/*
MIT License

Copyright (c) 2026 nick10180

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/
