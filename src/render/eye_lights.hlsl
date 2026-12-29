// Colour history for fixed detail and projected light in the reconstructed eye. Included by eye_build.
static const uint kSteadyDetail=512;  // on source 0, use this eye's own fine detail on the same surface
static const uint kFixedLight=kSteadyDetail|1;  // source 1, fixed to the world across both views of each eye
float LightLevel(float3 c) { return dot(c,float3(.25,.5,.25)); }
// The panel may report motion even under a light which stands still before it. Require two views from
// each eye: one keeps seeing light of the same hue at this place, the other keeps seeing the same dark
// background. A moving sign, a change of colour or a flash must still follow the drawn picture.
// A projected stroke can brighten until two channels clip. Its RGB direction then
// changes even though the same two channels still lead. Compare the fraction of
// the available light in each channel. Remove coverage before checking a white
// lift with clipping. A new flash, a neutral patch or another hue is not a match.
bool LightPeak(uint lit, float2 at, float3 light, float3 was, float3 shade) {
    if (any(shade>.55)) return false;
    const float3 room=1-shade, x=light/room, y=was/room;
    const float a=max(x.r,max(x.g,x.b)), b=max(y.r,max(y.g,y.b));
    if (min(a,b)<.38) return false;
    const float3 u=x/a, v=y/b;
    const float m=min(u.r,min(u.g,u.b)), n=min(v.r,min(v.g,v.b));
    const float dim=min(m,n), peak=max(m,n);
    if (dim<.18 || dim>.60 || peak<.72 || peak>.95) return false;
    const float3 tint=m<n ? u : v, gleam=m<n ? v : u;
    // Two strong channels of the same tint must survive the pulse, and its
    // third channel must still be distinct at the crest.
    if ((tint.r+tint.g+tint.b)-dim<=1.88 || any(abs(saturate(tint+(peak-dim))-gleam)>=.055)) return false;
    [branch] if (max(a,b)>=.75) return true;
    // Both samples can straddle the edge. Keep the same minimum light, but
    // allow its strongest contributor in the older sample to prove it.
    // That texel alone over the same wall must explain the measured colour.
    const float2 p=at*float2(W,H), f=1-abs(frac(p)-.5);
    const float weight=f.x*f.y;
    [branch] if (weight<.5 || b+.02<weight*.75) return false;
    const float3 texel=(Dot(lit,int2(p))-shade)/room;
    return max(texel.r,max(texel.g,texel.b))>=.75 && all(abs(y-weight*texel)<.02);
}
bool SameLight(uint lit, float2 u, float3 light, float3 shade) {
    const float3 was=Pics.SampleLevel(Smooth,float3(u,src[lit].more.y),0).rgb-shade;
    const float power=dot(light,light), a=dot(light,was), b=dot(was,was);
    if (any(was<-.035) || LightLevel(was)<=.09 || a<=.45*power || a>=2.3*power) return false;
    [branch] if (a*a>.94*power*b) return true;
    return LightPeak(lit,u,light,was,shade);
}
// A second projected stroke can cross the first at the wall disparity. A lean moves
// BOTH colours against the wall. Check the two older views at a common fraction of
// the distance towards their respective cameras, never at independent neighbours.
bool CrossedLight(float3 q, bool here, float3 base, float3 light, uint lit, float2 there, uint dim, float2 wall) {
    if (LightLevel(light)<.25 || src[1].p.w>=0 || min(src[2].p.w,src[3].p.w)<-.15) return false;
    float2 a,b;
    if (!Uv(src[dim].s,Eye(src[dim],lerp(src[here ? 1 : 0].p.xyz,q,.25)),a) ||
        !Uv(src[lit].s,Eye(src[lit],lerp(src[here ? 0 : 1].p.xyz,q,.25)),b)) return false;
    const float2 d=a-wall, l=b-there, size=float2(W,H);
    const float2 reach=float2(length(d*size),length(l*size));
    if (min(reach.x,reach.y)<=1) return false;
    const float steps=max(3.,max(reach.x,reach.y));
    [loop] for (int i=1;i<=3;++i) {
        const float2 u=wall+d*(i/steps), v=there+l*(i/steps);
        if (!In(u) || !In(v)) continue;
        const float3 shade=Pics.SampleLevel(Smooth,float3(u,src[dim].more.y),0).rgb;
        if (all(abs(shade-base)<.04) && SameLight(lit,v,light,shade)) return true;
    }
    return false;
}
bool FixedLight(float3 q, float3 is, float3 mine, uint lit, float2 there, uint dim, float2 wall) {
    const bool here=LightLevel(is)>LightLevel(mine);
    const float3 base=here ? mine : is, light=(here ? is : mine)-base;
    // The coloured outline can have less luminance than its bright centre.
    // Keep the same floor for neutral changes on the wall.
    const float strength=LightLevel(light), top=max(light.r,max(light.g,light.b));
    if ((strength<.12 && (strength<.10 || top<.20)) || any(light<-.035)) return false;
    // A second coloured stroke may itself be brighter than a dark wall.
    // Require a stronger light above it in all channels. Check both
    // strokes at their centres first, then only at a common depth.
    const bool outline=LightLevel(base)>.38;
    [branch] if (outline) {
        const float high=max(base.r,max(base.g,base.b)), low=min(base.r,min(base.g,base.b));
        if (high>.55 || high-low<.15 || strength<.30 || any(light<.08) ||
            src[1].p.w>=0 || min(src[2].p.w,src[3].p.w)<-.15) return false;
    }
    const float3 shade=Pics.SampleLevel(Smooth,float3(wall,src[dim].more.y),0).rgb;
    [branch] if (outline) {
        [branch] if (all(abs(shade-base)<=.04)) {
            if (SameLight(lit,there,light,shade)) return true;
        }
        return CrossedLight(q,here,base,light,lit,there,dim,wall);
    }
    [branch] if (any(abs(shade-base)>.065)) return CrossedLight(q,here,base,light,lit,there,dim,wall);
    // The projected centre first. A fractional edge can straddle the next pixel even on a fixed stroke.
    [loop] for (int i=0;i<5;++i) {
        const float2 u=there+(i==0 ? int2(0,0) : kWays[max(i-1,0)])/float2(W,H);
        if (SameLight(lit,u,light,shade)) return true;
    }
    // A lean puts a suspended stroke farther across its own earlier picture than the wall.
    // Only along that line, up to one quarter of the distance to the wall and at most three pixels.
    const float3 closer=lerp(src[here ? 0 : 1].p.xyz,q,.25);
    float2 previous; if (!Uv(src[lit].s,Eye(src[lit],closer),previous)) return false;
    const float2 offset=previous-there;
    const float distance_=length(offset*float2(W,H));
    if (distance_<=1) return false;
    const float2 step=offset/max(3.,distance_);
    [loop] for (int j=1;j<=3;++j) {
        const float2 candidate=there+step*j;
        if (In(candidate) && SameLight(lit,candidate,light,shade)) return true;
    }
    return false;
}
// A repeating print can travel a whole pitch between draws of the same eye.
// If both colours follow the surface across the shorter interval between
// opposite eyes, take the current print, even where each eye saw it twice.
bool MovingPrint(float3 q, float3 step, float2 own, float3 is, float3 mine) {
    const float3 back=step*src[1].p.w;
    float2 a,b;
    if (!Uv(src[1].s,Eye(src[1],q+back),a) || !In(a) || all(abs((a-own)*float2(W,H))<1)) return false;
    const float3 then=Pics.SampleLevel(Smooth,float3(a,src[1].more.y),0).rgb;
    [branch] if (any(abs(then-is)>.04)) return false;
    if (!Uv(src[0].s,Eye(src[0],q-back),b) || !In(b)) return false;
    const float3 now=Pics.SampleLevel(Smooth,float3(b,src[0].more.y),0).rgb;
    return all(abs(now-mine)<.04);
}
// The first draw after a change of pose can be the only one to have moved.
// Keep both rays: the target of this pixel and the stroke the drawn eye
// sees through this wall point. They must cross in both pairs of draws.
bool SeesStroke(uint n, float3 p, float3 colour, out float2 u) {
    if (!Uv(src[n].s,Eye(src[n],p),u) || !In(u)) return false;
    return all(abs(Pics.SampleLevel(Smooth,float3(u,src[n].more.y),0).rgb-colour)<=.065);
}
bool TurnStroke(float3 q, float k, float3 is, out float2 at, out float layer) {
    at=0; layer=1;
    if (src[1].p.w>=0 || min(src[2].p.w,src[3].p.w)<-.15 || src[2].more.w!=0 || src[3].more.w==0 ||
        LightLevel(is)<.35) return false;
    const float3 now=src[0].p.xyz-src[2].p.xyz, prior=src[1].p.xyz-src[3].p.xyz;
    const float change=dot(now,now);
    if (change<=1e-6 || dot(prior,prior)>.125*change || dot(to.p.xyz-src[1].p.xyz,now)<.5*change) return false;
    // Use the displacement of the head centre. The two eyes rotate in
    // opposite arcs and an eye alone can overstate or understate this step.
    const float3 right=float3(src[1].a.x,src[1].b.x,src[1].c.x);
    const float arm=(eye ? .5 : -.5)*length(src[0].p.xyz-to.p.xyz);
    const float3 centre=(src[0].p.xyz+to.p.xyz)*.5;
    const float3 step=centre-src[1].p.xyz-arm*right;
    const float reach=length(step)*(3*k*W)/(to.s.y-to.s.x);
    if (reach<=1) return false;
    // Intersect both rays with one plane facing the previous pair.
    // After yaw the two eyes have different distances to that plane.
    const float3 normal=float3(src[1].a.z,src[1].b.z,src[1].c.z);
    const float z=dot(q-centre,normal), armZ=dot(to.p.xyz-centre,normal);
    if (-z<=4*abs(armZ)) return false;
    const float2 scale=z/(z+float2(-armZ,armZ));
    // At one quarter of the wall distance there are three extra units
    // of disparity. Check that endpoint even if it is beyond three pixels.
    [loop] for (int i=0;i<4;++i) {
        if (i>=reach) break;
        const float part=i==0 ? .25 : rcp(1+3*i/reach);
        const float2 along=1-(1-part)*scale;
        const float3 a=lerp(to.p.xyz,q,along.x), b=lerp(src[0].p.xyz,q,along.y);
        float2 u,v;
        if (!Uv(src[0].s,Eye(src[0],a),u) || !In(u)) continue;
        const float3 seen=Pics.SampleLevel(Smooth,float3(u,src[0].more.y),0).rgb;
        const float3 base=min(seen,is), light=abs(seen-is);
        const float high=max(base.r,max(base.g,base.b)), low=min(base.r,min(base.g,base.b));
        if (high>.55 || high-low<.15 || LightLevel(base)<.35 || abs(LightLevel(seen-is))<.30 ||
            any(light<.08) || (!all(seen>is) && !all(seen<is))) continue;
        [branch] if (!SeesStroke(1,b,is,v)) continue;
        [branch] if (!SeesStroke(1,a,seen,u)) continue;
        [branch] if (!SeesStroke(2,b,is,v)) continue;
        [branch] if (!SeesStroke(3,a,seen,v)) continue;
        // Sampling the previous eye on the wall here would lose the edge
        // again, even with a valid match at the depth of the stroke.
        at=u; layer=along.x;
        return true;
    }
    return false;
}
bool Mine(float2 u, inout Found pick, out bool steady, out float layer) {
    steady=false; layer=1;
    if (to.more.w==0 || pick.from || pick.good!=2 || pick.k>.875 || count<4) return false;
    // Across a sloping display the far end of one word can fall on a nearer patch of wall.
    // In this strip accept only a confirmed light, never an ordinary surface or an old view.
    const bool display=pick.k>.7;
    if (display && (src[1].p.w>=0 || min(src[2].p.w,src[3].p.w)<-.15)) return false;
    const float3 step=Still(Steps[Hold(Old(0)+pick.at,n1)]);
    const bool moves=any(step!=0);
    const bool panel=pick.k>=.02 && !pick.bare && !pick.rim && !pick.beside && src[0].more.x==0 && src[1].more.x==0 && src[1].p.w>=-.05;
    if ((moves || display) && !panel) return false;
    const float3 q=World(to,Ray(to.s,u)/pick.k); float2 su, older; uint at, other;
    if (!Shows(1,q,su,at)) return false;
    const bool motion=display || moves || (Way2[Hold(at,n2)].y>>16)!=0;
    if (motion && !panel) return false;
    // Test the colours at the projected positions. Two nearest texels can agree on the wall while Take also sees the edge
    // of a bright stroke. That left a faint second stroke at the wall's disparity. Take still supplies the full detail.
    const float3 is=Pics.SampleLevel(Smooth,float3(pick.su,src[0].more.y),0).rgb;
    const float3 mine=Pics.SampleLevel(Smooth,float3(su,src[1].more.y),0).rgb;
    // If the wall already matches as closely as a stroke must, keep it.
    // A repeating print can also match on both rays at a nearer depth.
    [branch] if (panel && motion && any(abs(mine-is)>.065)) {
        float2 stroke;
        [branch] if (TurnStroke(q,pick.k,is,stroke,layer)) {
            [branch] if (moves) {
                if (MovingPrint(q,step,su,is,mine)) return false;
            }
            steady=true; pick.from=1; pick.at=at; pick.su=stroke; return true;
        }
    }
    if (motion && abs(LightLevel(is-mine))<.10) return false;
    if (all(abs(mine-is)<.012)) {
        // The small pictures agree, but shifting the larger map by a fraction of a sample can dull a fine pattern on alternate pairs.
        // Use this eye's own map only while the surface and its projection hold still, with recent, known motion in both eyes.
        steady=pick.k>=.02 && src[0].more.x==0 && src[1].more.x==0 && src[1].p.w>=-.05 && all(abs((su-u)*float2(W,H))<.125);
        return false;
    }
    bool now_=false, then_=false; uint lit=0, dim=0; float2 there=0, wall=0;
    [loop] for (uint n=2;n<4;++n) {
        if (!Shows(n,q,older,other)) return false;
        const bool own=src[n].more.w!=0;
        if (own==(LightLevel(mine)>LightLevel(is))) { lit=n; there=older; } else { dim=n; wall=older; }
        [branch] if (!motion) { if (own) then_=Has(n,older,mine,is); else now_=Has(n,older,is,mine); }
    }
    [branch] if (!now_ || !then_) {
        if (!panel || !lit || !dim) return false;
        if (!FixedLight(q,is,mine,lit,there,dim,wall)) return false;
        [branch] if (moves) {
            if (MovingPrint(q,step,su,is,mine)) return false;
        }
        steady=LightLevel(mine)>LightLevel(is);
    }
    // A sunlit gap can visit one point on alternate draws. Require both colours to follow the camera and the gap to persist.
    const float3 ride=to.p.xyz-src[1].p.xyz, past=src[1].p.xyz-src[3].p.xyz;
    [branch] if (!motion && panel && pick.k>.125 && pick.k<.667 && all(mine-is>.15) && src[1].more.w!=0 && src[3].more.w!=0 &&
        src[1].p.w<0 && src[3].p.w>=-.125 && src[3].p.w<src[1].p.w && dot(ride,ride)>.0025 && dot(ride,past)>0) {
        const float3 gain=is/mine; float2 a,b,c;
        if (max(gain.r,max(gain.g,gain.b))<=1.45*min(gain.r,min(gain.g,gain.b)) &&
            Shows(1,q-ride,a,other) && Shows(0,q+ride,b,other) && Shows(3,q-past,c,other) &&
            all(abs(Pics.SampleLevel(Smooth,float3(a,src[1].more.y),0).rgb-is)<.08) &&
            all(abs(Pics.SampleLevel(Smooth,float3(b,src[0].more.y),0).rgb-mine)<.08) &&
            all(abs(Pics.SampleLevel(Smooth,float3(c,src[3].more.y),0).rgb-mine)<.08)) { steady=false; return false; }
    }
    pick.from=1; pick.at=at; pick.su=su; return true;
}
