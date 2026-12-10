#include <minvex/ModelComparison.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <unordered_map>

namespace lv {
namespace {

struct Digest {
    std::uint64_t Value=14695981039346656037ull;
    void Word(std::uint64_t value) { Value=(Value^value)*1099511628211ull; }
    void Float(float value) { Word(value==0 ? 0 : std::bit_cast<std::uint32_t>(value)); }
    template<std::size_t N>
    void Floats(const std::array<float,N>& values) { for (float value : values) { Float(value); } }
};

struct MeshComparison {
    Bounds BoundsInMesh;
    std::uint64_t Mesh=0,Materials=0;
};

// Per-asset cache avoids re-reading geometry and textures used by multiple nodes.
class AssetDigests {
public:
    explicit AssetDigests(const ModelAsset& model) : model_(model),meshes_(model.Meshes.size()),
        materials_(model.Materials.size()),textures_(model.Textures.size()),images_(model.Images.size()) {}

    const MeshComparison& Mesh(std::size_t index) {
        auto& cached=meshes_.at(index);
        if (cached) { return *cached; }
        const auto& mesh=model_.Meshes.at(index);
        Digest geometry,materials;
        Bounds bounds{};
        bool first=true;
        geometry.Word(mesh.Primitives.size());
        geometry.Word(mesh.MorphWeights.size());
        for (const float weight : mesh.MorphWeights) { geometry.Float(weight); }
        for (const auto& primitive:mesh.Primitives) {
            materials.Word(Material(primitive.MaterialIndex));
            geometry.Word(primitive.HasSkinning);
            geometry.Word(primitive.Geometry.Vertices.size());
            geometry.Word(primitive.Geometry.Indices.size());
            for (const auto& vertex:primitive.Geometry.Vertices) {
                const auto& p=vertex.Position;
                if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) {
                    throw std::invalid_argument("Model comparison requires finite vertex positions.");
                }
                if (first) { bounds={{p[0],p[1],p[2]},{p[0],p[1],p[2]}};first=false; }
                bounds.Min={std::min(bounds.Min.X,p[0]),std::min(bounds.Min.Y,p[1]),std::min(bounds.Min.Z,p[2])};
                bounds.Max={std::max(bounds.Max.X,p[0]),std::max(bounds.Max.Y,p[1]),std::max(bounds.Max.Z,p[2])};
                geometry.Floats(p);
                geometry.Floats(vertex.Normal);
                geometry.Floats(vertex.Color);
                geometry.Floats(vertex.TexCoord);
                geometry.Floats(vertex.Tangent);
                for (const auto joint : vertex.Joints) { geometry.Word(joint); }
                geometry.Floats(vertex.Weights);
            }
            for (const auto value:primitive.Geometry.Indices) { geometry.Word(value); }
            geometry.Word(primitive.MorphTargets.size());
            for (const auto& morph : primitive.MorphTargets) {
                for (const auto* channel : {&morph.PositionDeltas,&morph.NormalDeltas,&morph.TangentDeltas}) {
                    geometry.Word(channel->size());
                    for (const auto delta : *channel) {
                        geometry.Float(delta.X);geometry.Float(delta.Y);geometry.Float(delta.Z);
                    }
                }
            }
        }
        if (first) { throw std::invalid_argument("Model comparison requires a renderable mesh for every part."); }
        return cached.emplace(MeshComparison{bounds,geometry.Value,materials.Value});
    }

private:
    std::uint64_t Image(std::size_t index) {
        auto& cached=images_.at(index);
        if (cached) { return *cached; }
        const auto& image=model_.Images.at(index);
        Digest digest;
        digest.Word(image.Width);
        digest.Word(image.Height);
        for (const auto byte : image.Rgba) { digest.Word(byte); }
        return *(cached=digest.Value);
    }

    std::uint64_t Texture(std::size_t index) {
        auto& cached=textures_.at(index);
        if (cached) { return *cached; }
        const auto& texture=model_.Textures.at(index);
        Digest digest;
        digest.Word(Image(texture.ImageIndex));
        digest.Word(static_cast<unsigned>(texture.WrapU));
        digest.Word(static_cast<unsigned>(texture.WrapV));
        digest.Word(static_cast<unsigned>(texture.MinFilter));
        digest.Word(static_cast<unsigned>(texture.MagFilter));
        digest.Word(static_cast<unsigned>(texture.MipFilter));
        digest.Word(texture.UseMipmaps);
        return *(cached=digest.Value);
    }

