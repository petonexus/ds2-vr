// The motion of a part of an eye for a DLSS whose last picture was of another part of it: where each pixel was, counted in that other part.
cbuffer C : register(b0)
{
    uint2 size;    // of the part, in pixels
    uint2 corner;  // of it in what is read
    float2 times;  // PartMove (part_move.h)
    float2 from;
    float2 across;
};
Texture2D<float2> given : register(t0);
RWTexture2D<float2> moved : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 at : SV_DispatchThreadID)
{
    if (any(at.xy >= size)) return;
    moved[at.xy] = given.Load(int3(at.xy + corner, 0)) * times + from + across * (float2(at.xy) + 0.5);
}
