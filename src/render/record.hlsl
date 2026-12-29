// One finished eye, seen from another look and through another lens, for the window that a recording takes.
Texture2D<float4> eye : register(t0);
SamplerState linearClamp : register(s0);
cbuffer Map : register(b0) {
    float4 across;  // the rows of core::PictureMap
    float4 down;
    float4 depth;
    float2 size;  // of the eye, in pixels
    float2 unused;
};
struct Corner {
    float4 at : SV_Position;
    float2 place : PLACE;
};
Corner Fill(uint id : SV_VertexID) {
    Corner corner;
    corner.place = float2((id << 1) & 2, id & 2);
    corner.at = float4(corner.place * float2(2, -2) + float2(-1, 1), 0, 1);
    return corner;
}
float3 Read(float2 pixel) { return eye.SampleLevel(linearClamp, pixel / size, 0).rgb; }
// The eye is shown larger than it was drawn. Catmull-Rom keeps its edges, in nine reads that share the hardware's filter.
float4 Show(Corner corner) : SV_Target {
    const float3 at = float3(corner.place, 1);
    const float away = dot(depth.xyz, at);
    const float2 place = float2(dot(across.xyz, at), dot(down.xyz, at)) / max(away, 0.0001);
    [branch] if (away <= 0.0001 || any(place < 0) || any(place > 1)) return float4(0, 0, 0, 1);
    const float2 pixel = place * size, middle = floor(pixel - 0.5) + 0.5, f = pixel - middle;
    const float2 first = f * (-0.5 + f * (1.0 - 0.5 * f)), last = f * f * (-0.5 + 0.5 * f);
    const float2 third = f * (0.5 + f * (2.0 - 1.5 * f)), both = 1.0 - first - last;
    const float2 a = middle - 1, b = middle + third / both, c = middle + 2;
    float3 color = Read(b) * both.x * both.y;
    color += (Read(float2(a.x, b.y)) * first.x + Read(float2(c.x, b.y)) * last.x) * both.y;
    color += (Read(float2(b.x, a.y)) * first.y + Read(float2(b.x, c.y)) * last.y) * both.x;
    color += (Read(a) * first.x + Read(float2(c.x, a.y)) * last.x) * first.y;
    color += (Read(float2(a.x, c.y)) * first.x + Read(c) * last.x) * last.y;
    return float4(saturate(color), 1);
}
