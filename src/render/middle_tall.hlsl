// Which plants stand tall: trees and bushes, that keep their detail, apart from grass, that loses it (middle_plants.hlsl). A cell is 16 pixels of what the
// game drew. Its tops are held against the lowest thing seen near them, no farther along the ground than `reach`: grass stands less than half a
// metre over that. Tried on old recordings (2026-12-26, on the processor): grass keeps 90 % of its mark, trees and bushes 15 %.
cbuffer C : register(b0)
{
    uint2 cells;      // of one eye
    uint left;        // where its cells begin
    float near_plane; // metres: the depth of a pixel is this over its distance
    uint4 room;       // the pixels of the eye in t0: the first, and the one after the last
    float4 lens;      // tangents at the eye's upper left corner, and the step of a pixel to the right and down
    float3 rise;      // how much the camera's right, up and forward point to the sky
    float feet;       // metres from the eye up to the player's feet, so below 0. 10000: not known
};
SamplerState lin : register(s0);

// Pass 1, "ground": the lowest thing of a cell and its tops, each with its height over the eye and its way along the ground.
Texture2D<float> t0 : register(t0);
RWTexture2D<float4> ground_made : register(u0);
#define CLOSE 0.9  // metres: his gloves and what he holds. They make nothing beside them tall

[numthreads(8, 8, 1)]
void ground(uint2 to : SV_DispatchThreadID)
{
    if (any(to >= cells)) return;
    float height[16], way[16];
    uint seen = 0, close = 0;
    uint i;
    [unroll] for (i = 0; i < 16; ++i) {
        const uint2 at = min(16 * to + 4 * uint2(i & 3, i >> 2) + 1, room.zw - room.xy - 1);  // sixteen of the 256
        const float z = near_plane / max(t0[room.xy + at], 1e-7);
        const float2 ray = lens.xy + (float2(at) + 0.5) * lens.zw;
        height[i] = z * dot(float3(ray, 1), rise);
        way[i] = sqrt(max(z * z * (dot(ray, ray) + 1) - height[i] * height[i], 0));
        if (z < 400) { if (z > CLOSE) seen |= 1u << i; else close |= 1u << i; }  // the sky counts nowhere
    }
    const bool his = countbits(seen) < 4 && close;
    const uint use = his ? seen | close : seen;
    const uint count = countbits(use);
    if (!count) { ground_made[to + uint2(left, 0)] = float4(10000, 0, -10000, 0); return; }
    float2 low = float2(10000, 0), top = 0;
    float tops = 0;
    [unroll] for (i = 0; i < 16; ++i) {
        if (!(use >> i & 1)) continue;
        if (height[i] < low.x) low = float2(height[i], way[i]);
        uint rank = 0;
        [unroll] for (uint k = 0; k < 16; ++k) rank += (use >> k & 1) && (height[k] > height[i] || (height[k] == height[i] && k < i));
        // The third to the eighth from above: a single blade says nothing, and what shows through a bush is not the bush.
        if (rank >= min(2u, count - 1) && rank < 8) top += float2(height[i], way[i]), tops += 1;
    }
    top /= tops;
    ground_made[to + uint2(left, 0)] = float4(his ? 10000 : low.x, low.y, top.x, his ? -max(top.y, 0.01) : top.y);
}

// Pass 2, "tall": 0 for grass, 1 for what stands higher.
Texture2D<float4> seen_cells : register(t0);
RWTexture2D<unorm float> tall_made : register(u0);
#define SLOPE 0.55  // the ground may climb by this much along the way without being called tall
groupshared float over[100];

float Over(int2 at)
{
    if (any(at < 0) || any(at >= int2(cells))) return 0;
    const float4 own = seen_cells.Load(int3(at + int2(left, 0), 0));
    if (own.z < -9000) return 0;
    const float way = abs(own.w), reach = max(2, 0.1 * way);
    float base = min(own.z, feet + SLOPE * way);
    static const int down[9] = {-2, -1, 0, 1, 2, 4, 7, 11, 16};
    [unroll] for (uint y = 0; y < 9; ++y)
        [unroll] for (int x = -4; x <= 4; x += 4) {
            const int2 from = at + int2(x, down[y]);
            if (any(from < 0) || any(from >= int2(cells))) continue;
            const float2 low = seen_cells.Load(int3(from + int2(left, 0), 0)).xy;
            const float apart = abs(low.y - way);
            if (apart < reach) base = min(base, low.x + SLOPE * apart);
        }
    const float height = min(own.z - base, 9);
    return own.w < 0 ? -max(height, 0.001) : height;
}

[numthreads(8, 8, 1)]
void tall(uint3 group : SV_GroupID, uint3 at : SV_GroupThreadID, uint index : SV_GroupIndex)
{
    for (uint i = index; i < 100; i += 64) over[i] = Over(int2(8 * group.xy) - 1 + int2(i % 10, i / 10));
    GroupMemoryBarrierWithGroupSync();
    const uint2 to = 8 * group.xy + at.xy;
    if (any(to >= cells)) return;
    const uint middle = (at.y + 1) * 10 + at.x + 1;
    float most = max(-over[middle], 0);
    if (over[middle] >= 0)
        [unroll] for (int y = -1; y <= 1; ++y)
            [unroll] for (int x = -1; x <= 1; ++x) most = max(most, over[int(middle) + 10 * y + x]);  // what is his own is below 0 here
    tall_made[to + uint2(left, 0)] = smoothstep(0.45, 0.75, most);
}
