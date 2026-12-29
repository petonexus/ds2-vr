// Pixel for pixel: the viewport is as big as the part that is drawn, so nothing is filtered. A view that is sRGB decodes what
// it loads, and the target encodes what is written, so only the light changes the colours. The alpha is never encoded.
Texture2D<float4> picture : register(t0);
cbuffer Light : register(b0) { float light; int2 origin; };
float4 Triangle(uint id : SV_VertexID) : SV_Position {
    const float2 corners[3] = {{-1,-1}, {-1,3}, {3,-1}};
    return float4(corners[id], 0, 1);
}
float4 Draw(float4 pixel : SV_Position) : SV_Target {
    return picture.Load(int3(int2(pixel.xy) + origin, 0)) * light;
}
