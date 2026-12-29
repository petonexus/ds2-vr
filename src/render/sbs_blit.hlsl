Texture2D<float4> sourceImage : register(t0);
SamplerState linearClamp : register(s0);
cbuffer Copy : register(b0) {
    uint eyeWidth;
    uint sourceHeight;
    uint destinationWidth;
    uint destinationHeight;
    uint sourceStart;
    uint imageWidth;
    uint decode;  // 0: hardware / linear, 1: sRGB, 2: HDR10 PQ / BT.2020
    float brightness;
    float detailGain;
    float middleX;  // where straight ahead falls in this eye, in pixels
    float middleY;
    float middleScale;  // tangents of the view in one pixel, 0: not known
    float2 origin;  // where the picture begins in the image
    float border;  // what stands around it, see Beyond
};
float4 Triangle(uint id : SV_VertexID) : SV_Position {
    const float2 corners[3] = {{-1,-1}, {-1,3}, {3,-1}};
    return float4(corners[id], 0, 1);
}
// How much more detail the middle of the view gets, where one looks. It fades out between 15 and 30 degrees: no border shows.
float Middle(int2 p) {
    float away = length(float2(p) + 0.5 - float2(sourceStart + middleX, middleY)) * middleScale;
    return middleScale > 0.0 ? 1.5 - 0.5 * smoothstep(0.27, 0.58, away) : 1.0;
}
float3 Linearize(float3 value) {
    return lerp(value / 12.92, pow(abs((value + 0.055) / 1.055), 2.4), step(0.04045, value));
}
float3 DecodePq(float3 encoded) {
    // BT.2100 PQ EOTF. The result is absolute luminance in cd/m2.
    const float m1 = 2610.0 / 16384.0, m2 = 2523.0 / 32.0;
    const float c1 = 3424.0 / 4096.0, c2 = 2413.0 / 128.0, c3 = 2392.0 / 128.0;
    float3 p = pow(abs(encoded), 1.0 / m2);
    return 10000.0 * pow(abs(max(p - c1, 0.0) / (c2 - c3 * p)), 1.0 / m1);
}
float3 Transfer(float3 color) {
    // One transfer for the whole draw. Without a branch the compiler evaluates both curves for every texel.
    [branch] if (decode == 2) color = DecodePq(color);
    else [branch] if (decode == 1) color = Linearize(color);
    return color;
}
float3 ReadTexel(int2 coordinate) {
    return Transfer(sourceImage.Load(int3(coordinate, 0)).rgb);
}
// One place between texels, in source space, held inside this eye.
float3 Between(float2 place) {
    place = clamp(place, float2(sourceStart, 0) + 0.5, float2(sourceStart + eyeWidth, sourceHeight) - 0.5);
    return sourceImage.SampleLevel(linearClamp, place / float2(imageWidth, sourceHeight), 0).rgb;
}
// At night a thin bright line (a lamp, a post, a sign) comes out of the game in steps. Where something bright stands beside the
// dark and all around it is dark too, take the mean along the line, never across it: the short form of FXAA. By day a dark hand
// stands before bright ground, the wider ring is bright, and nothing here changes. `amount` is 0 for every other pixel.
float3 AlongLine(int2 p, float3 center, float lower, float contrast, out float amount) {
    const float3 w = float3(0.25, 0.625, 0.125);
    const float2 at = float2(p) + 0.5;
    float ring = 0.0;
    [unroll] for (int i = 0; i < 4; ++i) {
        const float2 straight = i < 2 ? float2(i ? 9 : -9, 0) : float2(0, i == 2 ? -9 : 9);
        const float2 corner = float2(i & 1 ? 9 : -9, i & 2 ? 9 : -9);
        ring += dot(Between(at + straight) + Between(at + corner), w) / 8.0;
    }
    amount = saturate((contrast - 0.12) * 8.0) * saturate((0.30 - lower) * 12.0) * saturate((0.22 - ring) * 12.0);
    float nw = dot(Between(at + float2(-1, -1)), w), ne = dot(Between(at + float2(1, -1)), w);
    float sw = dot(Between(at + float2(-1, 1)), w), se = dot(Between(at + float2(1, 1)), w);
    float2 way = float2((sw + se) - (nw + ne), (nw + sw) - (ne + se));
    way = clamp(way / (min(abs(way.x), abs(way.y)) + max((nw + ne + sw + se) / 32.0, 1.0 / 128.0)), -8.0, 8.0);
    float3 close = 0.5 * (Between(at - way / 6.0) + Between(at + way / 6.0));
    float3 wide = 0.5 * close + 0.25 * (Between(at - way * 0.5) + Between(at + way * 0.5));
    // A far sample that found something else than this line is left out.
    float light = dot(wide, w), own = dot(center, w);
    float least = min(own, min(min(nw, ne), min(sw, se))), most = max(own, max(max(nw, ne), max(sw, se)));
    return light < least || light > most ? close : wide;
}
// Give back what the headset's own stretch of the picture takes away: about a fifth of the slope of an edge. The step stays
// between the darkest and the brightest of the four neighbours, with a small room past them for fine texture, so a hard outline
// gets steeper and never a halo. A lone speck gets half the gain of a line or an edge. In source space: PQ and sRGB are decoded
// only once. The four loads stay within this eye, at the seam too. Dark floor noise and clipped highlights are left alone.
float3 EyeDetail(int2 p, float3 center, bool pq) {
    int2 lo = max(p - 1, int2(sourceStart, 0));
    int2 hi = min(p + 1, int2(sourceStart + eyeWidth - 1, sourceHeight - 1));
    const float3 w = float3(0.25, 0.625, 0.125);
    float4 taps = float4(dot(sourceImage.Load(int3(lo.x, p.y, 0)).rgb, w),
                         dot(sourceImage.Load(int3(hi.x, p.y, 0)).rgb, w),
                         dot(sourceImage.Load(int3(p.x, lo.y, 0)).rgb, w),
                         dot(sourceImage.Load(int3(p.x, hi.y, 0)).rgb, w));
    float luma = dot(center, w);
    float lower = min(luma, min(min(taps.x, taps.y), min(taps.z, taps.w)));
    float upper = max(luma, max(max(taps.x, taps.y), max(taps.z, taps.w)));
    float contrast = upper - lower;
    float detail = luma - dot(taps, float4(0.25, 0.25, 0.25, 0.25));
    float alone = saturate(abs(detail) / max(contrast, 0.0001));
    float strength = saturate(contrast * 200.0) * saturate((luma - 0.025) * 10.0) * saturate((0.995 - luma) * 10.0);
    float middle = Middle(p);
    float room = min(0.3 * contrast, (pq ? 0.007 : 0.018) * middle);
    float sharp = clamp(luma + detail * (detailGain * middle * strength * (1.0 - 0.5 * alone)), lower - room, upper + room);
    // Limit the common multiplier before any channel can clip and change the source channel ratios.
    float peak = max(center.r, max(center.g, center.b));
    float scale = 1.0 + (sharp - luma) / max(luma, 0.05);
    float3 crisp = saturate(center * min(scale, rcp(max(peak, 0.0001))));
    [branch] if (!pq && contrast > 0.12 && lower < 0.30) {
        float amount;
        float3 smooth = AlongLine(p, center, lower, contrast, amount);
        crisp = lerp(crisp, smooth, amount);
    }
    return crisp;
}
float3 ToneMap(float3 nits) {
    // Use the BT.2408 HDR reference white (203 cd/m2). Keep shadows linear and roll highlights toward SDR white.
    float light = dot(nits, float3(0.2627, 0.6780, 0.0593)) / 203.0;
    const float knee = 0.75;
    float mapped = light <= knee ? light : 1.0 - (1.0 - knee) / (1.0 + (light - knee) / (1.0 - knee));
    // Preserve terrain midtones up to 118 cd/m2. Ramp the stereo adjustment to
    // full strength at the knee so brighter snow keeps the same separation.
    if (imageWidth == 2 * eyeWidth) {
        float shoulder = smoothstep(0.58, knee, mapped);
        mapped *= 1.0 - 0.18 * shoulder * (1.0 - mapped);
    }
    float3 rgb709 = mul(float3x3(1.660491, -0.587641, -0.072850,
                                -0.124550, 1.132900, -0.008349,
                                -0.018151, -0.100579, 1.118730), nits / 203.0);
    float3 sdr = rgb709 * (mapped / max(light, 0.000001));
    // Bring out-of-gamut colors toward equal-luminance gray instead of clipping each channel separately.
    float low = min(sdr.r, min(sdr.g, sdr.b)), high = max(sdr.r, max(sdr.g, sdr.b));
    float gain = 1.0;
    if (low < 0.0) gain = min(gain, mapped / (mapped - low));
    if (high > 1.0) gain = min(gain, (1.0 - mapped) / (high - mapped));
    return saturate(mapped + (sdr - mapped) * gain);
}
float3 FilterEncoded(float2 centredPixel) {
    // R10 supports only a typed UNORM view. Decode neighboring texels before interpolating them.
    float2 aligned = centredPixel - 0.5;
    int2 first = int2(floor(aligned));
    int2 last = min(first + 1, int2(sourceStart + eyeWidth - 1, sourceHeight - 1));
    float2 fraction = frac(aligned);
    float3 top = lerp(ReadTexel(first), ReadTexel(int2(last.x, first.y)), fraction.x);
    float3 bottom = lerp(ReadTexel(int2(first.x, last.y)), ReadTexel(last), fraction.x);
    return lerp(top, bottom, fraction.y);
}
// Past the edge of the picture, `at` in its pixels: it folds back there, softer the farther out, so the edge keeps its colours.
float3 Beyond(float2 at) {
    const float2 size = float2(destinationWidth, destinationHeight), scale = float2(eyeWidth, sourceHeight) / size;
    const float2 past = max(max(-at, at - size), 0);
    const float2 inside = at < 0 ? -at : at > size ? 2 * size - at : at;
    const float radius = 1 + 0.06 * max(past.x, past.y);
    float3 sum = 0;
    // The mean of what is stored, decoded once: a curve for each sample cost four times as much, for colours out of the picture.
    [unroll] for (int i = 0; i < 16; ++i) {
        const float2 tap = (inside + radius * ((float2(i, i * 5 % 16) + 0.5) * 2 / 16 - 1)) * scale;
        sum += Between(tap + float2(sourceStart, 0));
    }
    return border > 1.5 ? float3(1, 0, 1) * (decode == 2 ? 203 : 1) : Transfer(sum / 16);
}
float3 ReadPixel(float4 whole) {
    const float4 pixel = float4(whole.xy - origin, whole.zw);
    float3 color;
    [branch] if (any(pixel.xy < 0) || any(pixel.xy >= float2(destinationWidth, destinationHeight))) {
        color = Beyond(pixel.xy);
        [branch] if (decode == 2) color = ToneMap(color);
        return color;
    }
    [branch] if (eyeWidth == destinationWidth && sourceHeight == destinationHeight) {
        // Integer coordinates avoid UV rounding. Whole menus and resampled pictures keep their original filter.
        int2 p = int2(pixel.xy) + int2(sourceStart, 0);
        float3 texel = sourceImage.Load(int3(p, 0)).rgb;
        [branch] if (imageWidth == 2 * eyeWidth && detailGain > 0) texel = EyeDetail(p, texel, decode == 2);
        color = Transfer(texel);
    } else [branch] if (decode != 0 && eyeWidth == 2 * destinationWidth && sourceHeight == destinationHeight) {
        // A flat R10 picture fits one slice at half width. Keep the exact row and average just two decoded columns.
        int2 first = int2(sourceStart + 2 * uint(pixel.x), uint(pixel.y));
        color = 0.5 * (ReadTexel(first) + ReadTexel(first + int2(1, 0)));
    } else {
        float2 size = float2(eyeWidth, sourceHeight);
        float2 inputPixel = pixel.xy / float2(destinationWidth, destinationHeight) * size;
        // Clamp to texel centres within one half. Linear filtering cannot borrow a texel from the other eye.
        inputPixel = clamp(inputPixel, float2(0.5, 0.5), size - 0.5) + float2(sourceStart, 0);
        [branch] if (decode != 0) color = FilterEncoded(inputPixel);
        else color = sourceImage.SampleLevel(linearClamp, inputPixel / float2(imageWidth, sourceHeight), 0).rgb;
    }
    [branch] if (decode == 2) color = ToneMap(color);
    return color;
}
// Exact stereo sRGB with detail enabled. No resampling, alternative transfers or tone map.
float4 ReadSrgbDetail(float4 pixel : SV_Position) : SV_Target {
    int2 p = int2(pixel.xy - origin) + int2(sourceStart, 0);
    float3 center = sourceImage.Load(int3(p, 0)).rgb;
    return float4(Linearize(EyeDetail(p, center, false)) * brightness, 1);
}
float4 ReadEye(float4 pixel : SV_Position) : SV_Target {
    return float4(ReadPixel(pixel) * brightness, 1);
}
