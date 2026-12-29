// Convex, chamfered magazine in local metres. Generate just its faces, without a vertex upload or a depth target.
cbuffer Model : register(b0) {
    float4 center;  // eye space, w = spare
    float4 rotation;
    float4 lens;
    float3 extent;
    float bare;  // 1: the detail of the dense middle stays off it (dense_eyes.hlsl)
    float3 keyLight;
};

struct Surface {
    float4 position : SV_Position;
    float3 local : TEXCOORD0;
    nointerpolation float3 normal : TEXCOORD1;
};

float2 Corner(uint i) {
    const float2 corners[8] = {{-.68,-1},{.68,-1},{1,-.84},{1,.84},{.68,1},{-.68,1},{-1,.84},{-1,-.84}};
    return corners[i & 7];
}

float3 Ring(uint side, uint row) {
    const float heights[4] = {-1, -.93, .89, 1};
    const float2 sizes[4] = {{.88,.96},{1,1},{.97,.96},{.76,.86}};
    float2 p = Corner(side) * sizes[row];
    return float3(p.x, heights[row], p.y);
}

Surface Shape(uint id : SV_VertexID) {
    float3 vertex, normal;
    if (id < 144) {
        uint row = id / 48, side = (id / 6) & 7;
        const uint2 corners[6] = {{0,0},{0,1},{1,1},{0,0},{1,1},{1,0}};
        uint2 offset = corners[id % 6];
        vertex = Ring(side + offset.x, row + offset.y);
        float3 a = Ring(side, row);
        normal = normalize(cross((Ring(side, row + 1) - a) * extent, (Ring(side + 1, row) - a) * extent));
    } else {
        bool top = id >= 168;
        uint side = ((id - 144) / 3) & 7;
        normal = float3(0, top ? 1 : -1, 0);
        vertex = id % 3 == 0 ? normal : Ring(side + (id % 3 == (top ? 1 : 2) ? 1 : 0), top ? 3 : 0);
    }
    float3 p = vertex * extent;
    p += 2 * cross(rotation.xyz, cross(rotation.xyz, p) + rotation.w * p);
    p += center.xyz;
    Surface output;
    output.position = float4(p.xy * lens.xy + p.z * lens.zw, -p.z - .035, -p.z);
    output.local = vertex;
    output.normal = normal;
    return output;
}

float4 Finish(Surface input) : SV_Target {
    float3 p = input.local, n = input.normal;
    float light = (.46 + .76 * saturate(dot(n, keyLight))) * (1 + .16 * p.y);
    float3 metal = float3(.072, .093, .115);
    bool fresh = center.w > .5;
    if (n.y > .99) {
        // Recessed follower on the empty. Rounded brass shoulder and dark rim on the spare.
        metal *= .28 + .13 * p.x;
        if (abs(p.x) > .57 || abs(p.z) > .74) metal = float3(.22,.25,.28);
        else if (fresh && abs(p.x) < .46 - .54 * max(0, -p.z - .35)) {
            float highlight = saturate(1 - abs(p.x + .14) * 3);
            metal = float3(.63,.31,.061) * (.5 + .8 * highlight) + .22 * highlight * highlight;
            if (p.z < -.34) metal *= float3(.84,.48,.42);
            if (abs(p.z - .59) < .035) metal *= .42;
        }
    } else if (p.y < -.65) {
        metal *= p.y < -.92 || (!fresh && p.y >= -.77) ? .92 : .32;
        // A wider inlay with a dark margin stays distinct against bright ground at arm's length.
        if (fresh && p.y > -.87 && p.y < -.69) {
            metal = float3(.024,.53,.56);
            light = max(.60, light);
        }
    } else if (p.y > .76) {
        metal *= p.y < .82 ? .36 : 1.6;
    } else if (abs(n.x) > .96) {
        // Recessed side channels and witness holes.
        float channel = abs(abs(p.z) - .43) + 1.7 * max(0, abs(p.y) - .52);
        if (channel < .14) metal *= channel > .1 ? 1.55 : .4 + .22 * channel * 10;
        float2 hole = float2(p.z, (frac(p.y * 3.6 + .5) - .5) * 2);
        if (abs(p.y) < .64 && dot(hole,hole) < .017) {
            metal = dot(hole,hole) < .011 ? (fresh ? float3(.56,.29,.044) : .009) : metal * .32;
        }
    } else if (abs(n.z) > .95) {
        if (abs(p.x) < .43 && abs(p.y) < .63) metal *= frac(p.y * 12) < .25 ? .48 : 1.1;
    } else metal *= 1.55;
    float edge = max(abs(p.x), abs(p.z));
    float rim = saturate((edge - .949) * 18) * saturate((abs(p.y) - .67) * 10);
    return float4(metal * light * (1 + .26 * rim), 1 - bare);
}
