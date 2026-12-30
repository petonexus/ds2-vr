// How n-1's texels go on to n (iflow), once for a pair. From FS25VR too, whose licence is at the end of frame_warp.hlsl.
#include "frame_warp.hlsl"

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

static const int kFlowStep[9] = {1,3,5,8,13,22,38,66,114};  // (as far as a fast hand's motion, for what left the picture)

// n-1's texel s that would land (v: its motion on to n) beside its surface in n has turned out of sight there: how much further
// the edge is that it went behind (0: it lands on something, or no edge is near). The edge taken as straight between where
// the axes through that place meet it.
float2 ToEdge(int2 s, float iz, float2 v)
{
    const float2 e = FromPrev(s, iz) + v;
    const float least = iz * (1 - AlikeZ(v));
    const int2 at = int2(round(e));
    if (any(e < 0) || any(e > ext - 1) || Cur(at).z >= least) return 0;
    float2 g = 0;
    [loop] for (int k = 1; k <= 16 && any(g == 0); k++) {
        if (g.x == 0) g.x = (Cur(at + int2(k, 0)).z >= least ? 1 : Cur(at - int2(k, 0)).z >= least ? -1 : 0) / (k - 0.5);
        if (g.y == 0) g.y = (Cur(at + int2(0, k)).z >= least ? 1 : Cur(at - int2(0, k)).z >= least ? -1 : 0) / (k - 0.5);
    }
    return any(g != 0) ? g / dot(g, g) : 0;
}

// The flag of n-1's texel s, beside a nearer one, by the motion on to n: the edge of a hand that stood still until n-1 must not
// stay behind either. a: the texel in the frame before; change: from there to what it does now. 1: rim; 0.75: of a part of the same
// thing (a fold, a sleeve over its glove): its colour is no use, but it is there.
float RimP(int2 s, float4 a, float2 change)
{
    float iz = a.z;
    const float2 to = FromPrev(s, iz) + a.xy + change;
    const bool inside = all(to >= 0) && all(to <= ext - 1);
    float rim = a.w > 0 ? 0.5 : 0;
    [loop] for (uint k = 0; k < 9; k++) {
        const int2 c = clamp(s + int2(k % 3, k / 3) - 1, 0, int2(ext) - 1);
        const float4 b = PrevRaw(c);
        [branch] if (b.z <= a.z * 1.002) continue;
        const uint m = markRW[c];
        float4 d = 0;
        if (!m || !Change(c, m, b, d)) {
            if (inside) rim = max(rim, b.z > a.z * (1 + kAlike) ? 1 : 0.75);  // (it is hidden in n, or turned away: it moved)
            d.xy = change;
        }
        const float2 dm = b.xy + d.xy - a.xy - change;
        const float q = dot(dm, dm);
        if (q <= 0.75 * 0.75 || (q < 2 * 2 && b.z <= a.z * 1.03)) continue;
        if (b.z <= a.z * (1 + kAlike)) {
            const int2 c2 = clamp(2 * c - s, 0, int2(ext) - 1);
            const float4 b2 = PrevRaw(c2);
            const uint m2 = markRW[c2];
            float4 d2 = 0;
            if (!m2 || !Change(c2, m2, b2, d2)) d2.xy = d.xy;
            if (dot(b2.xy + d2.xy - b.xy - d.xy, dm) > kShear * q) continue;
        }
        rim = max(rim, b.z > a.z * (1 + kAlike) ? 1 : 0.75);
    }
    return rim;
}

