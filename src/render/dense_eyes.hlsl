// What a second DLSS of the middle of each eye adds, and the larger image it is seen in.
cbuffer C : register(b0)
{
    float4 place;    // difference: the middle in its half of t1, in pixels. finish: in the eye's picture, as shares of it
    float2 size;     // of one eye's middle, in pixels
    float2 plain;    // difference: one eye in t1. finish: t0
    float2 target;   // finish: the image that is drawn
    float2 border;   // finish: where the eye's picture begins in t0
    float2 picture;  // finish: how large it is there
    float eye;       // 0 left, 1 right
    float decode;    // finish: t0 holds sRGB values as they are stored. quiet: how much leaves and grass lose, by the marks of them in t1
    float detail;    // finish: how much of t1 to add, 0: none
    float same;      // finish: 1, each pixel of t1 is one of the image
    float2 free;     // (a row ends here)
    float4 window;   // quiet: where the middle lies in t1, as shares of it. finish: the part of the eye's picture that the image shows, as shares of it. Its border lies around that part
};
Texture2D<float4> t0 : register(t0);
Texture2D<float4> t1 : register(t1);
Texture2DArray<float4> image : register(t2);
SamplerState lin : register(s0);

float4 vs(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }

static const float3 kLight = float3(0.2126, 0.7152, 0.0722);

// Catmull-Rom in five samples: where they are (x of the first and the last, the middle two as one) and what each counts.
struct Five { float2 a, b, d; float4 w; float m; };
Five Cubic(float2 at, float2 whole)
{
    const float2 c = floor(at - 0.5) + 0.5, r = at - c;
    const float2 w0 = r * (r * (1 - 0.5 * r) - 0.5), w3 = r * r * (0.5 * r - 0.5), m = 1 - w0 - w3;
    Five f;
    f.a = max(c - 1, 0.5) / whole;
    f.b = (c + r * (0.5 + r * (2 - 1.5 * r)) / m) / whole;
    f.d = min(c + 2, whole - 0.5) / whole;
    f.w = float4(w0.x * m.y, w3.x * m.y, w0.y * m.x, w3.y * m.x);
    f.m = m.x * m.y;
    return f;
}
float4 Sum(Five f, float4 mid, float4 left, float4 right, float4 up, float4 down)
{
    return (f.m * mid + f.w.x * left + f.w.y * right + f.w.z * up + f.w.w * down) / (f.m + dot(f.w, 1));
}

// How much brighter each pixel of the dense middle is than the eye's own picture there, in stops. The game's curve gives a stop of light
// a stop of brightness until just below white (measured 2026-12-23), so this can be added to the finished picture.
float Stops(float3 light) { return log2(max(dot(light, kLight), 0) + 0.002); }  // (white is about 1)
float4 difference(float4 pos : SV_Position) : SV_Target
{
    const float2 whole = plain * float2(2, 1);
    const Five f = Cubic(place.xy + pos.xy / size * place.zw + float2(eye * plain.x, 0), whole);
    const float3 has = Sum(f, t1.SampleLevel(lin, f.b, 0), t1.SampleLevel(lin, float2(f.a.x, f.b.y), 0), t1.SampleLevel(lin, float2(f.d.x, f.b.y), 0),
                           t1.SampleLevel(lin, float2(f.b.x, f.a.y), 0), t1.SampleLevel(lin, float2(f.b.x, f.d.y), 0)).rgb;
    const float3 dense = t0.Load(int3(int2(pos.xy) + int2(eye * size.x, 0), 0)).rgb;
    const float d = Stops(dense) - Stops(has);
    return isfinite(d) && any(dense != 0) ? clamp(d, -1.5, 1.5) : 0;  // (black: DLSS made nothing there)
}

