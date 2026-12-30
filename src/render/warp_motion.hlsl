// The first pass of frame_warp.hlsl, once for each eye of a pair: its field, from the motion and the depth that the game wrote. From FS25VR
// too, whose licence is at the end of that file. f is 1 where both pictures are at hand (t2, t3), else 0.
#include "warp_views.hlsl"

Texture2D<float4> t2 : register(t2);  // n's picture
Texture2D<float4> t3 : register(t3);  // n-1's
// Which of the game's texels field texel t takes: the field may have fewer (FrameWarp::kMostField).
int2 From(int2 t) { return int2(floor((t + 0.5) * drawn / ext)); }
// Neighbours outside this eye must read as zero, even at the seam or in a larger reused texture.
// Test the eye-local coordinates as unsigned so negative offsets are outside too.
int3 Of(int2 t)
{
    const int2 s = From(t), at = int2(s.x + eye * drawn.x, s.y);
    return int3(any(uint2(s) >= uint2(drawn)) ? -1 : at, 0);
}
// Only for a coordinate already checked or clamped to this eye. The field is no larger than the
// drawn view, so its first and last texel centres both map inside. Neighbour searches still use Of.
int3 Inside(int2 t)
{
    const int2 s = From(t);
    return int3(s.x + eye * drawn.x, s.y, 0);
}
float InsideDepth(int2 t) { return t1.Load(Inside(t)).r; }
float Depth(int2 t) { return t1.Load(Of(t)).r; }
float2 Vector(int2 t) { return t0.Load(Of(t)).xy * mvScale; }
// Where texel t, as deep as z, was if only the camera moved (still), and how far its vector is from that (off, texels). False: nobody saw it.
bool Still(int2 t, float z, float2 motion, out float2 still, out float2 off)
{
    const float4 p = float4(From(t) + 0.5, 1, z);
    const float3 was = float3(dot(cam[0], p), dot(cam[1], p), dot(cam[2], p));
    still = (was.xy / max(was.z, 0.25) - p.xy) / drawn;
    off = abs(motion - still) * ext;
    return was.z > 0.25;
}
// Whether n-1 shows what n has at texel t where its own vector leads, and not where the camera's does.
static const float kClearer = 0.03;  // (in the picture's own steps: less is hardly seen, and decides nothing)
float Unlike(float3 is, float2 p) { const float3 d = abs(t3.SampleLevel(lin, Half(p), 0).rgb - is); return max(d.r, max(d.g, d.b)); }
bool GoesItsWay(int2 t, float2 own, float2 still)
{
    const float2 p = t + own * ext;
    if (!all(p >= 0 && p <= ext - 1)) return false;
    const float3 is = t2.SampleLevel(lin, Half(t), 0).rgb;
    return Unlike(is, p) + kClearer < Unlike(is, t + still * ext);
}
// Now and then the game gives plants a vector to anywhere, for one frame: those that come into the view and whole fields of grass. Each
// texel of them goes another way, while of a thing that really moves at least five of eight texels around go along (MEASURED: 99% of both).
// The streak of a drop before the ground has two or more, and the pictures tell whether it is one.
bool Strays(int2 t, float2 own, float2 still, float2 off)
{
    const float near = 1 + 0.1 * length(off);
    int along = 0;
    [unroll] for (int k = 0; k < 8; k++) along += length((Vector(t + kDir[k]) - own) * ext) < near;
    // Only two to four matching neighbours need the tie broken by both pictures.
    bool stray = true;
    [branch] if (along < 2 || along >= 5 || !(f > 0)) stray = along < 5;
    else stray = !GoesItsWay(t, own, still);
    return stray;
}
// The game can leave the vectors of a move on a large thing that stands, all of them alike (SEEN 24 December: the underside of a round
// building, shown a second time an eighth smaller, with a torn edge, in the made pictures only). What the pictures show on that thing around t
// says whether it stood. Had it moved, n-1 would show s where its vector leads, and at the place of s what is now `lead` further on:
// more of the thing, or what is beside it. So an outline tells too, where the thing itself is of one colour.
static float2 centre = 1e6;  // the vector of the texel in question, once that is known to be a thing that stood
bool Stood(int2 t, float2 own)
{
    int stood = 0, went = 0, direct = 0, wide = 0;
    [loop] for (int k = 0; k < 17; k++) {
        // Each remaining sample can add at most two votes for standing. A tie still means motion.
        if (stood + direct + 2 * (17 - k) <= 3 * went) return false;
        const int far = k < 8 ? 6 : 24;
        const int2 s = k == 16 ? t : t + far * kDir[k & 7];
        if (any(s < 0) || any(s >= int2(ext))) continue;
        const float2 v = t0.Load(Inside(s)).xy * mvScale;
        float2 still, off;
        if (length((v - own) * ext) > 2 + 0.2 * far || !Still(s, InsideDepth(s), v, still, off) || all(off < 4)) continue;  // something else
        const float2 at = s + v * ext, place = s + still * ext, lead = s - (v - still) * ext;
        if (any(place < 0) || any(place > ext - 1)) continue;
        wide += k >= 8 && k < 16;
        const float3 is = t2.SampleLevel(lin, Half(s), 0).rgb;
        const float here = Unlike(is, place);
        if (all(at >= 0 && at <= ext - 1)) { const float there = Unlike(is, at); direct += here + kClearer < there; went += there + kClearer < here; }
        if (all(lead >= 0 && lead <= ext - 1)) {
            const float came = Unlike(t2.SampleLevel(lin, Half(lead), 0).rgb, place);
            stood += here + kClearer < came; went += came + kClearer < here;
        }
    }
    // Somebody all of one colour who comes from ground like him to a light one shows at `lead` what a thing that stood would: only a large one
    // is believed by that alone.
    return stood + direct >= 3 && stood + direct > 3 * went && (direct || wide >= 3);
}
// The motion (uv per game frame, current -> previous) of the vector texel t, as the engine wrote it. But a drop or a flake has no depth
// and leaves its vector on what is behind it, and those of the moon and of a beam of light are wrong, each in its own way: the sky, and
// what is far, move as the camera did, even where a leftover in the sky is within a texel of that. Before the sky a drop goes its own
// way. It is small or thin: of eight texels around it, three away, six move as the camera did. So is a beam, but the pictures tell them apart.
// 'beside': the motion found for the texel in question, when t is only a neighbour: one that goes along needs no closer look.
float2 Raw(int2 t, float z, float2 beside, out bool ok)
{
    float2 m = t0.Load(Inside(t)).xy * mvScale;
    [branch] if (z * invZ1 < 1 / 400.0 && any(cam[2] != 0)) {  // (nothing beyond 400 m goes two texels a frame by itself)
        float2 still, off, o;
        if (!Still(t, z, m, still, off)) m = 1;  // (nobody knows)
        else [branch] if (z == 0 || !all(off < 2)) {
            int calm = 0;
            // Six votes decide it. Three misses leave too few votes even if every other neighbour agrees.
            [branch] if (z == 0 && !all(off < 1)) {
                [loop] for (int k = 0; k < 8 && calm < 6 && k - calm < 3; k++) {
                    const int2 s = t + 3 * kDir[k];
                    calm += Depth(s) == 0 && Still(s, 0, Vector(s), o, off) && all(off < 1);
                }
            }
            [branch] if (calm < 6) m = still;
            else [branch] if (f > 0 && !GoesItsWay(t, m, still)) m = still;
        }
    }
    else [branch] if (z * invZ1 < 1 / 1.5 && any(cam[2] != 0) && any(abs(m - beside) * ext > 3)) {  // (nearer: his own hands, load and vehicle)
        float2 still, off;
        [branch] if (Still(t, z, m, still, off) && !all(off < 4)) {
            [branch] if (all(abs(m - centre) * ext < 3) || Strays(t, m, still, off)) m = still;
            else [branch] if (f > 0 && Stood(t, m)) { if (beside.x == 1e6) centre = m; m = still; }
        }
    }
    ok = all(isfinite(m)) && all(abs(m) <= 0.5);  // (absurd: a cut, a broken frame)
    return m;
}

