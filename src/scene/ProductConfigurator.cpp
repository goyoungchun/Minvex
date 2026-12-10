#include <minvex/ProductConfigurator.h>
#include "core/JsonFile.h"

#include <algorithm>
#include <cmath>
#include <ranges>
#include <set>

namespace lv {
namespace {
using Json=nlohmann::json;
constexpr std::size_t CatalogLimit=128*1024,SelectionLimit=16*1024;

void Require(bool condition,std::string message) {
    if (!condition) { throw std::invalid_argument(std::move(message)); }
}

template<class T>
const T* Find(const std::vector<T>& values,std::string_view id) {
    const auto found=std::ranges::find(values,id,&T::Id);
    return found==values.end() ? nullptr : &*found;
}

template<class T>
Result<T> Fail(ErrorCode code,const std::exception& error,const std::filesystem::path& path={}) {
    return Result<T>::Failure({code,error.what(),"Check the catalog, model paths and compatible option IDs.",path});
}

void ValidateId(std::string_view id) {
    Require(!id.empty() && id.size()<=64 && std::ranges::all_of(id,[](char c) {
        return (c>='a' && c<='z') || (c>='0' && c<='9') || c=='-' || c=='_';
    }),"Catalog IDs use 1–64 lowercase Latin letters, digits, hyphens or underscores.");
}

void ValidateText(std::string_view value,std::size_t limit) {
    Require(!value.empty() && value.size()<=limit && value.find('\0')==std::string_view::npos,
        "Catalog names and paths need a nonempty bounded string without NUL.");
}

template<class T>
void ValidateEntries(const std::vector<T>& entries,std::size_t limit) {
    Require(entries.size()<=limit,"Too many options in the product catalog.");
    std::set<std::string_view> ids;
    for (const auto& entry : entries) {
        ValidateId(entry.Id);
        ValidateText(entry.Name,192);
        Require(ids.insert(entry.Id).second,"Duplicate product catalog ID: "+entry.Id);
    }
}

void ValidateCatalog(const ProductCatalog& catalog) {
    ValidateId(catalog.Id);
    ValidateText(catalog.Name,192);
    Require(!catalog.Model.empty(),"The catalog requires a product model.");
    ValidateEntries(catalog.Finishes,32);
    ValidateEntries(catalog.Slots,8);
    const auto unit=[](float v) { return std::isfinite(v) && v>=0 && v<=1; };
    for (const auto& finish : catalog.Finishes) {
        Require(finish.Id!="original","The original finish is predefined.");
        Require(unit(finish.Color.X) && unit(finish.Color.Y) && unit(finish.Color.Z) &&
            unit(finish.Metallic) && unit(finish.Roughness),"Finish factors must be in [0,1].");
    }
    for (const auto& slot : catalog.Slots) {
        ValidateEntries(slot.Options,16);
        ValidateText(slot.Anchor,256);
        (void)slot.Frame.Matrix().NormalMatrix();
        for (const auto& option : slot.Options) {
            Require(!option.Model.empty(),"A part option requires a model.");
            (void)option.Relative.Matrix().NormalMatrix();
            Require(option.AllowedFinishes.size()<=catalog.Finishes.size()+1,"Too many allowed finishes.");
            std::set<std::string_view> allowed;
            for (const auto& id : option.AllowedFinishes) {
                Require((id=="original" || Find(catalog.Finishes,id)) && allowed.insert(id).second,
                    "Unknown or repeated compatible finish: "+id);
            }
        }
    }
}

float Number(const Json& field) {
    Require(field.is_number(),"Expected a numeric product parameter.");
    const auto v=field.get<float>();
    Require(std::isfinite(v),"Product parameters must be finite.");
    return v;
}

Vec3 Vector(const Json& field) {
    Require(field.is_array() && field.size()==3,"Expected three coordinates.");
    return {Number(field[0]),Number(field[1]),Number(field[2])};
}

Transform ReadTransform(const Json& value) {
    Require(value.is_object(),"A product transform must be an object.");
    Transform result;
    if (value.contains("position")) { result.Position=Vector(value.at("position")); }
    if (value.contains("scale")) { result.Scale=Vector(value.at("scale")); }
    if (value.contains("rotation")) {
        const auto& r=value.at("rotation");
        Require(r.is_array() && r.size()==4,"Use an XYZW rotation quaternion.");
        result.Rotation={Number(r[0]),Number(r[1]),Number(r[2]),Number(r[3])};
    }
    return result;
}

std::filesystem::path ModelPath(const std::filesystem::path& base,const Json& field) {
    const auto text=field.get<std::string>();
    ValidateText(text,4096);
    const auto path=std::filesystem::path(std::u8string(text.begin(),text.end()));
    return (base/path).lexically_normal();
}

void Format(const Json& value,std::string_view tag) {
    Require(value.at("format").get_ref<const std::string&>()==tag && value.at("version")==1,
        "Unsupported product file format or version.");
}

bool SameFile(const std::filesystem::path& a,const std::filesystem::path& b) {
    if (a.empty() || b.empty()) { return false; }
    std::error_code error;
    return std::filesystem::weakly_canonical(a)==std::filesystem::weakly_canonical(b) ||
        std::filesystem::equivalent(a,b,error);
}

const std::string* PartChoice(const ProductSelection& selection,std::string_view slot) {
    const auto found=selection.Parts.find(slot);
    return found==selection.Parts.end() ? nullptr : &found->second;
}
}

Result<ProductCatalog> LoadProductCatalog(const std::filesystem::path& path) {
    try {
        const auto source=std::filesystem::absolute(path).lexically_normal();
        const auto base=source.parent_path();
        const auto root=detail::ReadJsonFile(source,CatalogLimit);
        Format(root,"MinvexProductCatalog");
        ProductCatalog catalog;
        catalog.Source=source;
        catalog.Id=root.at("id").get<std::string>();
        catalog.Name=root.at("name").get<std::string>();
        catalog.Model=ModelPath(base,root.at("model"));
        const auto& material=root.at("material");
        Require(material.is_number_unsigned() && material<=UINT32_MAX,"A material index must be a nonnegative integer.");
        catalog.Material=material.get<std::size_t>();
        const auto& finishes=root.at("finishes");
        const auto& slots=root.at("slots");
        Require(finishes.is_array() && finishes.size()<=32 && slots.is_array() && slots.size()<=8,"Invalid product catalog lists.");
        for (const auto& entry : finishes) {
            catalog.Finishes.push_back({entry.at("id").get<std::string>(),entry.at("name").get<std::string>(),
                Vector(entry.at("color")),Number(entry.at("metallic")),Number(entry.at("roughness"))});
        }
        for (const auto& entry : slots) {
            auto& slot=catalog.Slots.emplace_back();
            slot.Id=entry.at("id").get<std::string>();
            slot.Name=entry.at("name").get<std::string>();
            slot.Anchor=entry.at("anchor").get<std::string>();
            if (entry.contains("frame")) { slot.Frame=ReadTransform(entry.at("frame")); }
            const auto& options=entry.at("options");
            Require(options.is_array() && options.size()<=16,"Invalid slot options.");
            for (const auto& value : options) {
                auto& option=slot.Options.emplace_back();
                option.Id=value.at("id").get<std::string>();
                option.Name=value.at("name").get<std::string>();
                option.Model=ModelPath(base,value.at("model"));
                if (value.contains("relative")) { option.Relative=ReadTransform(value.at("relative")); }
                if (value.contains("finishes")) { option.AllowedFinishes=value.at("finishes").get<std::vector<std::string>>(); }
            }
        }
        ValidateCatalog(catalog);
        return Result<ProductCatalog>::Success(std::move(catalog));
    } catch (const std::exception& error) {
        return Fail<ProductCatalog>(ErrorCode::InvalidData,error,path);
    }
}

ProductConfigurator::ProductConfigurator(Scene& scene,ObjectId product,AssetRegistry& assets,ProductCatalog catalog)
    : scene_(scene),product_(product),assets_(assets),catalog_(std::move(catalog)),model_(scene.GetObject(product).Model),
      original_(scene.GetMaterial(product,catalog_.Material)),
      hadOverride_(scene.GetObject(product).MaterialOverrides.contains(catalog_.Material)) {
    ValidateCatalog(catalog_);
    Require(model_ && SameFile(model_->SourcePath,catalog_.Model),"Bind the model named by the product catalog.");
    for (const auto& slot : catalog_.Slots) {
        SkeletonSocket socket{"product_"+catalog_.Id+"_"+slot.Id,slot.Anchor,slot.Frame};
        ValidateSkeletonSocket(model_->Skeleton,socket);
        slots_.push_back({std::move(socket)});
    }
}

void ProductConfigurator::ValidateBinding() const {
    Require(scene_.GetObject(product_).Model==model_,"The product model changed. Bind a new configurator.");
}

ObjectId ProductConfigurator::Mounted(std::string_view slot) const {
    const auto* found=Find(catalog_.Slots,slot);
    if (!found) { throw std::invalid_argument("Unknown product slot."); }
    return slots_.at(found-catalog_.Slots.data()).Mounted;
}

Result<void> ProductConfigurator::Check(const ProductSelection& selection) const {
    try {
        ValidateBinding();
        Require(selection.Finish=="original" || Find(catalog_.Finishes,selection.Finish),"Unknown product finish.");
        for (const auto& [slotId,optionId] : selection.Parts) {
            const auto* slot=Find(catalog_.Slots,slotId);
            Require(slot!=nullptr,"Unknown product slot: "+slotId);
            const auto* option=Find(slot->Options,optionId);
            Require(option!=nullptr,"Unknown part option in "+slot->Name+".");
            Require(option->AllowedFinishes.empty() || std::ranges::find(option->AllowedFinishes,selection.Finish)!=option->AllowedFinishes.end(),
                option->Name+" is incompatible with the selected finish.");
        }
        return Result<void>::Success();
    } catch (const std::exception& error) {
        return Fail<void>(ErrorCode::InvalidArgument,error);
    }
}

ObjectId ProductConfigurator::Prepare(std::size_t slotIndex,const ProductPartOption& option) {
    auto& slot=slots_[slotIndex];
    if (const auto found=slot.Prepared.find(option.Id);found!=slot.Prepared.end()) {
        const auto& object=scene_.GetObject(found->second);
        Require(object.Parent==product_ && object.AttachmentSocket==slot.Socket.Name,"A configured part was moved out of its slot.");
        return found->second;
    }
    const auto model=assets_.LoadModel(option.Model);
    const SkeletonSocket* existing=nullptr;
    try { existing=&scene_.GetSocket(product_,slot.Socket.Name); }
    catch (const std::invalid_argument&) {}
    if (existing) {
        Require(existing->Joint==slot.Socket.Joint &&
            existing->LocalTransform.Matrix().Elements==slot.Socket.LocalTransform.Matrix().Elements,"A product socket name is already in use.");
    } else {
        scene_.SetSocket(product_,slot.Socket);
    }
    const auto entry=slot.Prepared.try_emplace(option.Id,NoObject).first;
    try {
        entry->second=scene_.CreateAttachmentNode(product_,slot.Socket.Name,option.Relative,option.Name);
        scene_.SetVisible(entry->second,false);
        scene_.SetModel(entry->second,model);
    } catch (...) {
        const auto staged=entry->second;
        slot.Prepared.erase(entry);
        if (staged) { scene_.RemoveObject(staged); }
        throw;
    }
    return entry->second;
}

Result<void> ProductConfigurator::Apply(ProductSelection selection) {
    if (auto valid=Check(selection);!valid) { return valid; }
    if (selection==selection_) { return Result<void>::Success(); }
    try {
        std::vector<ObjectId> next(slots_.size());
        for (std::size_t i=0;i<slots_.size();++i) {
            if (slots_[i].Mounted) { (void)scene_.GetObject(slots_[i].Mounted); }
            const auto& slot=catalog_.Slots[i];
            if (const auto* choice=PartChoice(selection,slot.Id)) { next[i]=Prepare(i,*Find(slot.Options,*choice)); }
        }
        if (selection.Finish!=selection_.Finish) {
            if (const auto* finish=Find(catalog_.Finishes,selection.Finish)) {
                auto material=original_;
                material.BaseColor[0]=finish->Color.X;
                material.BaseColor[1]=finish->Color.Y;
                material.BaseColor[2]=finish->Color.Z;
                material.MetallicFactor=finish->Metallic;
                material.RoughnessFactor=finish->Roughness;
                scene_.SetMaterial(product_,catalog_.Material,material);
            } else if (hadOverride_) {
                scene_.SetMaterial(product_,catalog_.Material,original_);
            } else {
                scene_.ResetMaterial(product_,catalog_.Material);
            }
        }
        for (std::size_t i=0;i<slots_.size();++i) {
            auto& mounted=slots_[i].Mounted;
            if (mounted==next[i]) { continue; }
            if (mounted) { scene_.SetVisible(mounted,false); }
            if (next[i]) { scene_.SetVisible(next[i],true); }
            mounted=next[i];
        }
        selection_=std::move(selection);
        return Result<void>::Success();
    } catch (const ImportError& error) {
        return Fail<void>(ErrorCode::AssetLoad,error);
    } catch (const std::exception& error) {
        return Fail<void>(ErrorCode::InvalidState,error);
    }
}

Result<void> ProductConfigurator::Save(const std::filesystem::path& path) const {
    try {
        ValidateBinding();
        Require(model_->ContentHash!=0,"The product has no imported content identity.");
        Require(!SameFile(path,catalog_.Source) && !SameFile(path,catalog_.Model),"Cannot overwrite the catalog or product model.");
        const auto protect=[&](const ModelAsset& asset) {
            for (const auto& dependency : asset.Dependencies) {
                Require(!SameFile(path,dependency),"Cannot overwrite a model dependency.");
            }
        };
        protect(*model_);
        for (std::size_t i=0;i<slots_.size();++i) {
            for (const auto& option : catalog_.Slots[i].Options) {
                Require(!SameFile(path,option.Model),"Cannot overwrite a catalog part model.");
            }
            for (const auto& [id,object] : slots_[i].Prepared) {
                (void)id;
                if (scene_.Contains(object)) {
                    if (const auto& model=scene_.GetObject(object).Model) { protect(*model); }
                }
            }
        }
        if (std::filesystem::exists(path)) {
            Format(detail::ReadJsonFile(path,SelectionLimit),"MinvexProductSelection");
        }
        const Json root{{"format","MinvexProductSelection"},{"version",1},{"catalog",catalog_.Id},
            {"product",std::to_string(model_->ContentHash)},{"finish",selection_.Finish},{"parts",selection_.Parts}};
        detail::WriteJsonFile(root,path,SelectionLimit);
        return Result<void>::Success();
    } catch (const std::exception& error) {
        return Fail<void>(ErrorCode::SceneIo,error,path);
    }
}

Result<void> ProductConfigurator::Load(const std::filesystem::path& path) {
    try {
        const auto root=detail::ReadJsonFile(path,SelectionLimit);
        Format(root,"MinvexProductSelection");
        Require(model_->ContentHash && root.at("catalog")==catalog_.Id &&
            root.at("product")==std::to_string(model_->ContentHash),"The selection belongs to a different product or catalog.");
        Require(root.at("parts").is_object() && root.at("parts").size()<=slots_.size(),"Invalid product part selections.");
        auto applied=Apply({root.at("finish").get<std::string>(),root.at("parts").get<decltype(selection_.Parts)>()});
        if (applied) { return applied; }
        auto error=std::move(applied).Error();
        error.SourcePath=path;
        return Result<void>::Failure(std::move(error));
    } catch (const std::exception& error) {
        return Fail<void>(ErrorCode::InvalidData,error,path);
    }
}

} // namespace lv
