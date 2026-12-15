#include "GarmentPatterns.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <numeric>

namespace lv::detail {
float GradedRadius(float bodyRadius,float width,float ease) {
    const float delta = (bodyRadius+ease)*(width-1);
    return bodyRadius + (delta >= 0 ? ease+delta : std::max(.005f,ease*std::exp(delta/ease)));
}

namespace {
constexpr float Pi = std::numbers::pi_v<float>;
constexpr unsigned Sides = 32;
using Ring = std::vector<std::uint32_t>;
using Color = std::array<float, 4>;
constexpr Color White{.94f,.94f,.91f,1}, Black{.08f,.085f,.095f,1}, Denim{.22f,.37f,.52f,1},
                Slate{.36f,.42f,.51f,1}, Sole{.79f,.78f,.73f,1}, Gold{.81f,.59f,.29f,1},
                Fleece{.43f,.57f,.50f,1}, FleeceRib{.33f,.46f,.39f,1}, Blush{.72f,.42f,.36f,1},
                Oxford{.61f,.71f,.82f,1}, Plum{.48f,.32f,.41f,1}, Charcoal{.24f,.30f,.34f,1},
                Navy{.23f,.32f,.47f,1}, Burgundy{.42f,.19f,.22f,1}, Leather{.48f,.27f,.16f,1};

Vec3 Point(const Vertex& v) { return {v.Position[0],v.Position[1],v.Position[2]}; }
Vec3 Add(Vec3 a, Vec3 b) { return {a.X+b.X,a.Y+b.Y,a.Z+b.Z}; }
Vec3 Sub(Vec3 a, Vec3 b) { return {a.X-b.X,a.Y-b.Y,a.Z-b.Z}; }
Vec3 Scale(Vec3 v, float s) { return {v.X*s,v.Y*s,v.Z*s}; }
Vec3 Cross(Vec3 a, Vec3 b) { return {a.Y*b.Z-a.Z*b.Y,a.Z*b.X-a.X*b.Z,a.X*b.Y-a.Y*b.X}; }
float Dot(Vec3 a, Vec3 b) { return a.X*b.X+a.Y*b.Y+a.Z*b.Z; }
Vec3 Unit(Vec3 v) {
    const auto length = std::hypot(v.X,v.Y,v.Z);
    return length > 1e-10f ? Scale(v,1/length) : Vec3{0,1,0};
}

float Smooth(float a,float b,float value) {
    const auto t = std::clamp((value-a)/(b-a),0.f,1.f);
    return t*t*(3-2*t);
}

float Bump(float x) { return std::exp(-x*x); }

Color Tint(Color color,float amount) {
    for (std::size_t i = 0; i < 3; ++i) { color[i] = std::clamp(color[i]*amount,0.f,1.f); }
    return color;
}

struct PatternBuilder {
    GarmentPattern Result;
    std::uint32_t VertexAt(Vec3 p, Color color, float u = 0, float v = 0) {
        auto& vertices = Result.Mesh.Vertices;
        vertices.push_back({{p.X,p.Y,p.Z},{0,1,0},color,{u,v}});
        return static_cast<std::uint32_t>(vertices.size()-1);
    }
    Vec3 Read(std::uint32_t i) const { return Point(Result.Mesh.Vertices[i]); }
    void Pin(const Ring& ring) { Result.Pins.insert(Result.Pins.end(),ring.begin(),ring.end()); }
    void Tri(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        Result.Mesh.Indices.insert(Result.Mesh.Indices.end(),{a,b,c});
    }
    void Bridge(const Ring& top, const Ring& bottom, unsigned first = 0, unsigned last = UINT32_MAX) {
        const auto n = static_cast<unsigned>(top.size());
        for (unsigned i = first; i < std::min(n,last); ++i) {
            const auto j = (i+1)%n;
            Tri(top[i],bottom[i],top[j]);
            Tri(top[j],bottom[i],bottom[j]);
        }
    }
    template<class Sample>
    Ring SampleRing(unsigned count, Color color, float v, Sample sample) {
        Ring ring;
        ring.reserve(count);
        for (unsigned i = 0; i < count; ++i) {
            const float u = float(i)/count;
            ring.push_back(VertexAt(sample(2*Pi*u,i),color,u,v));
        }
        return ring;
    }
    Ring Oval(GarmentSection s,float y,Color color,unsigned n = Sides) {
        return SampleRing(n,color,y,[=](float a,unsigned) {
            return Vec3{s.X+s.Width*std::sin(a),y,s.Z+s.Depth*std::cos(a)};
        });
    }
    void Cap(const Ring& ring, Vec3 p, Color color, bool top) {
        const auto c = VertexAt(p,color);
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const auto j = (i+1)%ring.size();
            if (top) { Tri(c,ring[i],ring[j]); }
            else { Tri(c,ring[j],ring[i]); }
        }
    }
    void Tube(std::span<const Vec3> curve, float radius, Color color, bool pin = false) {
        Ring previous;
        for (std::size_t i = 0; i < curve.size(); ++i) {
            const auto tangent = Unit(Sub(curve[std::min(i+1,curve.size()-1)],curve[i ? i-1 : i]));
            const auto across = Unit(Cross(tangent,std::abs(tangent.Z) > .9f ? Vec3{0,1,0} : Vec3{0,0,1}));
            const auto up = Cross(tangent,across);
            auto ring = SampleRing(8,color,float(i),[=](float a, unsigned) {
                return Add(curve[i],Scale(Add(Scale(across,std::cos(a)),Scale(up,std::sin(a))),radius));
            });
            if (i) { Bridge(previous,ring); }
            if (pin) { Pin(ring); }
            previous = std::move(ring);
        }
    }
    void Solid(Vec3 center, Vec3 half, Color color, float roundness = 1) {
        Ring previous;
        for (int row = 0; row < 7; ++row) {
            const float latitude = Pi*(row+1)/8;
            const float radius = std::pow(std::sin(latitude),roundness);
            const auto shape = [roundness](float x) { return std::copysign(std::pow(std::abs(x),roundness),x); };
            auto ring = SampleRing(20,color,float(row)/6,[=](float a, unsigned) {
                return Vec3{center.X + half.X*radius*shape(std::sin(a)), center.Y + half.Y*shape(std::cos(latitude)),
                    center.Z + half.Z*radius*shape(std::cos(a))};
            });
            if (row == 0) { Cap(ring,{center.X,center.Y+half.Y,center.Z},color,true); }
            else { Bridge(previous,ring); }
            if (row == 6) { Cap(ring,{center.X,center.Y-half.Y,center.Z},color,false); }
            previous = std::move(ring);
        }
    }
};

GarmentSection Expand(GarmentSection s, float width, float ease) {
    s.Width = GradedRadius(s.Width,width,ease);
    s.Depth = GradedRadius(s.Depth,width,ease);
    return s;
}

std::optional<float> SkinDistance(const MeshData& skin, Vec3 start, Vec3 direction, float reach) {
    std::optional<float> closest;
    for (std::size_t i = 0; i < skin.Indices.size(); i += 3) {
        const auto a = Point(skin.Vertices[skin.Indices[i]]);
        const auto ab = Sub(Point(skin.Vertices[skin.Indices[i+1]]),a);
        const auto ac = Sub(Point(skin.Vertices[skin.Indices[i+2]]),a);
        const auto p = Cross(direction,ac);
        const float determinant = Dot(ab,p);
        if (std::abs(determinant) < 1e-9f) { continue; }
        const auto offset = Sub(start,a);
        const float u = Dot(offset,p)/determinant;
        if (u < 0 || u > 1) { continue; }
        const auto q = Cross(offset,ab);
        const float v = Dot(direction,q)/determinant;
        if (v < 0 || u+v > 1) { continue; }
        const float distance = Dot(ac,q)/determinant;
        if (distance >= 0 && distance <= closest.value_or(reach)) { closest = distance; }
    }
    return closest;
}

Vec3 FitRibcage(const GarmentFigure& f,Vec3 point,GarmentSection section,float width,float ease) {
    const float height=(f.Shoulder-point.Y)/f.Height;
    const float chest=Smooth(.028f,.068f,height)*(1-Smooth(.14f,.255f,height));
    if (chest<=0) { return point; }
    const Vec3 center{section.X,point.Y,section.Z};
    const auto offset=Sub(point,center);
    const float radius=std::sqrt(Dot(offset,offset));
    if (radius<.001f) { return point; }
    const auto dir=Scale(offset,1/radius);
    // Preserve the span of cloth across the sternum. Towards the side seam
    // measure the wearer's actual ribs instead of circumscribing the bust.
    const float side=Smooth(.20f,.88f,std::abs(dir.X));
    if (side<=0) { return point; }
    if (const auto hit=SkinDistance(f.BodyMesh,center,dir,radius+.04f*f.Height)) {
        const auto target=Expand({0,0,*hit,*hit},width,ease).Width;
        return Add(point,Scale(dir,std::max(target-radius,-.015f*f.Height)*side*chest));
    }
    return point;
}

GarmentSection TorsoSection(const GarmentFigure& f,float y) {
    auto section=f.Section(y);
    // Bridge the sudden change in depth below the bust without changing
    // the back seam or flattening the fullest part of the chest.
    const auto height=(f.Shoulder-y)/f.Height;
    const float weight=Smooth(.05f,.09f,height)*(1-Smooth(.15f,.22f,height));
    if (weight>0) {
        const auto above=f.Section(y+.035f*f.Height),below=f.Section(y-.035f*f.Height);
        const auto depth=.5f*(above.Z+above.Depth+below.Z+below.Depth);
        const float offset=.35f*weight*std::max(0.f,depth-section.Z-section.Depth);
        section.Z+=offset;
        section.Depth+=offset;
    }
    return section;
}

void HoodieHem(PatternBuilder& b, const GarmentFigure& f, float width, float ease, float start, float hem, Ring previous,
               bool graded, bool sweatshirt) {
    // Place rings at the pocket and ribbing seams, with wider spacing through the chest.
    constexpr std::array rows{.10f,.20f,.31f,.42f,.53f,.60f,.65f,.70f,.78f,.86f,.90f,.92f,.97f,1.f};
    const auto chest = f.Section(start), hip = f.Section(hem);
    const auto stature = f.Height/1.78f;
    const auto bodyWidth = b.Read(previous[previous.size()/4]).X;
    const auto bodyDepth = b.Read(previous.front()).Z-chest.Z;
    for (const float t : rows) {
        const auto y = std::lerp(start,hem,t);
        const auto skin = TorsoSection(f,y);
        auto section = Expand(skin,width,ease);
        const auto rib = Smooth(.86f,.94f,t);
        const auto fullness = std::sin(Pi*t);
        auto waist = Expand(hip,width,.024f);
        section.Width = std::max(skin.Width+.014f,std::lerp(bodyWidth,waist.Width,t)+.012f*fullness);
        section.Depth = std::max(skin.Depth+.013f,std::lerp(bodyDepth,waist.Depth,t)+.017f*fullness);
        if (graded) {
            // A ribbed hem sits over the waistband. Ease the side and front panels
            // into it without inflating the pocket or pulling in at the lower ribs.
            const float slack = std::max(0.f,width-1.f);
            const auto band = Expand(hip,1.f+.65f*slack,.014f*stature);
            const auto span = Smooth(.04f,.88f,t);
            const float blouson = .006f*Smooth(.47f,.8f,t)*(1-rib)*stature;
            section.Width=std::max(skin.Width+.010f*stature,std::lerp(bodyWidth,band.Width,span)+blouson);
            section.Depth=std::max(skin.Depth+.010f*stature,std::lerp(bodyDepth,band.Depth,span)+blouson);
        }
        const auto shade = t >= .92f ? FleeceRib : Fleece;
        const auto halfPocket = std::lerp(.47f,.70f,Smooth(.56f,.78f,t));
        Ring ring;
        ring.reserve(previous.size());
        for (std::size_t i = 0; i < previous.size(); ++i) {
            const float u = float(i)/previous.size();
            const auto a = 2*Pi*u;
            const auto x = std::sin(a), z = std::cos(a);
            const auto drape = (1-rib)*fullness*stature*(graded ? .50f : 1.f);
            const auto folds = drape*(.008f*std::sin(3*a-4*t)+.005f*std::sin(5*a+6*t)+
                .006f*Bump((t-.61f-.13f*std::sin(a+.3f))/.11f));
            const auto pocket = z > 0 && !sweatshirt ? Smooth(.54f,.61f,t)*(1-Smooth(.86f,.92f,t))*Smooth(-.02f,.10f,halfPocket-std::abs(x)) : 0;
            const auto curl = rib*.0025f*std::sin(3*a+1.1f);
            float tint = 1;
            if (z > 0) {
                const auto welt = Bump((std::abs(x)-halfPocket)/.093f)*Smooth(.56f,.65f,t)*(1-Smooth(.82f,.90f,t));
                const auto topStitch = Bump((t-.60f)/.020f)*Smooth(-.015f,.11f,halfPocket-std::abs(x));
                tint += .12f*pocket-.36f*welt-.25f*topStitch;
            }
            if (t >= .92f) { tint *= i%2 == 0 ? 1.f : .92f; }
            const Vec3 panel{section.X+x*(section.Width+folds),y+curl,
                             section.Z+z*(section.Depth+folds)+(graded ? .004f : .008f)*stature*pocket};
            const auto fit=FitRibcage(f,panel,skin,width,.65f*ease);
            const auto draped=graded ? Add(fit,Scale(Sub(panel,fit),.62f*Smooth(.30f,.56f,t))) : fit;
            ring.push_back(b.VertexAt(draped,Tint(shade,tint),u,t));
        }
        b.Bridge(previous,ring);
        previous = std::move(ring);
    }
}

void Top(PatternBuilder& b, const GarmentFigure& f, const GarmentSpec& spec, const PatternScale& scale) {
    const auto width=scale.Width, length=scale.Length;
    const bool hoodie = spec.Style == GarmentStyle::Hoodie;
    const bool shirt = spec.Style == GarmentStyle::DressShirt;
    const bool fitted = spec.Style == GarmentStyle::FittedTee;
    const bool dress = spec.Style == GarmentStyle::Dress;
    const bool tee = !hoodie && !shirt;
    const auto color = hoodie ? Fleece : shirt ? Oxford : fitted ? Blush : White;
    const auto trim = hoodie ? FleeceRib : Tint(color,shirt ? .84f : .90f);
    // The fixed cut is also the coordinate system of pre-sewn panels.
    // Grade the wearable cut only, keeping room for explicit size changes.
    const bool grade=spec.Fit.FollowBody;
    const float originalEase=hoodie ? .034f : fitted ? .020f : .028f;
    const float ease = grade ? (hoodie ? .014f : fitted ? .007f : .009f) : originalEase;
    const auto shoulder = f.Joint("UpperArm.L");
    const auto neck = f.Joint("Neck");
    const auto abdomen = f.Joint("Belly");
    const float hemOffset=grade ? (hoodie ? .018f : fitted ? .038f : .016f) : .04f;
    const float hem = dress ? f.Waist : std::max(f.Crotch+.015f,f.Shoulder-(f.Shoulder-(f.Hip+hemOffset))*length);
    const float armBottom = f.Shoulder - (tee ? .060f : .070f)*f.Height;
    const float stature = f.Height/1.78f;
    const float neckY = neck.Y+.035f*stature;
    const auto collar = Expand(f.Section(neckY),width,.013f);
    const unsigned sides = hoodie ? 36 : Sides;
    auto previous = b.SampleRing(sides,trim,0,[&](float a, unsigned) {
        const Vec3 radial{std::sin(a),0,std::cos(a)};
        const float scoop = std::max(0.f,radial.Z);
        const Vec3 center{neck.X,neckY-(fitted ? .043f : shirt ? .012f : .028f)*stature*scoop*scoop,neck.Z};
        const float reach = .135f*stature;
        const auto hit = SkinDistance(f.BodyMesh,Add(center,Scale(radial,reach)),Scale(radial,-1),reach);
        if (!hit) { return Vec3{collar.X+collar.Width*radial.X,center.Y,collar.Z+collar.Depth*radial.Z}; }
        const float skinRadius = reach-*hit;
        const float radius = Expand({0,0,skinRadius,skinRadius},width,.013f*stature).Width;
        return Add(center,Scale(radial,radius));
    });
    b.Pin(previous);
    b.Result.ChestAnchors = previous;
    const float upperY = f.Shoulder+(grade ? .016f : tee ? .026f : .021f)*f.Height;
    // Neck and shoulder breadth change less than chest girth in a graded shirt.
    const float capWidth=grade ? std::lerp(1.f,width,.38f) : width;
    auto upper = Expand(f.Section(f.Shoulder-.031f*f.Height),capWidth,ease);
    upper.Width = std::max(upper.Width,shoulder.X+(grade ? .008f*stature : .022f));
    auto top = b.SampleRing(sides,color,upperY,[&](float a,unsigned) {
        const auto x = std::sin(a), z = std::cos(a);
        const float roll = stature*(.014f*z*z+.010f*x*x*x*x);
        return Vec3{upper.X+upper.Width*x,upperY-roll,upper.Z+upper.Depth*z};
    });
    const auto coverShoulder = [&](Vec3 point) {
        const float lateral=Smooth(.44f*shoulder.X,.86f*shoulder.X,std::abs(point.X));
        const float start = std::min(point.Y+.070f*stature,neck.Y+.032f*stature);
        if (const auto hit = SkinDistance(f.BodyMesh,{point.X,start,point.Z},{0,-1,0},(grade ? .11f : .085f)*stature)) {
            // Follow the shoulder slope down as well as up, but avoid
            // following a missed shoulder all the way down the chest.
            const float covered=grade ? std::max(point.Y-.018f*stature,start-*hit+.010f*stature)
                                      : std::max(point.Y,start-*hit+.018f*stature);
            point.Y = std::lerp(point.Y,covered,lateral);
        }
        // Over the sternum and upper back a vertical ray can hit the chin
        // or neck. Measure the cloth clearance along the chest instead.
        if (lateral<1) {
            const float sign=point.Z>=neck.Z ? 1.f : -1.f;
            const float reach=.14f*stature;
            if (const auto hit=SkinDistance(f.BodyMesh,{point.X,point.Y,point.Z+sign*reach},{0,0,-sign},reach)) {
                point.Z+=sign*(reach-*hit+.010f*stature)*(1-lateral);
            }
        }
        return point;
    };
    Ring shoulderPanel;
    shoulderPanel.reserve(top.size());
    for (unsigned i = 0; i < top.size(); ++i) {
        const auto outer = coverShoulder(b.Read(top[i]));
        b.Result.Mesh.Vertices[top[i]].Position = {outer.X,outer.Y,outer.Z};
        const auto middle = coverShoulder(Scale(Add(b.Read(previous[i]),outer),.5f));
        shoulderPanel.push_back(b.VertexAt(middle,color,float(i)/sides,.5f*upperY));
    }
    Ring neckband;
    for (unsigned i=0;i<sides;++i) {
        const auto p=b.Read(previous[i]), delta=Sub(b.Read(shoulderPanel[i]),p);
        const float distance=std::sqrt(Dot(delta,delta));
        neckband.push_back(b.VertexAt(Add(p,Scale(delta,std::min(.45f,.012f*stature/std::max(distance,.001f)))),
                                      trim,float(i)/sides,.03f));
    }
    b.Bridge(previous,neckband);
    b.Bridge(neckband,shoulderPanel);
    b.Bridge(shoulderPanel,top);
    if (shirt || tee) {
        b.Result.ChestAnchors.insert(b.Result.ChestAnchors.end(),neckband.begin(),neckband.end());
    }
    if (shirt) { b.Pin(shoulderPanel); }
    if (tee) {
        for (std::size_t i = 0; i < top.size(); ++i) {
            if (std::abs(std::sin(2*Pi*float(i)/top.size())) < .75f) { b.Result.Pins.push_back(top[i]); }
        }
    } else { b.Pin(top); }
    auto lower = Expand(TorsoSection(f,armBottom),width,ease);
    lower.Width = std::max(lower.Width,shoulder.X*.79f);
    const auto biceps=f.Arm(shoulder.X+.075f*stature);
    const float armholeEase=grade ? ease : (hoodie ? 1.7f*ease : fitted ? .045f : ease);
    const float pitY=std::clamp(biceps.X-biceps.Width-armholeEase*stature,armBottom,upperY-.045f*stature);
    auto bottom = b.SampleRing(sides,color,armBottom,[&](float a,unsigned) {
        const float x=std::sin(a), z=std::cos(a);
        const float side=Smooth(.67f,.98f,std::abs(x));
        // Lift the bottom of the armscye to the underside of the upper arm.
        // Measure the flank below the arm so the torso panel never spans the gap.
        float half=lower.Width;
        if (side>0) {
            const Vec3 center{lower.X,std::lerp(armBottom,pitY,side),lower.Z+lower.Depth*z};
            const auto hit=SkinDistance(f.BodyMesh,center,{std::copysign(1.f,x),0,0},lower.Width+.06f*stature);
            if (hit) {
                const float flank=Expand({0,0,*hit,*hit},width,.8f*ease*stature).Width;
                half=std::lerp(half,std::min(half,flank/std::abs(x)),side);
            }
        }
        const Vec3 panel{lower.X+half*x,std::lerp(armBottom,pitY,side),lower.Z+lower.Depth*z};
        const auto shaped=FitRibcage(f,panel,lower,width,.65f*ease);
        return Add(panel,Scale(Sub(shaped,panel),1-side));
    });
    const unsigned edgeA = hoodie || fitted ? 5 : 4, edgeB = sides/2-edgeA;
    // Continue the chest rows right up to the armholes. The front and back
    // edges of each opening are also the first row of its sleeve cap.
    constexpr unsigned chestRows = 5;
    std::array<Ring,chestRows+1> chest;
    chest.front() = top;
    chest.back() = bottom;
    const auto atArmhole = [&](unsigned i) { return i%(sides/2)>=edgeA && i%(sides/2)<edgeB; };
    for (unsigned row=1; row<=chestRows; ++row) {
        auto& ring=chest[row];
        if (row<chestRows) {
            ring.resize(sides);
            const float t=float(row)/chestRows;
            for (unsigned i=0;i<sides;++i) {
                if (atArmhole(i) && atArmhole((i+sides-1)%sides)) { continue; }
                const auto a=b.Read(top[i]), d=b.Read(bottom[i]);
                auto p=Add(a,Scale(Sub(d,a),t));
                p.Z+=.006f*stature*std::cos(2*Pi*i/sides)*std::sin(Pi*t);
                ring[i]=b.VertexAt(p,color,float(i)/sides,t);
            }
        }
        b.Bridge(chest[row-1],ring,0,edgeA);
        b.Bridge(chest[row-1],ring,edgeB,edgeA+sides/2);
        b.Bridge(chest[row-1],ring,edgeB+sides/2);
    }
    for (int side : {1,-1}) {
        const unsigned offset = side > 0 ? 0 : sides/2;
        Ring join;
        for (unsigned j = edgeA+offset; j <= edgeB+offset; ++j) { join.push_back(top[j]); }
        for (unsigned row=1;row<chestRows;++row) { join.push_back(chest[row][edgeB+offset]); }
        for (unsigned j = edgeB+offset+1; j-- > edgeA+offset;) { join.push_back(bottom[j]); }
        for (unsigned row=chestRows-1;row>0;--row) { join.push_back(chest[row][edgeA+offset]); }
        for (const auto index:join) {
            b.Result.Sleeves.push_back({index,side,index});
            b.Result.Mesh.Vertices[index].Color=Tint(color,hoodie ? .88f : .92f);
        }
        const auto cuff = f.Joint(side > 0 ? "Palm.L" : "Palm.R");
        const float span = std::abs(cuff.X-shoulder.X*side);
        const float sleeve = std::min(span*1.035f,span*(hoodie || shirt ? .94f : fitted ? .24f : .32f)*scale.Sleeve);
        constexpr std::array fleeceRows{.12f,.22f,.31f,.40f,.49f,.58f,.68f,.77f,.86f,.925f,.965f,1.f};
        constexpr std::array sleeveSeams{.065f,.17f,.31f,.46f,.61f,.76f,.88f,.95f,1.f};
        const unsigned sleeveRows = static_cast<unsigned>(hoodie ? fleeceRows.size() : sleeveSeams.size());
        for (unsigned row = 1; row <= sleeveRows; ++row) {
            const float t = hoodie ? fleeceRows[row-1] : sleeveSeams[row-1];
            const auto shoulderSeam = tee ? std::min(.053f*stature,.65f*sleeve) : .016f;
            const float x = shoulder.X+std::lerp(shoulderSeam,sleeve,t);
            const float shoulderEase = grade ? 0.f : hoodie ? .008f*stature*(1-Smooth(.08f,.27f,t)) :
                (row < 3 ? .016f*stature*(3-row)/2 : 0);
            const float cuffTaper = Smooth(.82f,.96f,t);
            const auto skin = f.Arm(x);
            const auto sleeveEase = grade ? ease : (tee ? .024f : ease*(hoodie ? .93f : .79f));
            const auto cuffEase = tee ? (grade ? ease : .022f) : .019f;
            const auto arm = Expand(skin,width,std::lerp(sleeveEase+shoulderEase,cuffEase,cuffTaper));
            Ring ring;
            for (std::size_t i = 0; i < join.size(); ++i) {
                const auto p = b.Read(join[i]);
                auto angle = std::atan2((p.Z-upper.Z)/upper.Depth,(p.Y-(upperY+armBottom)*.5f)/(upperY-armBottom));
                const auto spacing = 2*Pi/float(join.size());
                const auto even = side*(spacing*(edgeB-edgeA)*.5f-spacing*float(i));
                angle = even+(1-Smooth(.06f,.52f,t))*std::remainder(angle-even,2*Pi);
                const auto fold = hoodie ? stature*(1-cuffTaper)*Smooth(.12f,.31f,t)*
                    (.007f*std::sin(3*angle+4*t)*Bump((t-.69f)/.38f)+
                     .006f*Bump((t-.56f-.10f*std::sin(angle))/.09f)) :
                    .004f*stature*std::sin(3*angle+4*t)*Bump((t-.58f)/.27f)*(1-cuffTaper);
                const auto crest = std::cos(angle);
                const float underside=Smooth(.05f,.85f,-crest)*(1-cuffTaper);
                const float depth=std::lerp(arm.Width,std::min(arm.Width,skin.Width+.72f*ease*stature*width),underside);
                float y = arm.X+(depth+fold)*crest;
                if (crest > 0) {
                    const auto shoulderRoll = 1-Smooth(.12f,.30f,t);
                    const auto clearance = skin.X+(skin.Width+(grade ? .011f : tee ? .027f : .016f)*stature)*crest;
                    y = std::lerp(y,std::min(y,clearance),shoulderRoll);
                }
                const float z = arm.Z+(arm.Depth+fold)*std::sin(angle);
                const bool rib = hoodie ? t >= .925f : t >= .95f;
                const auto panel = rib ? Tint(trim,hoodie && i%2 ? .91f : 1.f) : color;
                const auto cap=std::min(1.f,t/(tee ? .52f : .22f));
                auto point=Add(p,Scale(Sub({x*side,y,z},p),cap));
                if (row==1) {
                    // The folded seam allowance lifts the sleeve edge slightly
                    // along its circumference without splitting the cloth.
                    const auto ridge=.0025f*stature;
                    point.Y+=ridge*crest;
                    point.Z+=ridge*std::sin(angle);
                }
                ring.push_back(b.VertexAt(point,panel,angle/(2*Pi)+.5f,t));
                b.Result.Sleeves.push_back({ring.back(),side,join[i]});
            }
            if (row == 1) { b.Bridge(join,ring); }
            else { b.Bridge(previous,ring); }
            if (!tee && (hoodie ? t == .925f : t == .95f)) { b.Pin(ring); }
            previous = std::move(ring);
        }
    }
    if (hoodie) {
        HoodieHem(b,f,width,ease,armBottom,hem,std::move(bottom),grade,scale.Sweatshirt);
    } else {
        previous = std::move(bottom);
        constexpr std::array rows{.085f,.17f,.255f,.34f,.425f,.51f,.60f,.69f,.78f,.87f,.95f,1.f};
        for (const float t : rows) {
            const float y = std::lerp(armBottom,hem,t);
            // Leave room over the waistband without widening the rib cage.
            const float band=Smooth(.44f,.90f,t);
            const float rowEase=std::lerp(ease,grade ? .72f*originalEase : originalEase,band);
            const auto bandWidth=grade && width>1 ? std::lerp(width,1.f,.40f*band) : width;
            const auto section = Expand(TorsoSection(f,y),bandWidth,rowEase+(fitted ? 0 : .005f*t));
            auto ring = b.SampleRing(sides,t >= .95f ? trim : color,t,[&](float a,unsigned) {
                const auto x = std::sin(a), z = std::cos(a);
                const auto fold = stature*Smooth(.12f,.42f,t)*(.005f*std::sin(3*a+5*t)+
                    .004f*std::cos(5*a-4*t)*Bump((t-.66f-.12f*x)/.28f));
                const auto placket = shirt && z > 0 ? .003f*Bump(x/.11f) : 0;
                const auto shirtTail = shirt ? .018f*Smooth(.70f,1,t)*x*x : 0;
                const Vec3 panel{section.X+x*(section.Width+fold),y+shirtTail,
                                 section.Z+z*(section.Depth+fold)+placket};
                auto shaped=FitRibcage(f,panel,section,width,.65f*rowEase);
                if (grade && !dress && z>0) {
                    // Measure the abdomen along depth so the front panel does
                    // not inherit the larger radius of the chest or hips.
                    const float belly=(1-Smooth(.032f,.088f,std::abs(y-abdomen.Y)/f.Height))*Smooth(.55f,.91f,z);
                    if (belly>0) {
                        const float reach=.12f*stature;
                        if (const auto hit=SkinDistance(f.BodyMesh,{shaped.X,shaped.Y,shaped.Z+reach},{0,0,-1},reach*2)) {
                            const auto skin=shaped.Z+reach-*hit;
                            const float sizeEase=std::max(0.f,width-1)*section.Depth;
                            const float gap=(fitted ? .004f : shirt ? .010f : .0065f)*stature+sizeEase;
                            const auto target=skin+gap+placket;
                            shaped.Z=std::lerp(shaped.Z,target,(shirt ? .72f : .92f)*belly);
                        }
                    }
                }
                return shaped;
            });
            if (shirt) { b.Result.Mesh.Vertices[ring.front()].Color = Tint(color,.80f); }
            b.Bridge(previous,ring);
            previous = std::move(ring);
        }
    }
    if (dress) {
        b.Result.PanelJoinY=hem;
        const auto ratio=spec.Source ? DressSkirtRatio(*spec.Source) : 1.5f;
        const auto skirtLength=std::clamp((neckY-hem)*ratio*length,.18f*f.Height,.55f*f.Height);
        const auto end=std::max(.052f*f.Height,hem-skirtLength);
        const auto waistband=previous;
        b.Pin(waistband);
        for (unsigned row=1;row<=16;++row) {
            const float t=float(row)/16;
            const float y=std::lerp(hem,end,t);
            const float fullness=.017f+.051f*t*width;
            auto outline=f.LowerRing(y,sides,fullness);
            auto ring=b.SampleRing(sides,color,t,[&](float angle,unsigned i) {
                auto p=outline[i];
                const auto waist=b.Read(waistband[i]);
                const float fold=.008f*std::cos(7*angle)*Smooth(0.f,.7f,t);
                p.X+=fold*std::sin(angle);
                p.Z+=fold*std::cos(angle);
                const float continuity=Smooth(0.f,.23f,t);
                p.X=std::lerp(waist.X,p.X,continuity);
                p.Z=std::lerp(waist.Z,p.Z,continuity);
                return p;
            });
            b.Bridge(previous,ring);
            previous=std::move(ring);
        }
    }
    if (hoodie && !scale.Sweatshirt) {
        const auto back = Expand(f.Section(neck.Y-.105f*stature),width,ease);
        const float z = back.Z-back.Depth-.016f*stature;
        const float hoodY = neck.Y-.037f*stature;
        const float r = std::clamp(collar.Width+.040f*stature,.088f*stature,.116f*stature);
        const auto hoodStart = b.Result.Mesh.Vertices.size();
        Ring opening;
        constexpr unsigned rimSides = 24, hoodRows = 8;
        for (unsigned row = 0; row < hoodRows; ++row) {
            const float t = float(row)/hoodRows;
            auto ring = b.SampleRing(rimSides,row == 0 ? trim : color,t,[=](float a, unsigned) {
                const auto x = std::sin(a), fold = std::cos(a);
                const float radius = std::cos(t*Pi*.5f)*(1+.30f*std::sin(Pi*t));
                return Vec3{neck.X+r*radius*x,hoodY+stature*(.049f*radius*fold-.115f*t+.008f*radius*std::cos(3*a)),
                            z+stature*(.049f*radius*fold-.007f*t-.015f*std::sin(Pi*t))};
            });
            if (row) {
                b.Bridge(opening,ring);
            } else {
                b.Pin(ring);
                // Sew the front half of the hood opening to the back of the collar. Reverse the
                // arc so each shared edge has opposite winding in the two adjacent panels.
                Ring hoodArc, neckArc;
                for (unsigned i = 0; i <= rimSides/2; ++i) {
                    const auto index = (rimSides+rimSides/4-i)%rimSides;
                    hoodArc.push_back(ring[index]);
                    neckArc.push_back(b.Result.ChestAnchors[sides/2-rimSides/4+i]);
                }
                b.Bridge(hoodArc,neckArc,0,rimSides/2);
            }
            opening = std::move(ring);
        }
        b.Cap(opening,{neck.X,hoodY-.115f*stature,z-.007f*stature},color,false);
        for (auto i = hoodStart; i < b.Result.Mesh.Vertices.size(); ++i) {
            b.Result.ChestAnchors.push_back(static_cast<std::uint32_t>(i));
        }
        // The authored surface already has its own cords. A second simulated
        // cord can become the nearest patch for unrelated chest vertices.
        if (spec.Source) { return; }
        for (float side : {-1.f,1.f}) {
            const auto start = b.Read(b.Result.ChestAnchors[side > 0 ? 4 : sides-4]);
            std::array<Vec3,6> cord;
            for (std::size_t i = 0; i < cord.size(); ++i) {
                const auto t = float(i)/(cord.size()-1);
                const auto x = start.X+side*stature*(.016f*std::sin(Pi*t)-.009f*t);
                const auto y = start.Y-stature*(.005f+.177f*t);
                const float reach = lower.Z+lower.Depth+.18f*stature;
                const auto hit = SkinDistance(b.Result.Mesh,{x,y,reach},{0,0,-1},.30f*stature);
                const auto depth = (hit ? reach-*hit : start.Z)+(.007f+.006f*t)*stature;
                cord[i] = {x,y,depth};
            }
            const auto first = b.Result.Mesh.Vertices.size();
            b.Tube(cord,.0028f*stature,Tint(trim,1.14f),true);
            for (auto i = first; i < b.Result.Mesh.Vertices.size(); ++i) {
                b.Result.ChestAnchors.push_back(static_cast<std::uint32_t>(i));
                if (i+8 >= b.Result.Mesh.Vertices.size()) { b.Result.Mesh.Vertices[i].Color = Tint(White,.67f); }
            }
        }
    } else if (shirt) {
        const auto seam = [&](float x,float y,float z) { return b.VertexAt({x,y,z},trim); };
        for (float side : {-1.f,1.f}) {
            const auto front=[&](float x,float y,float margin) {
                const float start=upper.Z+upper.Depth+.14f*stature;
                const auto hit=SkinDistance(b.Result.Mesh,{x,y,start},{0,0,-1},.24f*stature);
                return (hit ? start-*hit : upper.Z+.93f*upper.Depth)+margin*stature;
            };
            const float aX=side*.009f*stature,cX=side*(grade ? .062f : .066f)*stature;
            const float dX=side*(grade ? .052f : .044f)*stature,eX=side*(grade ? .019f : .025f)*stature;
            const float dY=grade ? neckY-.063f*stature : upperY-.042f;
            const float eY=grade ? neckY-.039f*stature : upperY-.025f;
            const auto a=seam(aX,neckY+.006f,collar.Z+collar.Depth);
            const auto c=seam(cX,neckY+.003f,collar.Z+collar.Depth*(grade ? .66f : .53f));
            const auto d=seam(dX,dY,grade ? front(dX,dY,.0055f) : upper.Z+upper.Depth*.94f);
            const auto e=seam(eX,eY,grade ? front(eX,eY,.008f) : upper.Z+upper.Depth*.96f);
            b.Tri(a,c,e); b.Tri(e,c,d); b.Pin({a,c,d,e});
            b.Result.ChestAnchors.insert(b.Result.ChestAnchors.end(),{a,c,d,e});
        }
        for (unsigned i = 0; i < 6; ++i) {
            const auto y = std::lerp(armBottom-.016f,hem+.028f,float(i)/5);
            const auto s = Expand(f.Section(y),width,ease+.005f);
            const auto hit = SkinDistance(b.Result.Mesh,{0,y,s.Z+s.Depth+.10f},{0,0,-1},.15f);
            const auto z = s.Z+s.Depth+(hit ? .103f-*hit : .009f);
            const auto button = b.SampleRing(8,White,0,[&](float a,unsigned) {
                return Vec3{.0041f*stature*std::cos(a),y+.0041f*stature*std::sin(a),z};
            });
            b.Cap(button,{0,y,z+.0014f},Tint(White,.9f),true);
            b.Pin(button);
            b.Pin({static_cast<std::uint32_t>(b.Result.Mesh.Vertices.size()-1)});
        }
    }
}

void Bottom(PatternBuilder& b, const GarmentFigure& f,const GarmentSpec& spec,const PatternScale& scale) {
    const float width=scale.Width, length=scale.Length;
    const auto style=spec.Style;
    const bool skirt = style == GarmentStyle::PleatedSkirt;
    const bool jeans = style == GarmentStyle::WideLegJeans;
    const auto color = skirt ? Plum : jeans ? Denim : Charcoal;
    const auto trim = Tint(color,jeans ? .76f : .78f);
    const unsigned sides = skirt ? 64 : Sides;
    const float waist = f.Waist;
    float end=f.Crotch+.006f;
    SkirtCut cut{waist-f.Crotch+.14f*f.Height,1.f};
    if (skirt) {
        if (spec.Source) {
            const float waistWidth=2*(f.Section(waist).Width+.009f);
            cut=MeasureSkirt(*spec.Source,waistWidth,cut);
        }
        end=std::clamp(waist-cut.Length*length,.035f*f.Height,waist-.06f*f.Height);
    }
    if (!skirt && (!jeans || spec.Source)) {
        // The inner thighs can be very close to X=0 well below the crotch.
        // Measure the underside of the pelvis from between the knees.
        const auto knee=f.Joint("Shin.L");
        const auto pelvis=f.Joint("Pelvis");
        float rise=pelvis.Y;
        for (int sample=-3;sample<=3;++sample) {
            const Vec3 start{pelvis.X,knee.Y,pelvis.Z+sample*.014f*f.Height};
            if (const auto hit=SkinDistance(f.BodyMesh,start,{0,1,0},pelvis.Y-knee.Y)) {
                rise=std::min(rise,start.Y+*hit);
            }
        }
        if (rise<pelvis.Y) { end=rise-(jeans ? .030f : .018f)*f.Height; }
    }
    const bool closeSkirt=skirt && spec.Fit.Fabric==GarmentFabric::BodyHugging;
    const bool fittedPants=!skirt && spec.Fit.FollowBody;
    // Preserve the original relaxed seat of the catalog jeans without widening
    // both legs. Identify the GLB by content so renamed copies keep their cut.
    constexpr std::uint64_t wideDenim=0x9b911267fab79233ULL;
    const bool relaxedSeat=jeans && spec.Source && spec.Source->ContentHash==wideDenim &&
                           spec.Fit.Fabric==GarmentFabric::Standard;
    const float seatWidth=relaxedSeat ? width/.91f : width;
    const auto fittedRing=[&](float y,float t,const auto& shade,float gap) {
        const auto points=f.LowerRing(y,sides,closeSkirt ? .006f : gap,closeSkirt ? 1.f : seatWidth);
        return b.SampleRing(sides,shade,t,[&](float a,unsigned i){
            auto p=points[i];
            if (fittedPants && !jeans) {
                const float gather=(.002f*std::cos(8*a+.8f*t)+.0015f*std::sin(5*a-1.5f*t))*std::sin(Pi*t);
                p.X+=gather*std::sin(a);
                p.Z+=gather*std::cos(a);
            }
            return p;
        });
    };
    const bool contoured=closeSkirt || fittedPants;
    auto previous = contoured ? fittedRing(waist,0,trim,.009f) : b.Oval(Expand(f.Section(waist),width,.009f),waist,trim,sides);
    if (!jeans) { b.Pin(previous); }
    const float band = waist-.026f;
    auto ring = contoured ? fittedRing(band,0,trim,.010f) : b.Oval(Expand(f.Section(band),width,.011f),band,trim,sides);
    b.Bridge(previous,ring); b.Pin(ring);
    previous = std::move(ring);
    const unsigned rows=skirt && spec.Source ? std::max(10u,static_cast<unsigned>((band-end)/.045f)) : 10u;
    const bool drape=skirt && !closeSkirt && spec.Fit.FollowBody;
    const auto seat=drape ? f.LowerBounds(f.Hip) : GarmentSection{};
    for (unsigned row = 1; row <= rows; ++row) {
        const float t = float(row)/rows;
        const float y = std::lerp(band,end,t);
        if (contoured) {
            const float gap=.010f+.009f*Smooth(0,.42f,t)-.005f*Smooth(.5f,1.f,t);
            ring=fittedRing(y,t,skirt && row==rows ? trim : color,gap);
        } else if (skirt) {
            // A free skirt falls from the hips. Enclosing both legs in a new
            // ellipse at every row makes the skirt bulge at the thighs and calves.
            auto body=drape ? f.LowerBounds(y) : f.Section(y);
            if (drape && y<f.Hip) {
                body.Width=std::max(body.Width,seat.Width);
                body.Depth=std::max(body.Depth,seat.Depth);
                body.Z=std::lerp(body.Z,seat.Z,Smooth(f.Hip,f.Hip-.12f,y));
            }
            const float flare=cut.Flare*t*(drape ? .70f : 1.f);
            // Reserve depth for the inward folds over the hips. Release this
            // allowance as the widening skirt gives the pleats room to open.
            const float tuck=drape ? .014f*cut.Flare*Smooth(0,.12f,t)*Smooth(f.Hip-.16f,f.Hip,y) : 0.f;
            auto profile=Expand(body,width,.014f+tuck+.045f*flare);
            profile.Width += .047f*flare;
            profile.Depth += .043f*flare;
            ring = b.SampleRing(sides,row == rows ? trim : color,t,[&](float a,unsigned i) {
                const auto outer = cut.Flare*Smooth(.08f,.75f,t);
                const auto pleat = std::sin(16*a+.5f*t);
                const auto irregular = .009f*std::sin(5*a+3*t)*outer;
                const auto r = 1+.096f*outer*pleat;
                const auto lift = .006f*outer*std::cos(5*a+.29f*i);
                return Vec3{profile.X+(profile.Width*r+irregular)*std::sin(a),y+lift,
                            profile.Z+(profile.Depth*r+irregular)*std::cos(a)};
            });
        } else if (!jeans) {
            const auto profile=Expand(f.Section(y),width,.014f+.008f*t);
            ring=b.SampleRing(sides,color,t,[&](float a,unsigned) {
                const auto gather=(.004f*std::cos(8*a+.8f*t)+.003f*std::sin(5*a-1.5f*t))*
                    std::sin(Pi*t)*f.Height/1.78f;
                return Vec3{profile.X+(profile.Width+gather)*std::sin(a),y,
                            profile.Z+(profile.Depth+gather)*std::cos(a)};
            });
        } else {
            ring = b.Oval(Expand(f.Section(y),width,.014f+.008f*t),y,color,sides);
        }
        if (!jeans && !skirt) {
            for (unsigned i=0;i<sides;++i) {
                const auto a=2*Pi*i/sides;
                const auto slash=Bump((std::abs(std::sin(a))-(.73f+.24f*t))/.055f)*
                    std::max(0.f,std::cos(a))*std::sin(Pi*t);
                b.Result.Mesh.Vertices[ring[i]].Color=Tint(color,1-.40f*slash);
            }
        }
        b.Bridge(previous,ring);
        previous = std::move(ring);
    }
    if (skirt) { return; }
    b.Result.PanelJoinY=end;
    Ring bridge;
    const auto front = b.Read(previous[0]), back = b.Read(previous[Sides/2]);
    constexpr unsigned bridgeDivisions = 6;
    for (unsigned j = 1; j < bridgeDivisions; ++j) {
        const float t = float(j)/bridgeDivisions;
        bridge.push_back(b.VertexAt({0,end+.013f*std::sin(Pi*t),std::lerp(back.Z,front.Z,t)},color));
    }
    for (int side : {1,-1}) {
        const unsigned offset = side > 0 ? 0 : Sides/2;
        Ring leg;
        for (unsigned j = 0; j <= Sides/2; ++j) { leg.push_back(previous[(offset+j)%Sides]); }
        if (side > 0) { leg.insert(leg.end(),bridge.begin(),bridge.end()); }
        else { leg.insert(leg.end(),bridge.rbegin(),bridge.rend()); }
        const auto ankle = f.Joint(side > 0 ? "Foot.L" : "Foot.R");
        const auto knee = f.Joint(side > 0 ? "Shin.L" : "Shin.R");
        const bool lowCuff=jeans && !spec.Source && !fittedPants;
        const auto legEnd=jeans ? ankle.Y*(scale.Joggers ? 1.28f : lowCuff ? .64f : .97f)
                                : std::min(knee.Y+.075f*f.Height,end-.085f*f.Height);
        // Only the fixed generated pattern retains the original low cuff.
        const auto hem = std::max(ankle.Y*(lowCuff ? .27f : .56f),end-(end-legEnd)*length);
        // The fixed reference is also the binding surface of the sewn shorts.
        // Preserve its cut when transferring the authored seams to the wearer.
        const auto upper = fittedPants ? GarmentSection{} : f.Section(end-.037f,side);
        const auto straight=fittedPants && jeans ?
            Expand(f.LowerBounds(std::lerp(knee.Y,ankle.Y,.27f),side),width,scale.Joggers ? .012f : .021f) : GarmentSection{};
        constexpr std::array denimRows{.07f,.14f,.22f,.31f,.40f,.48f,.54f,.60f,.68f,.76f,.83f,.88f,.93f,.965f,.985f,1.f};
        const unsigned legRows = jeans ? static_cast<unsigned>(denimRows.size()) : 12;
        for (unsigned row = 1; row <= legRows; ++row) {
            const float t = jeans ? denimRows[row-1] : float(row)/legRows;
            const float y = std::lerp(end,hem,t);
            GarmentSection s;
            if (fittedPants) {
                // Grade from the actual spans. An enclosing ellipse expands
                // both axes at once and exaggerates the outer thigh.
                const float ease=scale.DenimShorts ? .010f : scale.Joggers ? .012f : .015f;
                s=Expand(f.LowerBounds(y,side),width,ease);
                if (jeans) {
                    // Carry the calf width down to a straight hem or tapered cuff.
                    const float taper=scale.Joggers ? 1.f-.32f*Smooth(.62f,1.f,t) : 1.f;
                    s.Width=std::max(s.Width,straight.Width*taper);
                    s.Depth=std::max(s.Depth,straight.Depth*taper);
                }
            } else if (jeans) {
                s=Expand(f.Section(y,side),width,.028f);
                const float taper=scale.Joggers ? 1.f-.31f*Smooth(.33f,.96f,t) : 1.f;
                s.Width = std::max(s.Width,(upper.Width+.028f)*width*taper*(.98f-.10f*t+.08f*Smooth(.70f,1,t)));
                s.Depth = std::max(s.Depth,(upper.Depth+.028f)*width*taper*(.94f-.07f*t+.09f*Smooth(.72f,1,t)));
            } else {
                s=Expand(f.Section(y,side),width,.026f);
                const float ease=.024f*f.Height;
                s.Width=std::max(s.Width,(upper.Width+ease)*width);
                s.Depth=std::max(s.Depth,(upper.Depth+ease*.85f)*width);
            }
            const float inside = std::max(.013f,std::abs(s.X)-(jeans ? .006f+.022f*Smooth(.08f,.72f,t) : .006f));
            Ring next;
            next.reserve(leg.size());
            for (std::size_t i = 0; i < leg.size(); ++i) {
                const float phi = -.53f+(i <= Sides/2 ? (Pi+1.06f)*i/(Sides/2) :
                    Pi+1.06f+(Pi-1.06f)*(i-Sides/2)/bridgeDivisions);
                const float theta = phi+(side < 0 ? Pi : 0);
                const float sine = std::sin(theta), cosine = std::cos(theta);
                const float face = std::max(0.f,cosine);
                const float radius = sine*side < 0 ? std::min(s.Width,inside) : s.Width;
                float folds = 0, drop = 0;
                auto shade = row == legRows ? trim : color;
                if (jeans) {
                    const auto kneeWave = t-.49f-.075f*std::sin(phi+.5f);
                    const auto stacks = t-.88f-.029f*std::sin(2*phi+.65f*side);
                    const auto seam = Bump((phi-Pi*.5f)/.115f);
                    folds = .0045f*std::cos(2*phi+3.8f*t)*Smooth(.06f,.26f,t)+
                            .011f*face*Bump(kneeWave/.09f)-.004f*face*Bump((kneeWave-.065f)/.06f)+
                            .009f*Bump(stacks/.045f)-.005f*Bump((stacks-.065f)/.034f)+.003f*seam;
                    drop = .0045f*Smooth(.87f,1,t)*std::sin(2*phi+.65f*side);
                    const auto wash = (face*.28f+.04f)*Bump((t-.30f)/.38f);
                    shade = Tint(t >= .985f ? trim : color,1+wash-.30f*seam+.12f*Bump((t-.965f)/.014f));
                } else {
                    const auto seam = Bump((phi-Pi*.5f)/.12f);
                    const auto vent = Smooth(.75f,1.f,t)*seam;
                    drop = scale.DenimShorts ? 0.f : .013f*vent;
                    folds = (.007f*std::cos(3*phi+1.7f*t)+.003f*std::cos(6*phi-2*t))*Smooth(.09f,.53f,t)+.003f*seam;
                    if (scale.DenimShorts) { folds *= 1.f-.8f*Smooth(.62f,.95f,t); }
                    shade = Tint(t >= .91f ? trim : color,1+.44f*seam);
                }
                Vec3 point{s.X+(radius+folds)*sine,y+drop,s.Z+(s.Depth+folds)*cosine};
                if (!jeans) {
                    const auto root=b.Read(i<=Sides/2 ? previous[(offset+i)%Sides] :
                        bridge[side>0 ? i-Sides/2-1 : leg.size()-1-i]);
                    const auto blend=Smooth(0,.34f,t);
                    point.X=std::lerp(root.X,point.X,blend);
                    point.Z=std::lerp(root.Z,point.Z,blend);
                }
                next.push_back(b.VertexAt(point,shade,float(i)/leg.size(),t));
            }
            b.Result.TrouserLegs.resize(b.Result.Mesh.Vertices.size());
            for (const auto index : next) { b.Result.TrouserLegs[index] = static_cast<std::int8_t>(side); }
            b.Bridge(leg,next);
            leg = std::move(next);
        }
    }
}

void Shoes(PatternBuilder& b, const GarmentFigure& f, const GarmentSpec& spec, float width, float length) {
    const bool heel = spec.Style == GarmentStyle::HighHeel;
    for (int side : {1,-1}) {
        const auto bounds = f.Foot(side);
        const float x = (bounds.Max.X+bounds.Min.X)*.5f;
        const float footWidth = (bounds.Max.X-bounds.Min.X)*.5f;
        const float back = bounds.Min.Z-.009f;
        const float size = std::max(spec.Fit.ShoeLengthMm*.001f*length,spec.Fit.FollowBody ? bounds.Max.Z-back+.018f : .10f);
        b.Result.ShoeLengthMm = std::max(b.Result.ShoeLengthMm,size*1000);
        const float fore = back+size;
        const float r = (footWidth+.022f)*width;
        const auto ankle = f.Joint(side > 0 ? "Foot.L" : "Foot.R");
        const auto footprint = [&](float a, float scale, float y) {
            const float front = .5f+.5f*std::cos(a);
            const float mid = .92f+.21f*std::sin(Pi*front)+.20f*front;
            return Vec3{x + r*scale*std::sin(a)*mid,y,
                        std::lerp(back,fore,.5f+(front-.5f)*scale)};
        };
        const auto outsole = heel ? Tint(Burgundy,.48f) : Charcoal;
        auto previous = b.SampleRing(Sides,outsole,0,[&](float a,unsigned) {
            return footprint(a,.93f,heel ? -.017f+.018f*std::max(0.f,-std::cos(a)) : -.020f);
        });
        b.Cap(previous,{x,-.019f,back+size*.52f},outsole,false);
        auto edge = b.SampleRing(Sides,heel ? outsole : Tint(Sole,.89f),.1f,[&](float a,unsigned) {
            return footprint(a,.98f,heel ? -.011f+.016f*std::max(0.f,-std::cos(a)) : -.015f);
        });
        b.Bridge(edge,previous);
        previous = std::move(edge);
        constexpr std::array outline{1.f,.995f,.92f,.72f,.48f};
        for (std::size_t row = 0; row <= outline.size(); ++row) {
            auto next = b.SampleRing(Sides,row == 0 && !heel ? Sole : heel ? Burgundy : White,float(row)/outline.size(),[&](float a,unsigned) {
                const float t = float(row)/outline.size();
                if (row == outline.size()) {
                    return Vec3{ankle.X+(r*.63f+.010f)*std::sin(a),ankle.Y*(heel ? .85f : .98f),
                                ankle.Z+size*.168f*std::cos(a)};
                }
                const float p = std::max(0.f,-std::cos(a));
                const float upper = row > 0 ? .018f : 0;
                auto point = footprint(a,outline[row],-.007f+upper+t*(heel ? .088f : .098f)+p*(heel ? .027f : .012f));
                const auto toe = std::max(0.f,std::cos(a));
                point.Z -= (.16f-.10f*toe)*size*t;
                if (row > 0) { point.Y += .010f*toe*(1-t); }
                return point;
            });
            if (!heel && row > 0) {
                for (std::size_t i = 0; i < next.size(); ++i) {
                    const auto front = std::cos(2*Pi*float(i)/next.size());
                    auto& vertex = b.Result.Mesh.Vertices[next[i]];
                    if (row == outline.size()) { vertex.Color = Tint(Navy,.80f); }
                    else if (front < -.45f) { vertex.Color = Navy; }
                    else if (row == 1) { vertex.Color = Tint(White,front > .45f ? .74f : .88f); }
                }
            }
            b.Bridge(next,previous);
            previous = std::move(next);
        }
        if (heel) {
            b.Solid({x,-.015f,back+size*.085f},{r*.23f,.034f,size*.040f},outsole,.62f);
        } else {
            for (int i = 0; i < 5; ++i) {
                const auto pos = back+size*(.43f+.055f*float(i));
                std::array<Vec3,5> lace;
                for (std::size_t j = 0; j < lace.size(); ++j) {
                    const auto t = 2*float(j)/(lace.size()-1)-1;
                    const auto laceX = x+r*.43f*t;
                    const auto laceZ = pos+.0032f*t;
                    const auto start = ankle.Y+.10f;
                    const auto hit = SkinDistance(b.Result.Mesh,{laceX,start,laceZ},{0,-1,0},start+.01f);
                    const auto y = hit ? start-*hit+.0033f : .084f-.007f*i;
                    lace[j] = {laceX,y,laceZ};
                }
                b.Tube(lace,.0031f,Sole);
            }
        }
    }
}

void Headwear(PatternBuilder& b, const GarmentFigure& f, GarmentStyle style, float width, float length) {
    const auto head = f.Joint("Head");
    const float base = std::lerp(head.Y,f.Height,.48f);
    const auto s = Expand(f.Section(base),width,.009f);
    if (style == GarmentStyle::BaseballCap) {
        constexpr unsigned crownSides = 36;
        const auto brimColor = Tint(Navy,.76f);
        Ring brim;
        Ring previous;
        for (unsigned row = 0; row < 10; ++row) {
            const float angle = .5f*Pi*float(row)/10;
            auto level = s;
            level.Width *= std::cos(angle);
            level.Depth *= std::cos(angle);
            const float height = (f.Height-base+.016f)*length;
            auto ring = b.SampleRing(crownSides,Navy,float(row)/10,[&](float a,unsigned) {
                const auto seam = 1-.019f*Bump(std::sin(3*a)/.19f)*std::sin(2*angle);
                return Vec3{level.X+level.Width*seam*std::sin(a),base+height*std::sin(angle),level.Z+level.Depth*seam*std::cos(a)};
            });
            for (std::size_t i = 0; i < ring.size(); ++i) {
                b.Result.Mesh.Vertices[ring[i]].Color = row == 0 ? brimColor : Tint(Navy,i%6 == 0 ? .82f : 1.f);
            }
            if (row) { b.Bridge(ring,previous); }
            else { brim = ring; }
            previous = std::move(ring);
        }
        const float crown = base+(f.Height-base+.016f)*length;
        b.Cap(previous,{s.X,crown,s.Z},Navy,true);
        b.Solid({s.X,crown,s.Z},{.007f,.0032f,.007f},brimColor);
        Ring bill, underside;
        constexpr int halfBill = 7;
        for (int i = -halfBill; i <= halfBill; ++i) {
            const float t = i/float(halfBill);
            const auto j = (i+int(crownSides))%int(crownSides);
            const auto p = b.Read(brim[j]);
            const Vec3 front{p.X*1.09f,p.Y-.008f-.023f*t*t,p.Z+.075f*length*(1-.74f*t*t)};
            bill.push_back(b.VertexAt(front,Navy));
            underside.push_back(b.VertexAt(Add(front,{0,-.0034f,0}),brimColor));
            if (i > -halfBill) {
                const auto k = (j+int(crownSides)-1)%int(crownSides);
                b.Tri(brim[k],brim[j],bill.back());
                b.Tri(brim[k],bill.back(),bill[bill.size()-2]);
                b.Tri(brim[j],brim[k],underside.back());
                b.Tri(underside.back(),brim[k],underside[underside.size()-2]);
                b.Tri(bill.back(),underside.back(),bill[bill.size()-2]);
                b.Tri(underside.back(),underside[underside.size()-2],bill[bill.size()-2]);
            }
        }
        b.Tri(brim[crownSides-halfBill],underside.front(),bill.front());
        b.Tri(brim[halfBill],bill.back(),underside.back());
    } else if (style == GarmentStyle::Headphones) {
        const float y = std::lerp(head.Y,f.Height,.37f);
        const auto span = s.Width+.023f;
        std::vector<Vec3> band;
        for (int i = 0; i <= 20; ++i) {
            const float a = Pi*i/20;
            band.push_back({s.X+span*std::cos(a),y+(f.Height-y+.011f)*length*std::sin(a),s.Z});
        }
        b.Tube(band,.010f,Charcoal);
        std::vector<Vec3> cushion;
        for (std::size_t i = 4; i < band.size()-4; ++i) { cushion.push_back(Add(band[i],{0,-.010f,0})); }
        b.Tube(cushion,.0072f,Black);
        for (float side : {-1.f,1.f}) {
            b.Solid({s.X+side*(span-.008f),y,s.Z},{.020f,.041f,.038f},Black,.68f);
            b.Solid({s.X+side*(span+.009f),y,s.Z},{.017f,.037f,.033f},Slate,.78f);
            b.Solid({s.X+side*(span+.021f),y,s.Z},{.008f,.030f,.026f},Charcoal,.82f);
            const std::array fork{Vec3{s.X+side*(span-.002f),y+.046f,s.Z-.008f},
                Vec3{s.X+side*(span+.024f),y+.026f,s.Z-.019f},Vec3{s.X+side*(span+.026f),y,s.Z-.021f}};
            b.Tube(fork,.0047f,Tint(Slate,.72f));
        }
    } else {
        const float y = std::lerp(head.Y,f.Height,.46f);
        const auto face = f.Section(y);
        const float front = face.Z+face.Depth+.009f;
        const auto wrap = [&](float x) { return front-.015f*std::pow((x-s.X)/s.Width,2.f); };
        for (float side : {-1.f,1.f}) {
            std::vector<Vec3> frame;
            const float center = side*s.Width*.54f;
            for (int i = 0; i <= 20; ++i) {
                const float a = 2*Pi*i/20;
                const auto rounded = [](float v) { return std::copysign(std::pow(std::abs(v),.68f),v); };
                const auto x = center+s.Width*.445f*rounded(std::cos(a));
                frame.push_back({x,y+.023f*length*rounded(std::sin(a)),wrap(x)});
            }
            b.Tube(frame,.0032f,Burgundy);
            const auto hinge = side*s.Width*.96f;
            const std::array arm{Vec3{hinge,y+.009f,wrap(hinge)},Vec3{side*(s.Width+.010f),y+.008f,s.Z+.028f},
                Vec3{side*(s.Width+.008f),y+.006f,s.Z-.034f*length},Vec3{side*s.Width,y-.008f,s.Z-.057f*length}};
            b.Tube(arm,.0027f,Burgundy);
            b.Solid(arm.front(),{.0045f,.0036f,.0036f},Gold,.75f);
        }
        const std::array bridge{Vec3{-s.Width*.105f,y,front},Vec3{0,y+.009f,front+.002f},Vec3{s.Width*.105f,y,front}};
        b.Tube(bridge,.0023f,Gold);
    }
}

void Bag(PatternBuilder& b, const GarmentFigure& f, float width, float length) {
    const auto palm = f.Joint("Palm.R");
    const Vec3 center{palm.X-.058f,palm.Y-.259f*length,palm.Z+.025f};
    b.Solid(center,{.145f*width,.110f*length,.049f*width},Leather,.43f);
    b.Solid({center.X,center.Y+.051f*length,center.Z+.039f*width},{.136f*width,.059f*length,.023f*width},Tint(Leather,1.21f),.48f);
    for (float depth : {-.027f,.027f}) {
        std::vector<Vec3> handle;
        for (int i = 0; i <= 16; ++i) {
            const float a = Pi*i/16;
            handle.push_back({center.X+.085f*width*std::cos(a),center.Y+(.080f+.148f*std::sin(a))*length,center.Z+depth});
        }
        b.Tube(handle,.008f*width,Tint(Leather,.68f));
        if (depth > 0) {
            for (const auto end : {handle.front(),handle.back()}) {
                b.Solid(Add(end,{0,-.012f,.020f}),{.010f*width,.015f*length,.0041f},Gold,.60f);
            }
        }
    }
    std::array<Vec3,9> edge;
    for (std::size_t i = 0; i < edge.size(); ++i) {
        const float t = 2*float(i)/(edge.size()-1)-1;
        edge[i] = {center.X+.126f*width*t,center.Y+(.011f+.023f*t*t)*length,center.Z+(.062f-.011f*t*t)*width};
    }
    b.Tube(edge,.0026f,Tint(Leather,.67f));
    b.Solid({center.X,center.Y+.021f*length,center.Z+.057f*width},{.019f,.012f,.006f},Gold,.43f);
}
void HoodedCloak(PatternBuilder& b,const GarmentFigure& f,float width,float length) {
    constexpr unsigned columns=40;
    const float collar=CloakCollarY(f);
    b.Result.PanelJoinY=collar;
    const float hem=std::max(.055f*f.Height,collar-.78f*f.Height*length);
    const auto neck=f.Section(collar);
    const auto head=f.Joint("Head");
    const auto crown=f.Height+.022f*f.Height;
    const auto shoulder=f.Shoulder+.018f*f.Height;
    const auto openArc=[&](float opening,auto sample,float v) {
        return b.SampleRing(columns+1,Charcoal,v,[&](float,unsigned i) {
            return sample(std::lerp(opening,2*Pi-opening,float(i)/columns));
        });
    };
    auto collarRing=openArc(.10f,[&](float a){
        return Vec3{(neck.Width+.018f)*width*std::sin(a),collar,neck.Z+(neck.Depth+.016f)*width*std::cos(a)};
    },0);
    b.Pin(collarRing);
    auto previous=collarRing;
    for (unsigned row=1;row<=22;++row) {
        const float t=float(row)/22;
        const float y=row==1 ? shoulder : std::lerp(shoulder,hem,float(row-1)/21);
        const auto torso=f.Section(std::min(y,f.Shoulder-.03f*f.Height));
        const float halfWidth=std::max(torso.Width+.027f,f.Joint("UpperArm.L").X+.056f)*(1+.32f*t)*width;
        const float depth=std::max(torso.Depth+.061f,.132f)*width*(1+.45f*t);
        auto ring=openArc(.12f+.31f*t,[&](float a){
            return Vec3{halfWidth*std::sin(a),y,torso.Z+depth*std::cos(a)};
        },t);
        b.Bridge(previous,ring,0,columns);
        previous=std::move(ring);
    }
    previous=collarRing;
    for (unsigned row=1;row<=12;++row) {
        const float t=float(row)/12;
        const float y=std::lerp(collar,crown,t);
        const float swell=std::sin(Pi*t);
        const auto shape=f.Section(std::min(y,f.Height-.013f*f.Height));
        const float opening=.14f+.85f*swell;
        auto ring=openArc(opening,[&](float a){
            const float radius=std::lerp(neck.Width+.014f,std::max(shape.Width+.028f,.047f*f.Height),Smooth(0.f,.42f,t));
            const float depth=std::lerp(neck.Depth+.017f,std::max(shape.Depth+.024f,.059f*f.Height),Smooth(0.f,.42f,t));
            const float taper=1-.87f*Smooth(.73f,1.f,t);
            return Vec3{radius*taper*width*std::sin(a),y,std::lerp(neck.Z,head.Z,t)+depth*taper*width*std::cos(a)};
        },t);
        b.Bridge(ring,previous,0,columns);
        b.Pin(ring);
        previous=std::move(ring);
    }
    const auto tip=b.VertexAt({0,crown+.002f,head.Z},Charcoal);
    for (unsigned i=0;i<columns;++i) { b.Tri(previous[i],previous[i+1],tip); }
    b.Pin({tip});
}
} // namespace

