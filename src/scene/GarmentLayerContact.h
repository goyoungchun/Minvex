#pragma once

#include <minvex/Cloth.h>

#include "ClothGeometry.h"

#include <span>

namespace lv::detail::cloth {

// Upper supporting planes of a fitted shoe in bind space. A cuff can rest
// on the tongue or pass down its sides. The same planes move with the foot,
// so no shoe triangles need to be skinned or searched during a cloth step.
class ShoeUpper {
public:
    ShoeUpper(const MeshData& mesh,std::uint16_t joint);
    void SetPose(std::span<const Mat4> palette,const Mat4& world);
    Vec3 Project(Vec3 point,float gap) const;

private:
    struct Plane { float X,Z,Height; };
    std::vector<Plane> Planes;
    Bounds Box;
    Mat4 World, Inverse;
    std::uint16_t Joint;
};

struct WaistFrame {
    Vector Center, Up, Side;
    double Seated, Scale;
};

class WaistContact {
public:
    WaistContact(const ClothSurface& inner,std::span<const std::uint32_t> indices,Bounds region,
                 const WaistFrame& frame,double gap);
    bool Settling() const { return Frame.Seated>0; }
    const Bounds& Area() const { return Region; }
    float Clearance() const { return static_cast<float>(Gap); }
    float Scale() const { return static_cast<float>(Frame.Scale); }
    Vec3 Project(Vec3 point,double hem,Vec3 guide) const;
    Vec3 Outward(Vec3 point) const;

private:
    static constexpr int Sectors=40, Rows=32;
    // Support directions in a vertical slice from the flank to the top of the lap.
    static constexpr std::array<std::array<double,2>,5> Normals{{{1,0},{.924,.383},{.707,.707},{.383,.924},{0,1}}};
    using Section=std::array<double,Normals.size()>;
    using Ring=std::array<Section,Sectors>;
    std::vector<Ring> Sections=std::vector<Ring>(Rows);
    double Base=0,Top=0,Step=.015;
    Bounds Region;
    WaistFrame Frame;
    Vector Front;
    double Gap;
    // A second set of sections follows rays angled out of the lap. At a
    // given angle and height a shin or knee further forward sits in a
    // different section, leaving the shirt free to settle against the hip.
    static constexpr int LapRows=100, LapSectors=80;
    static constexpr double LapStep=.010;
    using LapRing=std::array<double,LapSectors>;
    std::vector<LapRing> Lap;

    static double Slope(double front);
    struct LapPoint { double Angle, Row, Radius; };

    void CoverPanel(LapPoint a,LapPoint b,LapPoint c);

    void FitLap(std::span<const LapPoint> points,std::span<const std::uint32_t> indices);

    double Sector(Vector d) const;
};

} // namespace lv::detail::cloth
