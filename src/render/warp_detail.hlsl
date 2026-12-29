// What a second DLSS of the middle of an eye adds (dense_eyes.hlsl), taken along between two pairs exactly as iwarp takes the pictures.
// t0: the newest pair's, t3: the one before. t5 and t4: the two pictures.
// cam[0]: the middle in the eye's picture, as shares: left, top, width, height. cam[1].xy: its size in pixels. cam[2]: as cam[0], of t3.
#include "frame_warp.hlsl"

// `told`: where it stands on whole pixels, as all does that nothing moves but the head, four of the five reads count for nothing.
float Detail(Texture2D<float4> t, float2 p, float4 place, uniform bool told)
{
    const float2 whole = cam[1].xy, in_ = ((p + 0.5) / ext - place.xy) / place.zw;
    [branch] if (any(in_ <= 0) || any(in_ >= 1)) return 0;
    const float2 at = in_ * whole, c = floor(at - 0.5) + 0.5, r = at - c;
    [branch] if (told && all(abs(frac(at) - 0.5) < 0.02)) return t.Load(int3(at, 0)).r;
    const float2 w0 = r * (r * (1 - 0.5 * r) - 0.5), w3 = r * r * (0.5 * r - 0.5), m = 1 - w0 - w3;
    const float2 a = max(c - 1, 0.5) / whole, b = (c + r * (0.5 + r * (2 - 1.5 * r)) / m) / whole, d = min(c + 2, whole - 0.5) / whole;
    const float4 w = float4(w0.x * m.y, w3.x * m.y, w0.y * m.x, w3.y * m.x);
    return (m.x * m.y * t.SampleLevel(lin, b, 0).r + w.x * t.SampleLevel(lin, float2(a.x, b.y), 0).r + w.y * t.SampleLevel(lin, float2(d.x, b.y), 0).r +
            w.z * t.SampleLevel(lin, float2(b.x, a.y), 0).r + w.w * t.SampleLevel(lin, float2(b.x, d.y), 0).r) / (m.x * m.y + dot(w, 1));
}
// Where the four texels of the plan around x are one surface that both images show: p is what they say together.
float Even(float2 x, float4 p, uniform bool told)
{
    const float now = kNow * Inner(x + p.xy), then = kThen * Inner(x + p.zw);
    float share = then / (now + then);
    // At the newest pair's own time the one before counts for a thousandth, less than a step of the detail.
    [branch] if (told && f >= 1 && share < 0.004) return Detail(t0, x + p.xy, cam[0], told);
    const float3 is = t5.SampleLevel(lin, Half(x + p.xy), 0).rgb, was = t4.SampleLevel(lin, Half(x + p.zw), 0).rgb, d = abs(was - is);
    const float other = saturate(max(d.r, max(d.g, d.b)) / kSame - 1);
    [branch] if (other > 0) share = lerp(share, OneEdge(t5, t4, x + p.xy, x + p.zw, is, was, share), other);  // (as the picture has it)
    return lerp(Detail(t0, x + p.xy, cam[0], told), Detail(t3, x + p.zw, cam[2], told), share);
}
float2 PlaceIn(float2 pos) { return (cam[0].xy + pos / cam[1].xy * cam[0].zw) * ext - 0.5; }
float4 idetail(V i) : SV_Target
{
    const float2 x = PlaceIn(i.pos.xy);
    const int2 n = int2(ext), b = floor(x);
    const float2 w = x - b;
    float4 q[4];
    uint m[4];
    float wt[4];
    uint all_ = kInCur | kInPrev;
    [unroll] for (int k = 0; k < 4; k++) {
        const int3 t = int3(clamp(b + int2(k & 1, k >> 1), 0, n - 1), 0);
        q[k] = t7.Load(t);
        m[k] = t8.Load(t);
        wt[k] = ((k & 1) ? w.x : 1 - w.x) * ((k >> 1) ? w.y : 1 - w.y);
        all_ &= m[k];
    }
    const float4 e = max(max(abs(q[1] - q[0]), abs(q[2] - q[0])), max(abs(q[1] - q[3]), abs(q[2] - q[3])));
    [branch] if (all_ == (kInCur | kInPrev) && all(e <= kPlain))
        return Even(x, wt[0] * q[0] + wt[1] * q[1] + wt[2] * q[2] + wt[3] * q[3], false);
    float2 sum = 0;
    [unroll] for (int j = 0; j < 4; j++) {
        const float w1 = (m[j] & kInCur) ? kNow * Inner(x + q[j].xy) : 0, w0 = (m[j] & kInPrev) ? kThen * Inner(x + q[j].zw) : 0;
        const float share = w0 + w1 > 0 ? wt[j] * ((m[j] & kDirty) ? 0.05 : 1) : 0;
        sum += share * float2((w1 * Detail(t0, x + q[j].xy, cam[0], false) + w0 * Detail(t3, x + q[j].zw, cam[2], false)) / max(w0 + w1, 1e-6), 1);
    }
    return sum.y > 1e-3 ? sum.x / sum.y : 0;
}
// The same after ilightq, which has said where the four are one surface: there 14 reads in place of 20, 10 where nothing moves but the head.
float4 idetailq(V i) : SV_Target
{
    const float2 x = PlaceIn(i.pos.xy);
    [branch] if (t8.Load(int3(clamp(int2(floor(x)), 0, int2(ext) - 1), 0)) & kEven) return Even(x, t7.SampleLevel(lin, (x + 0.5) / ext, 0), true);
    return idetail(i);
}
// The same on a compute queue.
RWTexture2D<float> detailRW : register(u7);
[numthreads(8, 8, 1)]
void idetailcs(uint3 id : SV_DispatchThreadID)
{
    V i;
    i.pos = float4(id.xy + 0.5, 0, 1);
    if (all(id.xy < uint2(cam[1].xy))) detailRW[id.xy] = idetail(i).r;
}
