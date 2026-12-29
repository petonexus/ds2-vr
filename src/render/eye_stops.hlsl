// What one DLSS made of an eye, or of a part of it, at more pixels than the game's own picture: how much more it saw, in stops of light. That is
// a byte a pixel, and the finished picture takes it on (dense_eyes.hlsl).
cbuffer C : register(b0)
{
    uint2 dense;   // of what DLSS made
    uint2 shown;   // of the eye in the game's picture
    float4 place;  // of what DLSS made in that eye, in pixels: left, top, width, height. For `shrink`: a pixel of its source as a share of it, or 0
    uint left;     // where the eye begins there
    float ebb;     // over which share of its size it fades towards its border, 0: not at all
    float less;    // quiet: how much of it leaves and grass lose, by the marks of them in t1 (middle_plants.hlsl). 0: there are none
    float unused;
    float4 plants; // where this part of the eye lies in t1, as shares: left, top, width, height
};
Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
RWTexture2D<float> rough_ : register(u0);
RWTexture2D<snorm float> stops : register(u1);
RWTexture2D<float4> colour : register(u0);  // of `shrink`
static const float kMost = 1.5;  // kMostStops of eye_stops.h: what `quiet` leaves is in parts of it
SamplerState lin : register(s0);

static const float3 kLight = float3(0.2126, 0.7152, 0.0722);

// The same eye for the game's own picture, so that no other DLSS has to make that one: a Catmull-Rom filter as wide as a pixel there. Bright
// light counts less, so that a lamp keeps a smooth edge.
float3 Tame(float3 c) { c = clamp(c, 0, 60000); return c / (1 + max(c.r, max(c.g, c.b))); }
float3 Wild(float3 c) { return c / max(1 - max(c.r, max(c.g, c.b)), 1e-4); }
// To the nearest that R11G11B10_FLOAT holds. The card itself may cut off what is over, and the whole picture would be darker.
float3 Held(float3 c)
{
    const float3 grain = exp2(floor(log2(max(c, 1e-4))) - float3(6, 6, 5));
    return (floor(c / grain + 0.5) + 0.001) * grain;
}
// One way of it. The pixels that count for more than nothing are at most four, three where the picture has two for three of them. They are read
// one by one, or a lamp would be mixed with the dark beside it before it counts less. Those that count for less than nothing are at most two on
// each side, for some twentieth: one filtered read between them does. A weight at the wrong side of the filter's zero is none.
struct Ways { float first, before, after; float4 more; float2 less; };  // where, in pixels; what they count
float4 More(float4 d) { d = abs(d); return d < 1 ? (1.5 * d - 2.5) * d * d + 1 : 0; }
float2 Less(float2 d) { d = abs(d); return d >= 1 && d < 2 ? ((-0.5 * d + 2.5) * d - 4) * d + 2 : 0; }
Ways WaysOf(float centre, float grown)  // centre: whole in the middle of a pixel
{
    const float from = floor(centre - 2 * grown) + 1, to = ceil(centre + 2 * grown) - 2;
    const float2 l = Less((from + float2(0, 1) - centre) / grown), h = Less((to + float2(0, 1) - centre) / grown);
    Ways w;
    w.first = floor(centre - grown) + 1;
    w.more = More((w.first + float4(0, 1, 2, 3) - centre) / grown);
    w.less = float2(l.x + l.y, h.x + h.y);
    w.before = from + 0.5 + (w.less.x != 0 ? l.y / w.less.x : 0);
    w.after = to + 0.5 + (w.less.y != 0 ? h.y / w.less.y : 0);
    return w;
}
[numthreads(8, 8, 1)]
void shrink(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= shown)) return;
    const float2 grown = float2(dense) / shown, centre = (float2(id.xy) + 0.5) * grown - 0.5;
    const Ways x = WaysOf(centre.x, max(grown.x, 1)), y = WaysOf(centre.y, max(grown.y, 1));
    const bool four = any(grown > 1.5);
    float4 sum = 0;
    float3 low = 1, high = 0;  // of what counts for more than nothing. Past that the filter would go by a fifth, which `Wild` makes a thousandfold
    [unroll] for (uint j = 0; j < 4; ++j) {
        [branch] if (j == 3 && !four) break;
        [unroll] for (uint i = 0; i < 4; ++i) {
            [branch] if (i == 3 && !four) break;
            const int2 at = clamp(int2(x.first + i, y.first + j), 0, int2(dense) - 1);
            const float counts = x.more[i] * y.more[j];
            const float3 is = Tame(t0.Load(int3(at, 0)).rgb);
            sum += counts * float4(is, 1);
            if (counts > 0) low = min(low, is), high = max(high, is);
        }
    }
    // Beside, over and under them, two and two. The corners are left out: less than a hundredth all together.
    const float2 px = float2(x.more.x + x.more.y, x.more.z + x.more.w), py = float2(y.more.x + y.more.y, y.more.z + y.more.w);
    const float2 ax = x.first + 0.5 + float2(0, 2) + float2(x.more.y, x.more.w) / max(px, 1e-6), ay = y.first + 0.5 + float2(0, 2) + float2(y.more.y, y.more.w) / max(py, 1e-6);
    const float2 one = place.x > 0 ? place.xy : 1 / float2(dense);
    [unroll] for (uint k = 0; k < 2; ++k) {
        sum += x.less.x * py[k] * float4(Tame(t0.SampleLevel(lin, float2(x.before, ay[k]) * one, 0).rgb), 1);
        sum += x.less.y * py[k] * float4(Tame(t0.SampleLevel(lin, float2(x.after, ay[k]) * one, 0).rgb), 1);
        sum += y.less.x * px[k] * float4(Tame(t0.SampleLevel(lin, float2(ax[k], y.before) * one, 0).rgb), 1);
        sum += y.less.y * px[k] * float4(Tame(t0.SampleLevel(lin, float2(ax[k], y.after) * one, 0).rgb), 1);
    }
    colour[uint2(left, 0) + id.xy] = float4(Held(Wild(clamp(sum.rgb / sum.w, low, high))), 1);
}