    std::uint64_t Material(std::size_t index) {
        auto& cached=materials_.at(index);
        if (cached) { return *cached; }
        const auto& material=model_.Materials.at(index);
        Digest digest;
        digest.Floats(material.BaseColor);
        digest.Word(static_cast<unsigned>(material.Shading));
        for (const auto flag : {material.Unlit,material.DoubleSided,material.AlphaBlend}) { digest.Word(flag); }
        for (const float value : {material.AlphaCutoff,material.NormalScale,material.MetallicFactor,material.RoughnessFactor,
                 material.EmissiveFactor.X,material.EmissiveFactor.Y,material.EmissiveFactor.Z,
                 material.EmissiveStrength,material.OcclusionStrength}) {
            digest.Float(value);
        }
        for (const auto texture : {material.BaseColorTexture,material.NormalTexture,material.MetallicRoughnessTexture,
                 material.EmissiveTexture,material.OcclusionTexture}) {
            digest.Word(texture.has_value());
            if (texture) { digest.Word(Texture(*texture)); }
        }
        return *(cached=digest.Value);
    }

    const ModelAsset& model_;
    std::vector<std::optional<MeshComparison>> meshes_;
    std::vector<std::optional<std::uint64_t>> materials_,textures_,images_;
};

struct Part {
    ComparedPart Value;
    std::string_view NodeName,MeshName;
    std::size_t Path=0;
    std::uint64_t Mesh=0,Materials=0;
};

using PathTable=std::map<std::pair<std::size_t,std::string_view>,std::size_t>;

std::vector<Part> ReadParts(const ModelAsset& model,PathTable& table) {
    AssetDigests digests(model);
    std::vector<std::size_t> paths(model.Nodes.size());
    std::vector<std::size_t> chain;
    std::vector<Part> result;
    result.reserve(model.Parts.size());
    for (std::size_t i=0;i<model.Parts.size();++i) {
        const auto& part=model.Parts[i];
        const auto& mesh=digests.Mesh(part.MeshIndex);
        (void)part.Transform.NormalMatrix();
        Part item{{i,mesh.BoundsInMesh,part.Transform},{},model.Meshes.at(part.MeshIndex).Name,
            0,mesh.Mesh,mesh.Materials};
        Digest shape{mesh.Mesh};
        shape.Word(part.SkinIndex.has_value());
        if (part.Node!=NoJoint) {
            const auto& node=model.Nodes.at(part.Node);
            item.NodeName=node.Name;
            for (auto cursor=std::optional<std::size_t>(part.Node);cursor && !paths.at(*cursor);cursor=model.Nodes.at(*cursor).Parent) {
                if (chain.size()==256) { throw std::invalid_argument("Invalid or excessively deep model hierarchy."); }
                chain.push_back(*cursor);
            }
            for (auto it=chain.rbegin();it!=chain.rend();++it) {
                const auto& n=model.Nodes.at(*it);
                const auto parent=n.Parent ? paths.at(*n.Parent) : 0;
                paths[*it]=table.try_emplace({parent,n.Name},table.size()+1).first->second;
            }
            chain.clear();
            if (!node.Name.empty()) { item.Path=paths[part.Node]; }
            for (const float weight : node.MorphWeights) { shape.Float(weight); }
        }
        item.Mesh=shape.Value;
        result.push_back(item);
    }
    return result;
}

struct Match {
    std::optional<std::size_t> Index;
    bool Ambiguous=false;
};

template<class KeyOf>
void MatchUnique(const std::vector<Part>& before,const std::vector<Part>& after,KeyOf keyOf,
                 std::vector<Match>& left,std::vector<Match>& right) {
    using Key=decltype(keyOf(Part{}));
    struct Group { std::size_t Before=0,After=0,Left=0,Right=0; };
    std::unordered_map<Key,Group> groups;
    for (std::size_t i=0;i<before.size();++i) {
        if (const auto key=keyOf(before[i]);key!=Key{} && !left[i].Index) {
            auto& group=groups[key];
            ++group.Before;
            group.Left=i;
        }
    }
    for (std::size_t i=0;i<after.size();++i) {
        if (const auto key=keyOf(after[i]);key!=Key{} && !right[i].Index) {
            auto& group=groups[key];
            ++group.After;
            group.Right=i;
        }
    }
    for (const auto& [key,group] : groups) {
        (void)key;
        if (group.Before==1 && group.After==1 && !left[group.Left].Index && !right[group.Right].Index) {
            left[group.Left].Index=group.Right;
            right[group.Right].Index=group.Left;
        }
    }
    const auto markAmbiguity=[&](const std::vector<Part>& parts,std::vector<Match>& matches) {
        for (std::size_t i=0;i<parts.size();++i) {
            if (const auto key=keyOf(parts[i]);key!=Key{} && !matches[i].Index) {
                const auto& group=groups.at(key);
                matches[i].Ambiguous|=group.Before && group.After;
            }
        }
    };
    markAmbiguity(before,left);
    markAmbiguity(after,right);
}

bool Moved(const Mat4& a,const Mat4& b,const ModelComparisonOptions& options) {
    for (std::size_t i=0;i<16;++i) {
        const double x=a.Elements[i],y=b.Elements[i];
        const double tolerance=i>=12 && i<=14 ? options.PositionTolerance :
            options.LinearTolerance*std::max({1.,std::abs(x),std::abs(y)});
        if (std::abs(x-y)>tolerance) { return true; }
    }
    return false;
}

std::string Name(const Part& part) {
    if (!part.NodeName.empty()) { return std::string(part.NodeName); }
    if (!part.MeshName.empty()) { return std::string(part.MeshName); }
    return "Unnamed part "+std::to_string(part.Value.Index+1);
}

PartChange Difference(const Part& before,const Part& after,const ModelComparisonOptions& options) {
    unsigned flags=0;
    if (Moved(before.Value.Transform,after.Value.Transform,options)) { flags|=static_cast<unsigned>(PartChange::Moved); }
    if (before.Mesh!=after.Mesh) { flags|=static_cast<unsigned>(PartChange::Mesh); }
    if (before.Materials!=after.Materials) { flags|=static_cast<unsigned>(PartChange::Material); }
    return static_cast<PartChange>(flags);
}

PartChange Unmatched(const Part& part,const Match& match,PartChange side) {
    return match.Ambiguous || (part.NodeName.empty() && part.MeshName.empty()) ? PartChange::Unresolved : side;
}

} // namespace