PatternScale GradePattern(const GarmentSpec& spec) {
    // The supplied GLBs have no manufacturer size chart. These are illustrative
    // per-size increments relative to the M pattern, prior to body clearance.
    // These catalog cuts share a GarmentStyle with another pattern. Identify the
    // original GLB by ModelAsset::ContentHash so renamed copies keep their cut
    // and an unrelated import with the same filename gets the generic pattern.
    constexpr std::uint64_t crewSweatshirt=0x824b0d680afa7020ULL, joggerPants=0x9a7840b4350884ebULL;
    constexpr std::uint64_t shortDenim=0x7fa007011b2ad58eULL, bluePolo=0x6fe7dc6e67237a11ULL;
    const auto source=spec.Source ? spec.Source->ContentHash : 0;
    const bool sweatshirt=spec.Style==GarmentStyle::Hoodie && source==crewSweatshirt;
    const bool joggers=spec.Style==GarmentStyle::WideLegJeans && source==joggerPants;
    const bool denimShorts=spec.Style==GarmentStyle::GymShorts && source==shortDenim;
    struct Step { float Width, Length, Sleeve; };
    const auto step=[&]() -> Step {
        switch (spec.Style) {
        case GarmentStyle::Hoodie: return sweatshirt ? Step{.042f,.027f,.020f} : Step{.047f,.030f,.021f};
        case GarmentStyle::CrewNeckTee: return source==bluePolo ? Step{.039f,.027f,.032f} : Step{.041f,.028f,.037f};
        case GarmentStyle::FittedTee: return {.032f,.022f,.035f};
        case GarmentStyle::DressShirt: return {.039f,.032f,.019f};
        case GarmentStyle::WideLegJeans: return joggers ? Step{.036f,.017f,0} : Step{.043f,.015f,0};
        case GarmentStyle::GymShorts: return denimShorts ? Step{.038f,.053f,0} : Step{.040f,.063f,0};
        default: return {.075f,.025f,.025f};
        }
    }();
    const auto& fit=spec.Fit;
    return {fit.WidthPercent*.01f*(1+fit.Size*step.Width), fit.LengthPercent*.01f*(1+fit.Size*step.Length),
            fit.LengthPercent*.01f*(1+fit.Size*step.Sleeve), sweatshirt, joggers, denimShorts};
}

