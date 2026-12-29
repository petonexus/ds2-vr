// A flake of snow that has moved on can stay in the picture that DLSS makes, where it was one and two frames ago: a trail.
// At the places marked by sky_motion.hlsl, and only there, the finished picture is held between the darkest and the brightest
// of the nine pixels that the game drew around it in this frame. Every other pixel keeps its bits.
// Both pictures are R11G11B10_FLOAT. Its channels grow with their bits, and they are compared as those.
cbuffer Setup : register(b0) {
    uint2 drawn;        // of one eye
    uint2 shown;        // of one eye
    uint markPitch;
    uint start;         // of this frame's marks
}
Texture2D<float3> colour : register(t0);
RWByteAddressBuffer marks : register(u0);
RWTexture2D<float3> picture : register(u1);

uint3 Channels(float3 shown_) { return f32tof16(shown_)>>uint3(4,4,5); }

[numthreads(8,8,1)]
void main(uint3 pixel : SV_DispatchThreadID) {
    if (pixel.x>=2*shown.x || pixel.y>=shown.y) return;
    const int left=pixel.x>=shown.x ? int(drawn.x) : 0;
    const uint2 own=uint2(pixel.x>=shown.x ? pixel.x-shown.x : pixel.x,pixel.y);
    // The marks have no bounds: every place is held inside, or the card is lost.
    const int2 low=int2(left,0), high=low+int2(drawn)-1;
    const int2 at=clamp(low+int2((2*own+1)*drawn/(2*shown)),low,high);
    const uint kept=marks.Load(start+at.y*markPitch+at.x*4), mark=(kept&1)|((kept>>15)&2);
    if (mark==0 || mark==3) return;
    uint3 least=2047, most=0;
    for (int y=-1;y<=1;++y) for (int x=-1;x<=1;++x) {
        const int2 near=clamp(at+int2(x,y),low,high);
        const uint3 one=Channels(colour.Load(int3(near,0)));
        least=min(least,one);
        most=max(most,one);
    }
    // One step of slack on both sides: about two in a hundred.
    picture[pixel.xy]=f16tof32(clamp(Channels(picture[pixel.xy]),max(least,1)-1,min(most+1,uint3(2047,2047,1023)))<<uint3(4,4,5));
}
