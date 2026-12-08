#include "GarmentPatterns.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace lv::detail {
namespace {
constexpr float Pi = std::numbers::pi_v<float>;
constexpr unsigned Sides = 32;
using Ring = std::vector<std::uint32_t>;
using Color = std::array<float, 4>;
constexpr Color White{.94f,.94f,.91f,1}, Black{.08f,.085f,.095f,1}, Denim{.22f,.37f,.52f,1},
                Slate{.36f,.42f,.51f,1}, Sole{.79f,.78f,.73f,1}, Gold{.81f,.59f,.29f,1};

Vec3 Point(const Vertex& v) { return {v.Position[0],v.Position[1],v.Position[2]}; }
Vec3 Add(Vec3 a, Vec3 b) { return {a.X+b.X,a.Y+b.Y,a.Z+b.Z}; }
Vec3 Sub(Vec3 a, Vec3 b) { return {a.X-b.X,a.Y-b.Y,a.Z-b.Z}; }
Vec3 Scale(Vec3 v, float s) { return {v.X*s,v.Y*s,v.Z*s}; }
Vec3 Cross(Vec3 a, Vec3 b) { return {a.Y*b.Z-a.Z*b.Y,a.Z*b.X-a.X*b.Z,a.X*b.Y-a.Y*b.X}; }
Vec3 Unit(Vec3 v) {
    const auto length = std::hypot(v.X,v.Y,v.Z);
    return length > 1e-10f ? Scale(v,1/length) : Vec3{0,1,0};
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
    Ring Oval(GarmentSection s, float y, Color color, unsigned n = Sides, float pleat = 0) {
        return SampleRing(n,color,y,[=](float a, unsigned i) {
            const float r = 1 + pleat * (i%4 == 1 ? -1.f : i%4 == 2 ? .85f : .32f);
            return Vec3{s.X + s.Width*r*std::sin(a), y, s.Z + s.Depth*r*std::cos(a)};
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
    const auto size = [=](float bodyRadius) {
        const float delta = (bodyRadius+ease)*(width-1);
        return bodyRadius + (delta >= 0 ? ease+delta : std::max(.005f,ease*std::exp(delta/ease)));
    };
    s.Width = size(s.Width);
    s.Depth = size(s.Depth);
    return s;
}

void Top(PatternBuilder& b, const GarmentFigure& f, const GarmentSpec& spec, float width, float length) {
    const bool hoodie = spec.Style == GarmentStyle::Hoodie;
    const bool shirt = spec.Style == GarmentStyle::DressShirt;
    const bool fitted = spec.Style == GarmentStyle::FittedTee;
    const auto color = shirt ? Black : White;
    const Color trim = shirt ? Color{.13f,.14f,.16f,1} : Color{.81f,.82f,.80f,1};
    const float ease = hoodie ? .034f : fitted ? .020f : .028f;
    const auto shoulder = f.Joint("UpperArm.L");
    const auto neck = f.Joint("Neck");
    const float hem = std::max(f.Crotch+.015f,f.Shoulder-(f.Shoulder-(f.Hip+.04f))*length);
    const float armBottom = f.Shoulder - .085f*f.Height;
    const float neckY = neck.Y+.012f;
    auto collar = Expand(f.Section(neck.Y+.004f),width,.013f);
    auto previous = b.SampleRing(Sides,trim,0,[&](float a, unsigned) {
        const auto scoop = std::max(0.f,std::cos(a));
        return Vec3{collar.X + collar.Width*std::sin(a),neckY-(fitted ? .059f : shirt ? .007f : .028f)*scoop*scoop,
                    collar.Z + collar.Depth*std::cos(a)};
    });
    b.Pin(previous);
    const float upperY = f.Shoulder + .028f*f.Height;
    auto upper = Expand(f.Section(f.Shoulder-.031f*f.Height),width,ease);
    upper.Width = std::max(upper.Width,shoulder.X+.022f);
    auto top = b.Oval(upper,upperY,color);
    b.Bridge(previous,top);
    b.Pin(top);
    auto lower = Expand(f.Section(armBottom),width,ease);
    lower.Width = std::max(lower.Width,shoulder.X*.79f);
    auto bottom = b.Oval(lower,armBottom,color);
    constexpr unsigned edgeA = 5, edgeB = 11;
    b.Bridge(top,bottom,0,edgeA);
    b.Bridge(top,bottom,edgeB,edgeA+Sides/2);
    b.Bridge(top,bottom,edgeB+Sides/2);
    for (int side : {1,-1}) {
        const unsigned offset = side > 0 ? 0 : Sides/2;
        Ring join;
        for (unsigned j = edgeA+offset; j <= edgeB+offset; ++j) { join.push_back(top[j]); }
        for (unsigned j = edgeB+offset+1; j-- > edgeA+offset;) { join.push_back(bottom[j]); }
        const auto cuff = f.Joint(side > 0 ? "Palm.L" : "Palm.R");
        const float span = std::abs(cuff.X-shoulder.X*side);
        const float sleeve = std::min(span*.986f,span*(hoodie || shirt ? .94f : fitted ? .16f : .29f)*length);
        constexpr unsigned sleeveRows = 7;
        for (unsigned row = 1; row <= sleeveRows; ++row) {
            const float t = float(row)/sleeveRows;
            const float x = shoulder.X + std::lerp(.016f,sleeve,t);
            const auto arm = Expand(f.Arm(x),width,ease*(hoodie ? .99f : .79f));
            Ring ring;
            for (auto index : join) {
                const auto p = b.Read(index);
                const auto angle = std::atan2((p.Z-upper.Z)/upper.Depth,(p.Y-(upperY+armBottom)*.5f)/(upperY-armBottom));
                const float y = arm.X+arm.Width*std::cos(angle);
                const float z = arm.Z+arm.Depth*std::sin(angle);
                ring.push_back(b.VertexAt({x*side,y,z},row == sleeveRows ? trim : color,
                    angle/(2*Pi)+.5f,t));
            }
            if (row == 1) { b.Bridge(join,ring); }
            else { b.Bridge(previous,ring); }
            if (row == 1 || row == sleeveRows-1) { b.Pin(ring); }
            previous = std::move(ring);
        }
    }
    previous = std::move(bottom);
    constexpr unsigned rows = 10;
    for (unsigned row = 1; row <= rows; ++row) {
        const float t = float(row)/rows;
        const float y = std::lerp(armBottom,hem,t);
        auto section = Expand(f.Section(y),width,ease + (fitted ? 0 : .007f*t));
        auto ring = b.Oval(section,y,row == rows ? trim : color);
        b.Bridge(previous,ring);
        previous = std::move(ring);
    }
    if (hoodie) {
        const float z = collar.Z-.021f;
        const float h = (f.Height-neckY)*.59f;
        const float r = collar.Width+ .028f;
        Ring opening;
        for (unsigned row = 0; row < 6; ++row) {
            const float t = float(row)/5;
            auto ring = b.SampleRing(24,row == 0 ? trim : color,t,[=](float a, unsigned) {
                const float radius = std::lerp(1.f,.16f,t);
                return Vec3{r*radius*std::sin(a),neckY+h*(.61f+.55f*radius*std::cos(a)),
                            z-.10f*t-.037f*radius*std::cos(a)};
            });
            if (row) { b.Bridge(opening,ring); }
            else { b.Pin(ring); }
            opening = std::move(ring);
        }
        b.Cap(opening,{0,neckY+h*.61f,z-.121f},color,false);
        for (float side : {-1.f,1.f}) {
            const std::array cord{Vec3{side*.044f,neckY-.010f,collar.Z+collar.Depth+.003f},
                Vec3{side*.051f,neckY-.078f,upper.Z+upper.Depth+.012f},
                Vec3{side*.039f,neckY-.164f,upper.Z+upper.Depth+.017f}};
            b.Tube(cord,.0028f,trim,true);
        }
        const float y = std::lerp(hem,armBottom,.24f);
        const auto s = Expand(f.Section(y),width,ease+.006f);
        const std::array pocket{Vec3{-s.Width*.69f,y-.027f,s.Z+s.Depth*.77f},
            Vec3{-s.Width*.39f,y+.047f,s.Z+s.Depth*.94f},Vec3{s.Width*.39f,y+.047f,s.Z+s.Depth*.94f},
            Vec3{s.Width*.69f,y-.027f,s.Z+s.Depth*.77f}};
        b.Tube(pocket,.0035f,trim,true);
    } else if (shirt) {
        const auto edge = [&](float x,float y,float z) { return b.VertexAt({x,y,z},trim); };
        for (float side : {-1.f,1.f}) {
            const auto a=edge(side*.012f,neckY+.018f,collar.Z+collar.Depth);
            const auto c=edge(side*.086f,upperY-.025f,upper.Z+upper.Depth*.96f);
            const auto d=edge(side*.034f,upperY-.051f,upper.Z+upper.Depth*1.025f);
            b.Tri(a,c,d); b.Pin({a,c,d});
        }
        for (unsigned i = 0; i < 6; ++i) {
            const auto y = std::lerp(upperY-.065f,hem+.050f,float(i)/5);
            const auto s = Expand(f.Section(y),width,ease+.007f);
            const auto p = b.VertexAt({0,y,s.Z+s.Depth+.003f},trim);
            const auto q = b.VertexAt({-.005f,y+.005f,s.Z+s.Depth+.003f},trim);
            const auto r = b.VertexAt({.005f,y+.005f,s.Z+s.Depth+.003f},trim);
            b.Tri(p,r,q); b.Pin({p,q,r});
        }
    }
}

void Bottom(PatternBuilder& b, const GarmentFigure& f, GarmentStyle style, float width, float length) {
    const bool skirt = style == GarmentStyle::PleatedSkirt;
    const bool jeans = style == GarmentStyle::WideLegJeans;
    const auto color = skirt ? Slate : jeans ? Denim : Black;
    auto trim = color;
    for (int i = 0; i < 3; ++i) { trim[i] *= .76f; }
    const unsigned sides = skirt ? 64 : Sides;
    const float waist = f.Waist;
    const float end = skirt ? waist-(waist-f.Crotch+.14f*f.Height)*length : f.Crotch+.006f;
    auto previous = b.Oval(Expand(f.Section(waist),width,.009f),waist,trim,sides);
    b.Pin(previous);
    const float band = waist-.026f;
    auto ring = b.Oval(Expand(f.Section(band),width,.011f),band,trim,sides);
    b.Bridge(previous,ring); b.Pin(ring);
    previous = std::move(ring);
    constexpr unsigned rows = 10;
    for (unsigned row = 1; row <= rows; ++row) {
        const float t = float(row)/rows;
        const float y = std::lerp(band,end,t);
        auto profile = Expand(f.Section(y),width,.014f+(skirt ? .045f*t : .008f*t));
        if (skirt) { profile.Width += .047f*t; profile.Depth += .043f*t; }
        ring = b.Oval(profile,y,row == rows && skirt ? trim : color,sides,skirt ? .12f*t : 0);
        b.Bridge(previous,ring);
        previous = std::move(ring);
    }
    if (skirt) { return; }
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
        const auto hem = std::max(ankle.Y*.56f,end-(end-(jeans ? ankle.Y*.64f : knee.Y+.055f))*length);
        const auto upper = f.Section(end-.037f,side);
        constexpr unsigned legRows = 12;
        for (unsigned row = 1; row <= legRows; ++row) {
            const float t = float(row)/legRows;
            const float y = std::lerp(end,hem,t);
            auto s = Expand(f.Section(y,side),width,jeans ? .028f : .026f);
            if (jeans) {
                s.Width = std::max(s.Width,(upper.Width+.028f)*width*(.91f+.13f*t));
                s.Depth = std::max(s.Depth,(upper.Depth+.028f)*width*(.89f+.12f*t));
            }
            const float inside = std::max(.013f,std::abs(s.X)-.006f);
            auto next = b.SampleRing(static_cast<unsigned>(leg.size()),row == legRows ? trim : color,t,[=](float, unsigned i) {
                const float angle = -.53f + (side < 0 ? Pi : 0) + (i <= Sides/2 ? (Pi+1.06f)*i/(Sides/2) :
                    Pi+1.06f+(Pi-1.06f)*(i-Sides/2)/bridgeDivisions);
                const float sine = std::sin(angle);
                const float radius = sine*side < 0 ? std::min(s.Width,inside) : s.Width;
                return Vec3{s.X + radius*sine,y,s.Z + s.Depth*std::cos(angle)};
            });
            b.Bridge(leg,next);
            leg = std::move(next);
        }
    }
    const auto waistSection = Expand(f.Section(waist),width,.010f);
    if (!jeans) {
        for (float side : {-1.f,1.f}) {
            const float z = waistSection.Z+waistSection.Depth+.003f;
            const std::array tie{Vec3{0,waist-.017f,z},Vec3{side*.030f,waist-.005f,z+.010f},
                Vec3{side*.040f,waist-.026f,z+.010f},Vec3{side*.010f,waist-.025f,z+.010f},
                Vec3{side*.020f,waist-.063f,z+.012f}};
            b.Tube(tie,.0024f,White,true);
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
        auto previous = b.SampleRing(Sides,heel ? Black : Sole,0,[&](float a,unsigned) {
            return footprint(a,.93f,heel ? -.017f+.018f*std::max(0.f,-std::cos(a)) : -.020f);
        });
        b.Cap(previous,{x,-.019f,back+size*.52f},heel ? Black : Sole,false);
        constexpr std::array outline{1.f,.995f,.92f,.72f,.48f};
        for (std::size_t row = 0; row <= outline.size(); ++row) {
            auto next = b.SampleRing(Sides,row == 0 && !heel ? Sole : heel ? Black : White,float(row)/outline.size(),[&](float a,unsigned) {
                const float t = float(row)/outline.size();
                if (row == outline.size()) {
                    return Vec3{ankle.X+(r*.63f+.010f)*std::sin(a),ankle.Y*(heel ? .85f : .98f),
                                ankle.Z+size*.168f*std::cos(a)};
                }
                const float p = std::max(0.f,-std::cos(a));
                const float upper = row > 0 ? .018f : 0;
                auto point = footprint(a,outline[row],-.007f+upper+t*(heel ? .088f : .098f)+p*(heel ? .027f : .012f));
                point.Z -= .16f*size*t;
                return point;
            });
            b.Bridge(next,previous);
            previous = std::move(next);
        }
        if (heel) {
            b.Solid({x,-.015f,back+size*.085f},{r*.23f,.034f,size*.040f},Black,.49f);
        } else {
            for (int i = 0; i < 5; ++i) {
                const auto pos = back+size*(.43f+.055f*float(i));
                const auto y = .084f-.007f*i;
                const std::array lace{Vec3{x-r*.47f,y,pos-.003f},Vec3{x,y+.009f,pos},
                                      Vec3{x+r*.47f,y,pos+.003f}};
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
        Ring brim;
        Ring previous;
        for (unsigned row = 0; row < 10; ++row) {
            const float angle = .5f*Pi*float(row)/10;
            auto level = s;
            level.Width *= std::cos(angle);
            level.Depth *= std::cos(angle);
            const float height = (f.Height-base+.016f)*length;
            auto ring = b.Oval(level,base+height*std::sin(angle),Black);
            if (row) { b.Bridge(ring,previous); }
            else { brim = ring; }
            previous = std::move(ring);
        }
        b.Cap(previous,{s.X,base+(f.Height-base+.016f)*length,s.Z},Black,true);
        Ring bill;
        for (int i = -6; i <= 6; ++i) {
            const float t = i/6.f;
            const auto j = (i+int(Sides))%int(Sides);
            const auto p = b.Read(brim[j]);
            bill.push_back(b.VertexAt({p.X*1.09f,p.Y-.008f-.023f*t*t,p.Z+.075f*length*(1-.74f*t*t)},Black));
            if (i > -6) {
                const auto k = (j+int(Sides)-1)%int(Sides);
                b.Tri(brim[k],brim[j],bill.back());
                b.Tri(brim[k],bill.back(),bill[bill.size()-2]);
            }
        }
    } else if (style == GarmentStyle::Headphones) {
        const float y = std::lerp(head.Y,f.Height,.37f);
        const auto span = s.Width+.023f;
        std::vector<Vec3> band;
        for (int i = 0; i <= 20; ++i) {
            const float a = Pi*i/20;
            band.push_back({s.X+span*std::cos(a),y+(f.Height-y+.011f)*length*std::sin(a),s.Z});
        }
        b.Tube(band,.010f,Black);
        for (float side : {-1.f,1.f}) {
            b.Solid({s.X+side*(span-.007f),y,s.Z},{.023f,.043f,.037f},Slate,.69f);
            b.Solid({s.X+side*(span+.008f),y,s.Z},{.016f,.036f,.031f},Black,.75f);
        }
    } else {
        const float y = std::lerp(head.Y,f.Height,.46f);
        const auto face = f.Section(y);
        const float front = face.Z+face.Depth+.009f;
        for (float side : {-1.f,1.f}) {
            std::vector<Vec3> frame;
            const float center = side*s.Width*.54f;
            for (int i = 0; i <= 20; ++i) {
                const float a = 2*Pi*i/20;
                const auto rounded = [](float v) { return std::copysign(std::sqrt(std::abs(v)),v); };
                frame.push_back({center+s.Width*.445f*rounded(std::cos(a)),y+.023f*length*rounded(std::sin(a)),front});
            }
            b.Tube(frame,.0035f,Black);
            const std::array arm{Vec3{side*s.Width*.98f,y+.009f,front},
                Vec3{side*(s.Width+.008f),y+.010f,s.Z-.034f*length}, Vec3{side*s.Width,y-.005f,s.Z-.057f*length}};
            b.Tube(arm,.0031f,Black);
        }
        const std::array bridge{Vec3{-s.Width*.105f,y,front},Vec3{0,y+.009f,front+.002f},Vec3{s.Width*.105f,y,front}};
        b.Tube(bridge,.0032f,Black);
    }
}

void Bag(PatternBuilder& b, const GarmentFigure& f, float width, float length) {
    const auto palm = f.Joint("Palm.R");
    const Vec3 center{palm.X-.058f,palm.Y-.259f*length,palm.Z+.025f};
    b.Solid(center,{.145f*width,.110f*length,.049f*width},Black,.27f);
    b.Solid({center.X,center.Y+.052f*length,center.Z+.037f*width},{.140f*width,.057f*length,.022f*width},Black,.34f);
    for (float depth : {-.027f,.027f}) {
        std::vector<Vec3> handle;
        for (int i = 0; i <= 16; ++i) {
            const float a = Pi*i/16;
            handle.push_back({center.X+.085f*width*std::cos(a),center.Y+(.080f+.148f*std::sin(a))*length,center.Z+depth});
        }
        b.Tube(handle,.008f,Black);
    }
    b.Solid({center.X,center.Y+.021f*length,center.Z+.057f*width},{.019f,.012f,.006f},Gold,.43f);
}
} // namespace

GarmentPattern CutGarment(const GarmentFigure& figure, const GarmentSpec& spec) {
    PatternBuilder builder;
    const float width = spec.Fit.WidthPercent*.01f*(1 +.075f*spec.Fit.Size);
    const float length = spec.Fit.LengthPercent*.01f*(1 +.025f*spec.Fit.Size);
    switch (GetGarmentRegion(spec.Style)) {
    case GarmentRegion::UpperBody: Top(builder,figure,spec,width,length); break;
    case GarmentRegion::LowerBody: Bottom(builder,figure,spec.Style,width,length); break;
    case GarmentRegion::Footwear: Shoes(builder,figure,spec,width,length); break;
    case GarmentRegion::Head: Headwear(builder,figure,spec.Style,width,length); break;
    case GarmentRegion::Hand: Bag(builder,figure,width,length); break;
    }
    return std::move(builder.Result);
}

void FinishGarmentMesh(MeshData& mesh) {
    std::vector<Vec3> normals(mesh.Vertices.size());
    for (std::size_t i = 0; i < mesh.Indices.size(); i += 3) {
        const auto a = mesh.Indices[i], b = mesh.Indices[i+1], c = mesh.Indices[i+2];
        const auto normal = Cross(Sub(Point(mesh.Vertices[b]),Point(mesh.Vertices[a])),Sub(Point(mesh.Vertices[c]),Point(mesh.Vertices[a])));
        for (auto index : {a,b,c}) { normals[index] = Add(normals[index],normal); }
    }
    for (std::size_t i = 0; i < normals.size(); ++i) {
        const auto n = Unit(normals[i]);
        mesh.Vertices[i].Normal = {n.X,n.Y,n.Z};
        mesh.Vertices[i].Tangent = {1,0,0,0};
    }
}
} // namespace lv::detail