Result<std::vector<ModelPartComparison>> CompareModelVersions(const ModelAsset& before,const ModelAsset& after,
                                                             const ModelComparisonOptions& options) {
    try {
        if (!std::isfinite(options.PositionTolerance) || options.PositionTolerance<0 ||
            !std::isfinite(options.LinearTolerance) || options.LinearTolerance<0) {
            throw std::invalid_argument("Comparison tolerances must be finite and nonnegative.");
        }
        PathTable paths;
        const auto previous=ReadParts(before,paths);
        const bool same=&before==&after;
        const auto current=same ? previous : ReadParts(after,paths);
        std::vector<Match> left(previous.size()),right(current.size());
        if (same) {
            for (std::size_t i=0;i<left.size();++i) { left[i].Index=right[i].Index=i; }
        } else {
            MatchUnique(previous,current,[](const Part& part) { return part.Path; },left,right);
            MatchUnique(previous,current,[](const Part& part) { return part.NodeName; },left,right);
            MatchUnique(previous,current,[](const Part& part) {
                return part.NodeName.empty() ? part.MeshName : std::string_view{};
            },left,right);
        }
        std::vector<ModelPartComparison> result;
        result.reserve(left.size()+right.size());
        for (std::size_t i=0;i<current.size();++i) {
            const auto& part=current[i];
            ModelPartComparison row{Name(part),std::nullopt,part.Value,Unmatched(part,right[i],PartChange::Added)};
            if (right[i].Index) {
                const auto& old=previous[*right[i].Index];
                row.Before=old.Value;
                row.Changes=Difference(old,part,options);
            }
            result.push_back(std::move(row));
        }
        for (std::size_t i=0;i<previous.size();++i) {
            if (!left[i].Index) {
                const auto& part=previous[i];
                result.push_back({Name(part),part.Value,std::nullopt,Unmatched(part,left[i],PartChange::Removed)});
            }
        }
        return Result<std::vector<ModelPartComparison>>::Success(std::move(result));
    } catch (const std::bad_alloc& error) {
        return Result<std::vector<ModelPartComparison>>::Failure({ErrorCode::InsufficientResource,error.what(),
            "Compare smaller models.",{}});
    } catch (const std::exception& error) {
        return Result<std::vector<ModelPartComparison>>::Failure({ErrorCode::InvalidData,error.what(),
            "Check the imported model geometry, hierarchy, and comparison tolerances.",{}});
    }
}

} // namespace lv