GarmentPattern CutGarment(const GarmentFigure& figure, const GarmentSpec& spec) {
    PatternBuilder builder;
    const auto scale=GradePattern(spec);
    const float width=scale.Width, length=scale.Length;
    if (spec.Style==GarmentStyle::HoodedCloak) {
        HoodedCloak(builder,figure,width,length);
        return std::move(builder.Result);
    }
    switch (GetGarmentRegion(spec.Style)) {
    case GarmentRegion::UpperBody: Top(builder,figure,spec,scale); break;
    case GarmentRegion::LowerBody: Bottom(builder,figure,spec,scale); break;
    case GarmentRegion::Footwear: Shoes(builder,figure,spec,width,length); break;
    case GarmentRegion::Head: Headwear(builder,figure,spec.Style,width,length); break;
    case GarmentRegion::Hand: Bag(builder,figure,width,length); break;
    }
    return std::move(builder.Result);
}

void FinishGarmentMesh(MeshData& mesh,bool smoothSeams) {
    std::vector<Vec3> normals(mesh.Vertices.size());
    for (std::size_t i = 0; i < mesh.Indices.size(); i += 3) {
        const auto a = mesh.Indices[i], b = mesh.Indices[i+1], c = mesh.Indices[i+2];
        const auto normal = Cross(Sub(Point(mesh.Vertices[b]),Point(mesh.Vertices[a])),Sub(Point(mesh.Vertices[c]),Point(mesh.Vertices[a])));
        for (auto index : {a,b,c}) { normals[index] = Add(normals[index],normal); }
    }
    if (smoothSeams) {
        std::map<std::array<float,3>,Vec3> groups;
        for (std::size_t i=0;i<normals.size();++i) {
            auto& group=groups[mesh.Vertices[i].Position];
            group=Add(group,normals[i]);
        }
        for (std::size_t i=0;i<normals.size();++i) { normals[i]=groups.at(mesh.Vertices[i].Position); }
    }
    for (std::size_t i = 0; i < normals.size(); ++i) {
        const auto n = Unit(normals[i]);
        mesh.Vertices[i].Normal = {n.X,n.Y,n.Z};
        mesh.Vertices[i].Tangent = {1,0,0,0};
    }
}
} // namespace lv::detail