// DLSS leaves a grid on snow and haze at rest that goes light and dark from one pixel to the next. Over eight pixels each way that adds up,
// and real detail does not: what adds up is taken out. Weights: a Hann window, and for the three ways to alternate 3 or -1.
static const float kHann[8] = {0.11698, 0.41318, 0.75, 0.96985, 0.96985, 0.75, 0.41318, 0.11698};
float Quiet(int2 p)
{
    float grid = 0;
    [unroll] for (int y = 0; y < 8; y += 2)
        [unroll] for (int x = 0; x < 8; x += 2) {
            const float4 g = t0.GatherRed(lin, (float2(p) + float2(x, y) - 3) / size);  // (0,1) (1,1) (1,0) (0,0)
            grid += dot(g, float4(-kHann[x] * kHann[y + 1], -kHann[x + 1] * kHann[y + 1], -kHann[x + 1] * kHann[y], 3 * kHann[x] * kHann[y]));
        }
    return t0.Load(int3(p, 0)).r - grid / 20.25;
}
float4 quiet(float4 pos : SV_Position) : SV_Target
{
    float d = Quiet(int2(pos.xy));
    if (decode > 0) d *= 1 - decode * t1.SampleLevel(lin, window.xy + pos.xy / size * window.zw, 0).r;
    // Nothing at the edge of the middle, so none shows. The last bits of the game's light would be noise on a plain sky.
    const float2 at = pos.xy / size, side = min(at, 1 - at);
    return sign(d) * max(abs(d) - 0.006, 0) * smoothstep(0, 0.12, side.x) * smoothstep(0, 0.12, side.y);
}

// Both on a compute queue.
RWTexture2D<float> made : register(u0);
[numthreads(8, 8, 1)]
void differencecs(uint3 id : SV_DispatchThreadID) { if (all(id.xy < uint2(size))) made[id.xy] = difference(float4(id.xy + 0.5, 0, 1)).r; }
[numthreads(8, 8, 1)]
void quietcs(uint3 id : SV_DispatchThreadID) { if (all(id.xy < uint2(size))) made[id.xy] = quiet(float4(id.xy + 0.5, 0, 1)).r; }

float3 Linearize(float3 v) { return lerp(v / 12.92, pow(abs((v + 0.055) / 1.055), 2.4), step(0.04045, v)); }

// The finished picture of one eye, enlarged, with the detail of its middle.
float4 finish(float4 pos : SV_Position) : SV_Target
{
    const float2 at = border + window.xy * picture + (pos.xy / target * plain - border) * window.zw;
    const Five f = Cubic(at, plain);
    float4 c = Sum(f, image.SampleLevel(lin, float3(f.b, 0), 0), image.SampleLevel(lin, float3(f.a.x, f.b.y, 0), 0), image.SampleLevel(lin, float3(f.d.x, f.b.y, 0), 0),
                   image.SampleLevel(lin, float3(f.b.x, f.a.y, 0), 0), image.SampleLevel(lin, float3(f.b.x, f.d.y, 0), 0));
    c.rgb = decode > 0 ? Linearize(saturate(c.rgb)) : max(c.rgb, 0);
    const float2 in_ = ((at - border) / picture - place.xy) / place.zw;
    [branch] if (detail != 0 && all(in_ > 0) && all(in_ < 1)) {
        float d;
        [branch] if (same > 0) d = t1.Load(int3(in_ * size, 0)).r;
        else {
            const Five g = Cubic(in_ * size, size);
            d = Sum(g, t1.SampleLevel(lin, g.b, 0), t1.SampleLevel(lin, float2(g.a.x, g.b.y), 0), t1.SampleLevel(lin, float2(g.d.x, g.b.y), 0),
                    t1.SampleLevel(lin, float2(g.b.x, g.a.y), 0), t1.SampleLevel(lin, float2(g.b.x, g.d.y), 0)).r;
        }
        c.rgb *= exp2(d * detail * saturate(c.a) * (1 - smoothstep(0.8, 1, dot(c.rgb, kLight))));  // (alpha 0: the mod drew it itself)
    }
    return float4(c.rgb, 1);
}
