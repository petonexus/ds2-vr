// What the bench draws: the pictures DLSS gets, a stand-in for DLSS, and the heavy drawing beside it.
cbuffer Constants : register(b0) {
    uint2 size;         // of what is written
    float2 scale;       // output pixels for one input pixel
    float2 jitter;      // input pixels
    float2 pan;         // output pixels the picture has moved, now and in the frame before
    float2 pan_before;
    uint frame;
    uint reset;
    uint blemish;       // the test's own fault: one pixel comes out wrong
    uint eye;
};

SamplerState smooth : register(s0);

float Hash(uint2 at) {
    uint x = at.x * 1597334677u ^ at.y * 3812015801u;
    x = (x ^ (x >> 15)) * 2246822519u;
    return ((x ^ (x >> 13)) & 0xffff) / 65535.0;
}

// ---- The pictures: a pattern that slides, and a disc before it that goes the other way. ----

RWTexture2D<float3> colour_out : register(u0);
RWTexture2D<float> depth_out : register(u1);
RWTexture2D<float2> motion_out : register(u2);

float3 Pattern(float2 at) {
    const float3 waves = 0.5 + 0.5 * sin(float3(dot(at, float2(0.021, 0.034)), dot(at, float2(-0.11, 0.07)), dot(at, float2(0.31, 0.27))));
    const float cell = Hash(uint2(int2(floor(at / 6.0)) + 65536));
    const float line_ = step(0.93, frac(at.x / 37.0)) + step(0.96, frac(at.y / 53.0));
    return waves * (0.25 + 0.6 * cell) + 0.3 * line_;
}

[numthreads(8, 8, 1)]
void Inputs(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size)) return;
    const float2 at = (id.xy + 0.5 + jitter) * scale;
    const float2 middle = size * scale * 0.5;
    const float2 disc = middle - 3 * pan, disc_before = middle - 3 * pan_before;
    const bool close = distance(at, disc) < middle.x * 0.3;
    colour_out[id.xy] = close ? Pattern((at - disc) * 1.7 + 900).zxy : Pattern(at + pan + 40 * eye);
    depth_out[id.xy] = close ? 0.2 : 0.02;
    motion_out[id.xy] = (close ? disc_before - disc : pan - pan_before) / scale;  // from here to where it was, in input pixels
}

// ---- A stand-in for DLSS: it also keeps what it made and reads it again a frame later. ----

Texture2D<float3> colour : register(t0);
Texture2D<float2> motion : register(t1);
Texture2D<float4> before : register(t2);
RWTexture2D<float3> made : register(u0);
RWTexture2D<float4> kept : register(u1);

[numthreads(8, 8, 1)]
void StandIn(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size)) return;
    const float2 at = (id.xy + 0.5) / size;
    const float2 input = size / scale;
    const float3 now = colour.SampleLevel(smooth, at - jitter / input, 0);
    const float2 was = at + motion.SampleLevel(smooth, at, 0) / input;
    const float3 sum = reset ? now : lerp(before.SampleLevel(smooth, was, 0).rgb, now, 0.125);
    kept[id.xy] = float4(sum, 1);
    made[id.xy] = blemish && all(id.xy == uint2(3, 5)) ? sum + 0.25 : sum;
}

// ---- The heavy drawing. ----

RWTexture2D<float4> noise_out : register(u0);

[numthreads(8, 8, 1)]
void Noise(uint3 id : SV_DispatchThreadID) {
    noise_out[id.xy] = float4(Hash(id.xy), Hash(id.yx + 7), Hash(id.xy * 3 + 1), Hash(id.yx * 5 + 2));
}

Texture2D<float4> grain : register(t0);

struct Corner {
    float4 position : SV_Position;
};

Corner Full(uint id : SV_VertexID) {
    Corner corner;
    corner.position = float4(id == 2 ? 3.0 : -1.0, id == 1 ? 3.0 : -1.0, 0.5, 1);
    return corner;
}

// A scene of tiny triangles: depth only, all over the picture, each a few pixels large.
Corner Small(uint id : SV_VertexID) {
    const uint2 which = uint2(id / 3, frame);
    const float2 place = float2(Hash(which), Hash(which.yx + 11)) * 2 - 1;
    const float2 around[3] = {float2(-2, -1.5), float2(0, 2.5), float2(2, -1.5)};
    Corner corner;
    corner.position = float4(place + around[id % 3] * 2 / float2(size), Hash(which + 5), 1);
    return corner;
}

struct Drawn {
    float3 light : SV_Target0;
    float4 surface : SV_Target1;
};

// Reads that depend on each other and arithmetic, as a lit surface has.
Drawn Heavy(float4 position : SV_Position) {
    float2 at = position.xy / 512.0 + frame * 0.013;
    float4 sum = 0;
    [loop] for (uint i = 0; i < 8; ++i) {
        const float4 read = grain.SampleLevel(smooth, at, 0);
        sum += read * rcp(1 + dot(read.xyz, sum.yzx * sum.yzx)) + 0.01 * sin(sum.wxyz * 3 + i);
        at = at * 1.31 + (read.xy - 0.5) * 0.09;
    }
    Drawn drawn;
    drawn.light = saturate(sum.rgb * 0.2);
    drawn.surface = frac(sum);
    return drawn;
}
