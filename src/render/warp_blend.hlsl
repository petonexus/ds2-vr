// The picture between two pairs itself: what the plan (frame_warp.hlsl) says of each pixel, as a pixel shader and for a compute queue.
#include "frame_warp.hlsl"

// Both pictures at one place, `then` of the older one. Where they show the same thing, what is fine comes from n alone: made pictures stand
// where n does, so its texels are taken whole, while the older one's lie between pixels. Mixing the two took an eighth of the detail of
// leaves out of every made picture, to come back with the next real one. The light goes over from pair to pair all the same.
float3 Coarse(Texture2D<float4> t, float2 p, bool fine)
{
    const float2 o = ext / size;
    float3 sum = t.SampleLevel(lin, Half(p + float2(1.25, 0.5) * o), 0).rgb + t.SampleLevel(lin, Half(p - float2(1.25, 0.5) * o), 0).rgb;
    [branch] if (!fine) return sum / 2;  // (enough for what is faint)
    sum += t.SampleLevel(lin, Half(p + float2(0.5, -1.25) * o), 0).rgb + t.SampleLevel(lin, Half(p - float2(0.5, -1.25) * o), 0).rgb;
    return sum / 4;
}
float3 Mixed(float2 now, float2 before, float then, bool fine)
{
    const float3 about = Coarse(t0, now, fine), is = Fine(t0, now), goes = Coarse(t3, before, fine) - about, d = abs(goes);
    const float other = saturate(max(d.r, max(d.g, d.b)) / kSame - 1);
    float3 was = is + goes;
    [branch] if (other > 0) {
        was = lerp(was, Fine(t3, before), other);
        then = lerp(then, OneEdge(t0, t3, now, before, about, about + goes, then), other);
    }
    return saturate(lerp(is, was, then));
}
// The same where surfaces meet and up to four of them share a pixel. One sample of each picture is enough for the light there, and comes
// closer to true pictures of leaves than eight.
float3 MixedEdge(float2 now, float2 before, float then) { return saturate(Fine(t0, now) + then * (ImageP(before) - Image(now))); }

// What the four texels of the plan around a pixel of the picture say.
struct Seen { float2 x; float4 q[4]; uint m[4]; float wt[4]; bool plain; float4 p; };
// `told`: ilightq has said where the four are one surface. There the card reads between them itself, in one.
Seen At(float2 pos, uniform bool told)
{
    const float2 uv = (pos - float2(eye * size.x, 0)) / size;
    const float2 x = uv * ext - 0.5;
    const int2 n = int2(ext), b = floor(x);
    const float2 w = x - b;
    float4 q[4];
    uint m[4];
    float wt[4];
    uint all_ = kInCur | kInPrev;
    Seen s;
    [branch] if (told && (t8.Load(int3(clamp(b, 0, n - 1), 0)) & kEven)) {
        s.x = x, s.plain = true, s.p = t7.SampleLevel(lin, uv, 0);
        [unroll] for (int j = 0; j < 4; j++) s.q[j] = s.p, s.m[j] = kInCur | kInPrev, s.wt[j] = 0.25;
        return s;
    }
    [unroll] for (int k = 0; k < 4; k++) {
        const int3 t = int3(clamp(b + int2(k & 1, k >> 1), 0, n - 1), 0);
        q[k] = t7.Load(t);
        m[k] = t8.Load(t);
        wt[k] = ((k & 1) ? w.x : 1 - w.x) * ((k >> 1) ? w.y : 1 - w.y);
        all_ &= m[k];
    }
    const float4 e = max(max(abs(q[1] - q[0]), abs(q[2] - q[0])), max(abs(q[1] - q[3]), abs(q[2] - q[3])));
    const bool plain = all_ == (kInCur | kInPrev) && all(e <= kPlain);  // (one surface, in both images)
    s.x = x, s.q = q, s.m = m, s.wt = wt, s.plain = plain;
    s.p = plain ? wt[0] * q[0] + wt[1] * q[1] + wt[2] * q[2] + wt[3] * q[3] : q[0];
    return s;
}
// `d`: how much the newest picture differs from one pixel to the next here.
float4 Made(Seen s, float3 d)
{
    const float2 x = s.x;
    const float4 q[4] = s.q, p = s.p;
    const uint m[4] = s.m;
    const float wt[4] = s.wt;
    const bool plain = s.plain, fine = max(d.r, max(d.g, d.b)) > 0.02;  // (the four samples more only where they show)
    float3 col;
    [branch] if (plain) {
        const float now = kNow * Inner(x + p.xy), then = kThen * Inner(x + p.zw);
        col = Mixed(x + p.xy, x + p.zw, then / (now + then), fine);
    } else {
        float4 sum = 0;
        [unroll] for (int j = 0; j < 4; j++) {
            const float w1 = (m[j] & kInCur) ? kNow * Inner(x + q[j].xy) : 0, w0 = (m[j] & kInPrev) ? kThen * Inner(x + q[j].zw) : 0;
            const float share = w0 + w1 > 0 ? wt[j] * ((m[j] & kDirty) ? 0.05 : 1) : 0;
            const uint light = m[j] >> kLight & kLit;
            const float3 more = light ? (int3(light >> 18, light >> 9 & 511, light & 511) - 256) / 255.0 : 0;
            float3 shows = 0;
            [branch] if (w0 > 0 && w1 > 0) shows = MixedEdge(x + q[j].xy, x + q[j].zw, w0 / (w0 + w1));
            else if (w1 > 0) shows = Fine(t0, x + q[j].xy);
            else if (w0 > 0) shows = Fine(t3, x + q[j].zw);
            sum += share * float4(saturate(shows + more), 1);
        }
        col = sum.w > 1e-3 ? sum.rgb / sum.w : Image(x);
    }
    return float4(col, 1);
}
float4 iwarp(V i) : SV_Target
{
    const Seen s = At(i.pos.xy, false);
    return Made(s, fwidth(Image(s.x + s.p.xy)));
}
float4 iwarpq(V i) : SV_Target
{
    const Seen s = At(i.pos.xy, true);
    return Made(s, fwidth(Image(s.x + s.p.xy)));
}
// The same on a compute queue, beside the game's drawing.
RWTexture2D<unorm float4> madeRW : register(u7);
groupshared float3 gImage[64];
[numthreads(8, 8, 1)]
void iwarpcs(uint3 id : SV_DispatchThreadID, uint gi : SV_GroupIndex)
{
    const uint2 at = id.xy + uint2(eye * size.x, 0);
    const Seen s = At(at + 0.5, false);
    gImage[gi] = Image(s.x + s.p.xy);
    GroupMemoryBarrierWithGroupSync();
    const uint first = gi & ~9u;  // of the four pixels that fwidth compares
    const float3 d = abs(gImage[first + 1] - gImage[first]) + abs(gImage[first + 8] - gImage[first]);
    if (all(id.xy < uint2(size))) madeRW[at] = Made(s, d);
}