// Whether what is at p and went by v (texels) stands in the world, though his body is near: a wall or grass beside his arm. All that stands goes past as the
// camera went (still), which has his walk in it too. His body goes by the head's own way alone, and by less of that towards his chest. Where the two are
// all but the same, it counts as his body: the mistake is as small.
float Stands(float2 p, float iz, float2 v, float2 still)
{
    const float2 goes = Passes(p, iz, came - OnBody(p, iz) * body[3].xyz);
    const float apart = length(goes - still), most = clamp(0.6 * apart, 0.3, clamp(0.15 * apart, 0.75, 3));  // (grass sways)
    return (1 - smoothstep(most / 3, most, length(v - still))) * saturate(apart / 0.3 - 1);
}

// Field pass: forward motion per game frame relative to the head (uv) of each texel and its 1/distance (z: larger = nearer). Not dilated:
// a splat moves exactly the texels of a part. w: a rim texel, beside (3x3) a nearer one that moves differently: the image's antialiased
// edge of that part reaches into it, so its colour must not stay behind when the part moves away; stored as that part's speed away from
// it (texels per game frame, >= 0.75). w: 0.5 for an edge texel, beside one far behind it (its own antialiased edge): not to fill holes
// from. One less (below 0): it is beside a nearer one that moves alike, which n may say otherwise (see RimP). With it goes Stands (see PackF).
float4 field(V i) : SV_Target
{
    const float2 uv = i.pos.xy / ext;
    const int2 hi = int2(ext) - 1, t = clamp(int2(i.pos.xy), 0, hi);
    const float z = InsideDepth(t), iz = max(z * invZ1, 0);  // larger: nearer
    bool mok;
    float2 m = Raw(t, z, 1e6, mok);
    if (!mok) m = 0;
    bool hok;
    const float2 hf = HeadFlow(uv, iz, hok);
    const float2 mr = mok || !hok ? m : hf;  // (for the rims: a texel without a vector stays put, v = 0)
    float rim = 0, edge = 0;
    bool beside = false;
    // Same order as the 3x3 window, without its centre or division inside the loop.
    static const int2 rimDirs[8] = {{-1,-1}, {0,-1}, {1,-1}, {-1,0}, {1,0}, {-1,1}, {0,1}, {1,1}};
    [loop] for (uint k = 0; k < 8; k++) {
        const int2 o = rimDirs[k];
        const float2 ouv = uv + o / ext;
        const int2 at = clamp(t + o, 0, hi);
        const float depth = InsideDepth(at), oz = depth * invZ1;
        if (oz < iz * 0.9) edge = 0.5;
        if (oz <= iz * 1.002) continue;
        if (oz > iz * 1.03) beside = true;
        bool ook, hok2;
        // (relative to the head, as the warp moves them and the replay takes them: the part's speed away from this texel)
        const float2 ho = HeadFlow(ouv, oz, hok2);
        float2 dm = Raw(at, depth, mr, ook) - mr;
        if (hok && hok2) dm -= ho - hf;
        dm *= ext;
        // (not one surface's own gradient: a rotating part's rows differ a little each; a part in front is further off or moves away faster)
        const float q = dot(dm, dm);
        if (!ook || q <= 0.75 * 0.75 || (q < 2 * 2 && oz <= iz * 1.03)) continue;
        // (nor where the surface turns out of sight, however fast: there the texel beyond goes on changing)
        if (oz <= iz * (1 + kAlike)) {
            const int2 next = clamp(t + 2 * o, 0, hi);
            const float deeper = InsideDepth(next);
            const float2 on = (Raw(next, deeper, mr, ook) - mr - (HeadFlow(uv + 2 * o / ext, deeper * invZ1, hok2) - hf)) * ext;
            if (ook && hok2 && dot(on - dm, dm) > kShear * q) continue;
        }
        rim = max(rim, sqrt(q));
    }
    rim = max(rim, edge);
    if (beside && rim < 0.75) rim -= 1;
    if (!mok) return float4(0, 0, iz, PackF(rim, 0));
    float2 v = hf - m;  // previous -> current, minus what the head did
    if (!hok || any(!isfinite(v))) return float4(0, 0, iz, PackF(rim, 0));
    float stands = 0;
    float2 still, off;
    [branch] if (iz > 1 / 1.6 && any(up) && Still(t, z, Vector(t), still, off)) stands = Stands(t, iz, v * ext, (hf - still) * ext);
    float l = length(v);
    if (l > maxShift) v *= maxShift / l;
    return float4(v, iz, PackF(rim, stands));
}
// The same on a compute queue.
RWTexture2D<float4> fieldRW : register(u7);
[numthreads(8, 8, 1)]
void fieldcs(uint3 id : SV_DispatchThreadID)
{
    V i;
    i.pos = float4(id.xy + 0.5, 0, 1);
    if (all(id.xy < uint2(ext))) fieldRW[id.xy] = field(i);
}