// How much brighter each pixel is than the picture there, enlarged as the headset's image enlarges it, in stops. The game's curve gives a stop
// of light a stop of brightness until just below white (measured 2026-12-23), so this can be added to the finished picture.
float Stops(float3 light) { return log2(max(dot(light, kLight), 0) + 0.002); }  // (white is about 1)
[numthreads(8, 8, 1)]
void gain(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= dense)) return;
    uint2 whole;
    t1.GetDimensions(whole.x, whole.y);
    // Never past the eye: beside it lies the other one.
    const float2 per = 1 / float2(whole), low = float2(left, 0) + 0.5, high = float2(left, 0) + shown - 0.5;
    const float2 at = float2(left, 0) + place.xy + (float2(id.xy) + 0.5) / dense * place.zw, c = floor(at - 0.5) + 0.5, r = at - c;
    const float2 w0 = r * (r * (1 - 0.5 * r) - 0.5), w3 = r * r * (0.5 * r - 0.5), m = 1 - w0 - w3;
    const float2 a = clamp(c - 1, low, high) * per, b = clamp(c + r * (0.5 + r * (2 - 1.5 * r)) / m, low, high) * per, d = clamp(c + 2, low, high) * per;
    const float4 w = float4(w0.x * m.y, w3.x * m.y, w0.y * m.x, w3.y * m.x);
    const float3 has = (m.x * m.y * t1.SampleLevel(lin, b, 0).rgb + w.x * t1.SampleLevel(lin, float2(a.x, b.y), 0).rgb + w.y * t1.SampleLevel(lin, float2(d.x, b.y), 0).rgb +
                        w.z * t1.SampleLevel(lin, float2(b.x, a.y), 0).rgb + w.w * t1.SampleLevel(lin, float2(b.x, d.y), 0).rgb) / (m.x * m.y + dot(w, 1));
    const float3 is = t0.Load(int3(id.xy, 0)).rgb;
    const float more = Stops(is) - Stops(has);
    rough_[id.xy] = isfinite(more) && any(is != 0) ? clamp(more, -kMost, kMost) : 0;  // (black: DLSS made nothing there)
}