// The motion n-1 -> n of n-1's texel s by the way of the hand that it is on: n does not show it, but shows more of the same hand around it, by which the
// way is set right. Each by itself from its own neighbours, the points that turn out of sight landed here and there: a dotted edge between
// the fingers (SEEN 25 December). False: it is on none, or n has the hand another way.
bool WentBy(int2 s, float iz, out float2 v)
{
    v = 0;
    float z = iz;
    const float2 from = FromPrev(s, z);
    const float3 at = PointAt(from, z);
    const int hand = HandAt(at, 0);
    [branch] if (hand < 0) return false;
    float3 sum = 0;
    int others = 0;
    [loop] for (int k = 0; k < 8; k++) {
        [loop] for (int i = 0; i < 6; i++) {
            const int2 c = s + kDir[k] * kFlowStep[i];
            if (any(c < 0) || any(c >= int2(ext))) break;
            const uint m = markRW[c];
            const float4 b = PrevRaw(c);
            float4 d;
            [branch] if (!m || abs(b.z - iz) > 0.12 * iz || !Change(c, m, b, d)) continue;
            float zc = b.z;
            const float2 there = FromPrev(c, zc), goes = b.xy + d.xy, off = there + goes - SeenAt(WithHand(hand, PointAt(there, zc), 0, 1));
            if (OfHand(off, goes)) sum += float3(off, 1) / kFlowStep[i];
            else others++;
            break;
        }
    }
    if (sum.z == 0 || others > 4) return false;
    v = SeenAt(WithHand(hand, at, 0, 1)) + sum.xy / sum.z - from;
    return true;
}

// The motion n-1 -> n of n-1's texels: that of the frame before, corrected by what n says about the texel, or, if n
// does not show it, about the same surface around it.
[numthreads(8, 8, 1)]
void iflow(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint gi : SV_GroupIndex)
{
    const int2 s = id.xy;
    const bool in_ = all(s < int2(ext));
    const float4 a = PrevRaw(s);
    float4 sum = 0;
    const uint own = in_ ? markRW[s] : 0;
    bool far = in_;
    [branch] if (own) {
        far = !Change(s, own, a, sum);
        if (far) sum = 0;
    }
    gS[gi] = float4(a.xyz, far);
    Lead(gi);
    [loop] for (uint it = gi; it < min(gRoots, kRoots) * 8; it += 64) {
        const uint root = gRoot[it >> 3];
        const int2 r = int2(gid.xy) * 8 + int2(root & 7, root >> 3);
        float4 p = 0;  // the weighted sums of: the root's motion, as each sample has it (and Way)
        float2 e = 0;      // the weights, and the shares below
        [loop] for (int i = 0, found = 0; i < 9 && found < 1; i++) {
            const int2 o = kDir[it & 7] * kFlowStep[i], c = r + o;
            if (any(c < 0) || any(c >= int2(ext))) break;
            const uint m = markRW[c];
            [branch] if (!m) continue;
            const float4 b = PrevRaw(c);
            [branch] if (!Goes(gS[root], b, kFlowStep[i])) continue;
            float4 d;
            [branch] if (!Change(c, m, b, d)) continue;
            // (what moves twice as fast as before does so everywhere: how it differs from place to place grows by the same share)
            d.xy += b.xy;
            const float share = clamp(dot(d.xy, b.xy) / max(dot(b.xy, b.xy), 1), 0, 2), w = 1.0 / (kFlowStep[i] * kFlowStep[i]);
            d.xy += share * (gS[root].xy - b.xy);
            p += w * d;
            e += w * float2(1, share);
            found++;
        }
        gP[it] = p;
        gE[it] = e;
    }
    GroupMemoryBarrierWithGroupSync();
    if (!in_) return;
    const uint slot = Slot(gi);
    float2 w = 0;
    [branch] if (slot < kRoots) {
        [loop] for (uint l = slot * 8; l < slot * 8 + 8; l++) sum += gP[l], w += gE[l];
        if (w.x > 0) {
            sum /= w.x;
            sum.xy += w.y / w.x * (a.xy - gS[gRoot[slot]].xy) - a.xy;
        }
    }
    float2 with = 0;
    bool byHand = false;
    [branch] if (far) byHand = WentBy(s, a.z, with);
    if (byHand) sum.xy = with - a.xy;
    else [branch] if (far) sum.xy += ToEdge(s, a.z, a.xy + sum.xy);
    turnRW[s] = (turnRW[s] & 0xffff) | PackW(sum.zw) << 16;
    const float raw = t4.Load(int3(s, 0)).w, flag = FlagOf(raw);
    float w1 = a.w;
    [branch] if (flag < 0 || flag >= 0.75) w1 = RimP(s, a, sum.xy);
    // (whether it stands, as n says of the same thing: with an answer of its own to each it was drawn twice)
    flowRW[s] = float4(a.xy + sum.xy, a.z, PackF(w1, StandsOf(own && !far ? t1.Load(int3(s + OffI(own), 0)).w : raw)));
}
