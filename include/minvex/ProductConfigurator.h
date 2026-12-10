#pragma once

#include <minvex/Scene.h>

namespace lv {

struct ProductFinish {
    std::string Id, Name;
    Vec3 Color{1,1,1}; // Linear base color multiplier. Preserves texture and alpha.
    float Metallic=0, Roughness=.5f;
};

struct ProductPartOption {
    std::string Id, Name;
    std::filesystem::path Model;
    Transform Relative;
    std::vector<std::string> AllowedFinishes; // Empty permits every finish.
};

struct ProductSlot {
    std::string Id, Name, Anchor; // Anchor is a uniquely named GLB node.
    Transform Frame;
    std::vector<ProductPartOption> Options;
};

struct ProductCatalog {
    std::string Id, Name;
    std::filesystem::path Model;
    std::size_t Material=0;
    std::vector<ProductFinish> Finishes;
    std::vector<ProductSlot> Slots;
    std::filesystem::path Source; // Populated by LoadProductCatalog.
};
Result<ProductCatalog> LoadProductCatalog(const std::filesystem::path& path);

struct ProductSelection {
    std::string Finish="original";
    std::map<std::string,std::string,std::less<>> Parts; // Slot ID to option ID. Missing leaves a slot empty.
    bool operator==(const ProductSelection&) const = default;
};

// Bound to one model instance. The Scene and registry must outlive the configurator.
// Use on the Scene owner thread. Mounted parts and generated sockets live in the Scene.
class ProductConfigurator {
public:
    ProductConfigurator(Scene& scene,ObjectId product,AssetRegistry& assets,ProductCatalog catalog);
    ProductConfigurator(const ProductConfigurator&) = delete;
    ProductConfigurator& operator=(const ProductConfigurator&) = delete;

    const ProductCatalog& Catalog() const noexcept { return catalog_; }
    const ProductSelection& Selection() const noexcept { return selection_; }
    ObjectId Mounted(std::string_view slot) const;
    Result<void> Check(const ProductSelection& selection) const;
    Result<void> Apply(ProductSelection selection);
    Result<void> Save(const std::filesystem::path& path) const;
    Result<void> Load(const std::filesystem::path& path);

private:
    struct SlotState {
        SkeletonSocket Socket;
        std::map<std::string,ObjectId,std::less<>> Prepared;
        ObjectId Mounted=NoObject;
    };
    ObjectId Prepare(std::size_t slot,const ProductPartOption& option);
    void ValidateBinding() const;
    Scene& scene_;
    ObjectId product_;
    AssetRegistry& assets_;
    ProductCatalog catalog_;
    ModelHandle model_;
    MaterialAsset original_;
    bool hadOverride_;
    ProductSelection selection_;
    std::vector<SlotState> slots_;
};

} // namespace lv
