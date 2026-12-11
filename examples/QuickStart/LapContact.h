#pragma once

#include <minvex/Scene.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace wardrobe {

// Project actual hand skin onto the leg and any fabric directly under it.
// The body and skinned clothes use the new animation sample. Simulated fabric
// uses the last completed surface in the wearer's local frame.
class LapContact {
public:
    LapContact(const lv::Scene& scene,lv::ObjectId wearer,const lv::EvaluatedPose& pose)
        : body_(*scene.GetObject(wearer).Model) {
        if (body_.Skins.empty() || body_.Meshes.empty() || body_.Meshes.front().Primitives.empty() ||
            !body_.Meshes.front().Primitives.front().HasSkinning) { return; }
        const auto& skin=body_.Skins.front();
        palette_.reserve(skin.Joints.size());
        for (std::size_t i=0;i<skin.Joints.size();++i) {
            palette_.push_back(pose.Global[skin.Joints[i]]*skin.InverseBindMatrices[i]);
        }
        const auto& mesh=body_.Meshes.front().Primitives.front().Geometry;
        skin_.reserve(mesh.Vertices.size());
        owners_.reserve(mesh.Vertices.size());
        for (const auto& v:mesh.Vertices) {
            skin_.push_back(Skin(v));
            const auto k=std::max_element(v.Weights.begin(),v.Weights.end())-v.Weights.begin();
            owners_.push_back(skin.Joints[v.Joints[k]]);
        }
        const auto inverse=scene.GetWorldTransform(wearer).InverseAffine();
        for (auto id:scene.ObjectIds()) {
            const auto& item=scene.GetObject(id);
            if (item.Parent!=wearer || !item.Visible || !item.Model || !item.Model->Garment) { continue; }
            const auto& spec=item.Model->Garment->Spec;
            if ((spec.Style==lv::GarmentStyle::Custom ? spec.Region : lv::GetGarmentRegion(spec.Style))!=lv::GarmentRegion::LowerBody) { continue; }
            const auto& surface=item.Model->Meshes.front().Primitives.front().Geometry;
            auto& layer=layers_.emplace_back();
            layer.Indices=surface.Indices;
            layer.Points.reserve(surface.Vertices.size());
            if (const auto cloth=scene.GetClothSurface(id);cloth && cloth->Vertices.size()==surface.Vertices.size()) {
                for (const auto& v:cloth->Vertices) {
                    layer.Points.push_back(inverse.TransformPoint({v.Position[0],v.Position[1],v.Position[2]}));
                }
            } else if (!item.Model->Skins.empty()) {
                const auto local=inverse*scene.GetWorldTransform(id);
                for (const auto& v:surface.Vertices) { layer.Points.push_back(local.TransformPoint(Skin(v))); }
            }
        }
    }

    std::optional<float> Lift(lv::JointId hand,lv::JointId hip,float offsetX,float offsetZ,bool* onFabric=nullptr) const {
        if (skin_.empty()) { return {}; }
        std::vector<lv::Vec3> samples;
        std::vector<char> leg(body_.Skeleton.Joints.size()),palm(leg.size());
        const auto under=[&](auto i,auto parent) {
            while (i!=lv::NoJoint && i!=parent) { i=body_.Skeleton.Joints[i].Parent; }
            return i==parent;
        };
        for (lv::JointId i=0;i<leg.size();++i) { leg[i]=under(i,hip); palm[i]=under(i,hand); }
        for (std::size_t i=0;i<skin_.size();++i) {
            if (!palm[owners_[i]]) { continue; }
            auto p=skin_[i];
            p.X+=offsetX;
            p.Z+=offsetZ;
            samples.push_back(p);
        }
        if (samples.empty()) { return {}; }
        std::ranges::sort(samples,{},&lv::Vec3::X);
        auto lo=samples.front(),hi=lo;
        for (auto p:samples) {
            lo.X=std::min(lo.X,p.X); lo.Z=std::min(lo.Z,p.Z);
            hi.X=std::max(hi.X,p.X); hi.Z=std::max(hi.Z,p.Z);
        }
        float lift=-std::numeric_limits<float>::infinity();
        const auto sample=[&](std::span<const lv::Vec3> points,std::span<const std::uint32_t> indices,bool bare) {
            if (points.empty()) { return; }
            for (std::size_t i=0;i<indices.size();i+=3) {
                if (bare && !leg[owners_[indices[i]]]) { continue; }
                const auto a=points[indices[i]],b=points[indices[i+1]],c=points[indices[i+2]];
                const auto x0=std::min({a.X,b.X,c.X}),x1=std::max({a.X,b.X,c.X});
                if (x1<lo.X || x0>hi.X) { continue; }
                const auto z0=std::min({a.Z,b.Z,c.Z}),z1=std::max({a.Z,b.Z,c.Z});
                if (z1<lo.Z || z0>hi.Z) { continue; }
                const float ux=b.X-a.X,uz=b.Z-a.Z,vx=c.X-a.X,vz=c.Z-a.Z;
                const float area=ux*vz-uz*vx;
                if (std::abs(area)<1e-11f) { continue; }
                auto it=std::ranges::lower_bound(samples,x0,{},&lv::Vec3::X);
                for (;it!=samples.end() && it->X<=x1;++it) {
                    const auto p=*it;
                    if (p.Z<z0 || p.Z>z1) { continue; }
                    const float u=((p.X-a.X)*vz-(p.Z-a.Z)*vx)/area;
                    const float v=(ux*(p.Z-a.Z)-uz*(p.X-a.X))/area;
                    if (u<0 || v<0 || u+v>1) { continue; }
                    const float gap=bare ? .0003f : .0015f;
                    const auto height=a.Y+(b.Y-a.Y)*u+(c.Y-a.Y)*v-p.Y+gap;
                    if (height>lift) {
                        lift=height;
                        if (onFabric) { *onFabric=!bare; }
                    }
                }
            }
        };
        sample(skin_,body_.Meshes.front().Primitives.front().Geometry.Indices,true);
        for (const auto& layer:layers_) { sample(layer.Points,layer.Indices,false); }
        if (!std::isfinite(lift)) { return {}; }
        return lift;
    }
private:
    lv::Vec3 Skin(const lv::Vertex& v) const {
        lv::Vec3 p;
        for (std::size_t k=0;k<v.Weights.size();++k) {
            if (v.Weights[k]<=0) { continue; }
            const auto q=palette_.at(v.Joints[k]).TransformPoint({v.Position[0],v.Position[1],v.Position[2]});
            p.X+=q.X*v.Weights[k]; p.Y+=q.Y*v.Weights[k]; p.Z+=q.Z*v.Weights[k];
        }
        return p;
    }
    struct Layer { std::span<const std::uint32_t> Indices; std::vector<lv::Vec3> Points; };
    const lv::ModelAsset& body_;
    std::vector<lv::Mat4> palette_;
    std::vector<lv::Vec3> skin_;
    std::vector<lv::JointId> owners_;
    std::vector<Layer> layers_;
};
} // namespace wardrobe