// `shrink` and `gain` for a larger eye that has three pixels for two of the picture, each way, and covers all of it. Pixels of a group need much
// of the same light: each is read once for all of them, four reads a pixel in place of seventeen and two in place of six.
// What six pixels in a row count for the one that they make: from the left for the first of two, from the right for the second.
static const float kSix[6] = {-0.0625, 0.1319444, 0.9375, 0.5625, -0.0578704, -0.0115741};
#define ACROSS 16  // twelve, two before and two after
groupshared float3 tamed[ACROSS * ACROSS];
[numthreads(8, 8, 1)]
void shrinkthree(uint3 group : SV_GroupID, uint3 at : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    [unroll] for (uint n = 0; n < 4; ++n) {
        const uint i = index + 64 * n;
        tamed[i] = Tame(t0.Load(int3(clamp(int2(group.xy * 12) - 2 + int2(i % ACROSS, i / ACROSS), 0, int2(dense) - 1), 0)).rgb);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 to = group.xy * 8 + at.xy;
    if (any(to >= shown)) return;
    const uint2 second = at.xy & 1, from = 3 * (at.xy >> 1) + second;
    float3 sum = 0, low = 1, high = 0;  // (as in `shrink`)
    [unroll] for (uint j = 0; j < 6; ++j)
        [unroll] for (uint i = 0; i < 6; ++i) {
            if (kSix[i] < 0 && kSix[j] < 0) continue;  // the corners
            const float3 is = tamed[(from.y + (second.y ? 5 - j : j)) * ACROSS + from.x + (second.x ? 5 - i : i)];
            sum += kSix[i] * kSix[j] * is;
            if (kSix[i] > 0 && kSix[j] > 0) low = min(low, is), high = max(high, is);
        }
    colour[uint2(left, 0) + to] = float4(Held(Wild(clamp(sum / 2.2325909, low, high))), 1);  // what they count together
}

#define AROUND 12  // eight, two before and two after
groupshared float bright[AROUND * AROUND];
[numthreads(AROUND, AROUND, 1)]
void gainthree(uint3 group : SV_GroupID, uint3 at : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    // Never past the eye: beside it lies the other one.
    bright[index] = dot(t1.Load(int3(int2(left, 0) + clamp(int2(group.xy * 8) - 2 + int2(at.xy), 0, int2(shown) - 1), 0)).rgb, kLight);
    GroupMemoryBarrierWithGroupSync();
    const uint2 to = group.xy * AROUND + at.xy;
    if (any(to >= dense)) return;
    const float2 where = (float2(at.xy) + 0.5) / 1.5 - 0.5, c = floor(where), r = where - c;
    const uint2 from = uint2(int2(c) + 1);
    const float2 w0 = r * (r * (1 - 0.5 * r) - 0.5), w2 = r * (0.5 + r * (2 - 1.5 * r)), w3 = r * r * (0.5 * r - 0.5), w1 = 1 - w0 - w2 - w3;
    const float4 wx = float4(w0.x, w1.x, w2.x, w3.x), wy = float4(w0.y, w1.y, w2.y, w3.y);
    float has = 0, all_ = 0;
    [unroll] for (uint j = 0; j < 4; ++j)
        [unroll] for (uint i = 0; i < 4; ++i) {
            if ((i == 0 || i == 3) && (j == 0 || j == 3)) continue;  // the corners, as in `gain`
            has += wx[i] * wy[j] * bright[(from.y + j) * AROUND + from.x + i], all_ += wx[i] * wy[j];
        }
    const float3 is = t0.Load(int3(to, 0)).rgb;
    const float more = Stops(is) - log2(max(has / all_, 0) + 0.002);
    rough_[to] = isfinite(more) && any(is != 0) ? clamp(more, -kMost, kMost) : 0;
}

// DLSS leaves a grid on snow and haze at rest that goes light and dark from one pixel to the next. Over eight pixels each way that adds up,
// and real detail does not: what adds up is taken out. Weights: a Hann window, and for the three ways to alternate 3 or -1, which is
// four times the pixels with both places even less all of them.
#define BLOCK 16
#define SPAN 23  // sixteen, four before and three after
static const float kHann[8] = {0.11698, 0.41318, 0.75, 0.96985, 0.96985, 0.75, 0.41318, 0.11698};
groupshared float rough[SPAN * SPAN];
groupshared float2 sums[SPAN * BLOCK];
[numthreads(BLOCK, BLOCK, 1)]
void quiet(uint3 group : SV_GroupID, uint3 at : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    const int2 first = int2(group.xy * BLOCK) - 4;
    const int2 end = int2(dense) - 1;
    for (uint i = index; i < SPAN * SPAN; i += BLOCK * BLOCK) {
        const int2 from = abs(first + int2(i % SPAN, i / SPAN));  // past an edge as in a mirror: the grid goes on there
        rough[i] = t0.Load(int3(end - abs(end - from), 0)).r;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint y = at.y; y < SPAN; y += BLOCK) {
        float2 sum = 0;  // of all, and of every other one
        [unroll] for (uint x = 0; x < 8; ++x) sum += kHann[x] * rough[y * SPAN + at.x + x] * float2(1, x & 1 ? 0 : 1);
        sums[y * BLOCK + at.x] = sum;
    }
    GroupMemoryBarrierWithGroupSync();
    float2 sum = 0;
    [unroll] for (uint y2 = 0; y2 < 8; ++y2) sum += kHann[y2] * sums[(at.y + y2) * BLOCK + at.x] * float2(1, y2 & 1 ? 0 : 1);
    float d = rough[(at.y + 4) * SPAN + at.x + 4] - (4 * sum.y - sum.x) / 20.25;
    const uint2 to = group.xy * BLOCK + at.xy;
    if (any(to >= dense)) return;
    float fade = 1;
    if (ebb > 0) {  // a part of an eye ends where nobody may see it
        const float2 in_ = (to + 0.5) / dense, side = smoothstep(0, ebb, min(in_, 1 - in_));
        fade = side.x * side.y;
    }
    // The last bits of the game's light would be noise on a plain sky.
    if (less > 0) d *= 1 - less * t1.SampleLevel(lin, plants.xy + (float2(to) + 0.5) / dense * plants.zw, 0).r;
    stops[to] = clamp(sign(d) * max(abs(d) - 0.006, 0) / kMost, -1, 1) * fade;
}
