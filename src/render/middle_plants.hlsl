// Where leaves and grass are in an eye that the game drew, from its depth alone. 1 / depth is a straight line over any flat surface, so there its
// second difference is nothing. At an edge it is something for two pixels, one way as a rule, and in leaves and grass nearly everywhere and both
// ways. What the game fades out near the camera in a pattern of dots looks the same, and may lose its detail as well. Tried on old recordings
// (2026-12-25): rocks, snow, gloves and rooms have 0 to 0.3 % marked, shrubs and grass nearly all. What stands high is taken out again (middle_tall.hlsl).
cbuffer C : register(b0)
{
    uint2 marks;  // of one eye, one for four pixels
    uint2 start;  // the part of the eye that they stand for: its first pixel in t0
    uint4 room;   // the pixels of that eye: the first, and the one after the last
    uint left;    // where its marks begin
    uint tall_left;  // where its cells begin in t1, and how many there are, each for 16 pixels
    uint2 tall_cells;
    float apart;     // how much of the mark goes where t1 has something tall. 0: nobody made t1
};
Texture2D<float> t0 : register(t0);
Texture2D<float> t1 : register(t1);
RWTexture2D<unorm float> made : register(u0);
SamplerState lin : register(s0);

#define GROUP 8
#define WIDE 7   // cells of two pixels that a mark looks at, each way
#define CELLS 14 // GROUP + WIDE - 1
#define DEEP 30  // 2 * CELLS + 2
groupshared float deep[DEEP * DEEP];
groupshared float2 cells[CELLS * CELLS];
groupshared float2 rows[CELLS * GROUP];

[numthreads(GROUP, GROUP, 1)]
void plants(uint3 group : SV_GroupID, uint3 at : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    uint width, height;
    t0.GetDimensions(width, height);
    const int2 first = int2(start) + 2 * (GROUP * int2(group.xy) - WIDE / 2) - 1;
    for (uint i = index; i < (DEEP / 2) * (DEEP / 2); i += GROUP * GROUP) {
        const uint2 to = 2 * uint2(i % (DEEP / 2), i / (DEEP / 2));
        const float4 g = t0.GatherRed(lin, float2(clamp(first + int2(to), int2(room.xy), int2(room.zw) - 2) + 1) / float2(width, height));  // (0,1) (1,1) (1,0) (0,0)
        const uint corner = to.y * DEEP + to.x;
        deep[corner] = g.w, deep[corner + 1] = g.z, deep[corner + DEEP] = g.x, deep[corner + DEEP + 1] = g.y;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint c = index; c < CELLS * CELLS; c += GROUP * GROUP) {
        const uint corner = (2 * (c / CELLS) + 1) * DEEP + 2 * (c % CELLS) + 1;
        float2 bent = 0;
        [unroll] for (uint p = 0; p < 4; ++p) {
            const uint is = corner + (p >> 1) * DEEP + (p & 1);
            const float d = deep[is];
            const float2 off = abs(float2(deep[is - 1] + deep[is + 1], deep[is - DEEP] + deep[is + DEEP]) - 2 * d) / max(d, 1e-7);
            bent += saturate((off - 0.006) / 0.014);
        }
        cells[c] = bent / 4;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint r = index; r < CELLS * GROUP; r += GROUP * GROUP) {
        float2 sum = 0;
        [unroll] for (uint k = 0; k < WIDE; ++k) sum += cells[(r / GROUP) * CELLS + r % GROUP + k];
        rows[r] = sum;
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 to = group.xy * GROUP + at.xy;
    if (any(to >= marks)) return;
    float2 sum = 0;
    [unroll] for (uint k = 0; k < WIDE; ++k) sum += rows[(at.y + k) * GROUP + at.x];
    float mark = smoothstep(0.2, 0.5, min(sum.x, sum.y) / (WIDE * WIDE));  // the lesser of both ways, or a straight edge would count
    if (apart > 0) {
        uint across, down;
        t1.GetDimensions(across, down);
        const float2 cell = clamp((float2(start + 2 * to) + 1 - float2(room.xy)) / 16, 0.5, float2(tall_cells) - 0.5) + float2(tall_left, 0);
        mark *= 1 - apart * t1.SampleLevel(lin, cell / float2(across, down), 0);
    }
    made[to + uint2(left, 0)] = mark;
}
