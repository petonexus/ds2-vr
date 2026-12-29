// What lies past the edges of the eyes' picture, for a plane that stands behind it: a head that turns faster than the picture
// follows would see black there. On the side of the nose the other eye's own picture goes ten degrees farther. Past both, the
// picture folds back at its edge, softer the farther out, so the edge keeps its colours and shows no streaks. The middle is the
// picture itself, for a frame that a generator shows a little beside the last one.
#include "sbs_blit.hlsl"  // the transfer and the tone of the picture in front, with its constants in b0

cbuffer Beyond : register(b1) {
    float4 leftEye;  // tangents of the left, right, lower and upper edge of the picture
    float4 rightEye;
    float2 reach;  // tangents at the edges of the plane
};

float4 Extend(float4 pixel : SV_Position) : SV_Target {
    float2 texel = 2 * reach / float2(destinationWidth, destinationHeight);
    float2 at = (pixel.xy * texel - reach) * float2(1, -1);
    float2 angle = atan(at);

    bool left = at.x < 0;
    float4 field = left ? leftEye : rightEye;
    float2 low = atan(field.xz), high = atan(field.yw);
    float2 past = max(max(low - angle, angle - high), 0);
    float2 inside = clamp(angle < low ? 2 * low - angle : angle > high ? 2 * high - angle : angle, low, high);
    float2 size = float2(eyeWidth, sourceHeight), spread = field.yw - field.xz;
    float2 centre = (tan(inside) - field.xz) / spread;
    centre.y = 1 - centre.y;
    float2 radius = (0.5 * texel + 0.25 * max(past.x, past.y)) / spread;

    float3 sum = 0;
    [loop] for (uint i = 0; i < 64; ++i) {
        float2 tap = centre + radius * ((float2(i % 8, i / 8) + 0.5) / 4 - 1);
        // Linear filtering cannot borrow a texel from the other eye.
        tap = clamp(tap * size, 0.5, size - 0.5) + float2(left ? 0 : eyeWidth, 0);
        sum += Transfer(sourceImage.SampleLevel(linearClamp, tap / float2(imageWidth, sourceHeight), 0).rgb);
    }
    float3 color = sum / 64;
    [branch] if (decode == 2) color = ToneMap(color);
    return float4(color * brightness, 1);
}
