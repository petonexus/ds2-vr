// What goes with a hand that turns: along the hand's own way from n-1 to n, as his controller had it. A hand that turns over does so by 48 degrees from one
// pair to the next. On straight lines its fingers came out thin, with their edges in pieces, and dots of the ground between them (SEEN 25 December).
#include "warp_views.hlsl"

// How far each hand was in n-1 from where n has it (body), and how it was turned, from n back to there (radians about an axis). 0: not known. Only for
// the passes that make a picture: the field has the camera in the same numbers.
static const float3 handWay[2] = {float3(cam[0].w, cam[1].xy), float3(cam[1].zw, cam[2].x)}, handTurn[2] = {cam[2].yzw, float3(mvScale, invZ1)};
static const float kHand = 0.25;      // metres from the grip: the glove, and what is in it
static const float kWrist = 0.065;    // metres from the grip toward the arm: there the sleeve begins, which turns less than the hand (the wrist is at 0.08)
static const float kArm = 1 / 1.2;    // 1/distance: no hand is further away

// Where the fingers of hand k point in n (Fingers in frame_warp.cpp). 0: not known.
float3 FingersOf(int k)
{
    const uint v = uint(drawn[k]);
    [branch] if (v == 0) return 0;
    const float2 at = float2((v - 1) & 2047, (v - 1) >> 11 & 2047) / 1023 - 1;
    return float3(at, ((v - 1) >> 22 ? -1 : 1) * sqrt(saturate(1 - dot(at, at))));
}
float3 PointAt(float2 p, float iz)
{
    const float2 uv = (p + 0.5) / ext;
    return float3(lerp(tanCur.x, tanCur.y, uv.x), lerp(tanCur.w, tanCur.z, uv.y), -1) / iz;
}
float2 SeenAt(float3 at)
{
    return (at.xy / max(-at.z, 0.02) - float2(tanCur.x, tanCur.w)) / float2(tanCur.y - tanCur.x, tanCur.z - tanCur.w) * ext - 0.5;
}
// Where a point that goes with hand k is at `to`, when it is there at `from`.
float3 WithHand(int k, float3 at, float from, float to)
{
    const float3 arm = at - body[k].xyz - (1 - from) * handWay[k], by = handTurn[k] * (from - to);
    const float turn = length(by);
    const float3 axis = by / max(turn, 1e-6);
    return body[k].xyz + (1 - to) * handWay[k] + arm * cos(turn) + cross(axis, arm) * sin(turn) + axis * dot(axis, arm) * (1 - cos(turn));
}
// Which hand a point is at, that is there at `when`. -1: neither, or nobody knows how it went, or it is on the sleeve: with the hand's whole turn a cuff
// came off its arm (SEEN 26 December).
int HandAt(float3 at, float when)
{
    [branch] if (at.z < -1 / kArm) return -1;
    const float2 off = float2(length(at - body[0].xyz - (1 - when) * handWay[0]), length(at - body[1].xyz - (1 - when) * handWay[1]));
    const int k = off.y < off.x;
    [branch] if (off[k] >= kHand || !(any(handWay[k] != 0) || any(handTurn[k] != 0))) return -1;
    return dot(WithHand(k, at, when, 1) - body[k].xyz, FingersOf(k)) >= -kWrist ? k : -1;
}
// Whether a motion v that is `off` from the hand's own is still the hand's: a finger bends a little. The game may also hold the hand in another way
// than he does, and then all of it goes as it went without this.
bool OfHand(float2 off, float2 v) { return dot(off, off) <= max(1.5 * 1.5, 0.0625 * dot(v, v)); }

// Where a point that is at in_ in n and moved by v is at f (p), and what Land keeps of it. from: 1 for a texel of n, 0 for one of n-1; iz: its 1/distance
// there. Both ends stay where they are. 0: it goes with no hand.
float2 ByHand(float2 in_, float2 v, float iz, float from, out float2 p)
{
    p = in_;
    [branch] if (iz < kArm || f > 1) return 0;
    const float2 here = from > 0.5 ? in_ : in_ - v, there = from > 0.5 ? in_ - v : in_;
    const float3 at = PointAt(here, iz);
    const int k = HandAt(at, from);
    [branch] if (k < 0) return 0;
    const float2 off = there - SeenAt(WithHand(k, at, from, 1 - from));
    [branch] if (!OfHand(off, v)) return 0;
    const float3 now = WithHand(k, at, from, f);
    p = SeenAt(now) + abs(f - from) * off;
    return float2(1 / max(-now.z, 0.02), length(handTurn[k]));
}
