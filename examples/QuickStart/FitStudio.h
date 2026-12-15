#pragma once
#include "FitMotion.h"
#include <minvex/FitReview.h>

// A and B share source meshes, never per-wearer materials or graded sizes.
// The studio is in metres. Garment dimensions displayed by the viewer are cm.
namespace fitting {
using namespace lv;
using studio::Color;
using studio::Parts;
inline constexpr Color Brass{.76f,.44f,.16f,1}, Limestone{.67f,.61f,.52f,1};
inline constexpr Color Walnut{.26f,.119f,.056f,1}, Charcoal{.052f,.071f,.079f,1};
inline constexpr Color Glaze{.09f,.24f,.25f,1}, Clay{.57f,.28f,.17f,1};

inline void Showroom(Scene& scene) {
    studio::Lighting(scene);
    scene.Sun={{.61f,-1,-.69f},{1,.96f,.89f},2.75f,.016f};
    scene.RectLights[0].Intensity=6.f;
    scene.PointLights.push_back({{1.45f,2.34f,1.5f},{1,.86f,.65f},5.f,4.9f});
    scene.SetEnvironmentLighting({.Intensity=.55f,.Studio=true});
    Parts wall,stage;
    wall.Box({0,1.55f,-.90f},{8,3.4f,.18f},Limestone);
    stage.Box({0,-.18f,0},{12,.09f,10},Limestone,0,.05f,.58f);
    wall.Box({0,-.08f,-.79f},{8,.1f,.067f},Brass,0,.79f,.32f);
    const auto front=studio::Rotate({1,0,0},studio::Pi*.5f);
    for (float side:{-1.f,1.f}) {
        const float x=side*.691f;
        // Nested arched wall panels. Flat seams meet at the circle diameter.
        for (int layer=0;layer<3;++layer) {
            const float r=.632f-.018f*layer,z=-.78f+.032f*layer;
            const auto color=layer==0 ? Charcoal : layer==1 ? Brass : side<0 ? Glaze : Clay;
            const float metal=layer==1?.71f:0.f;
            wall.Cylinder({x,1.306f,z},r,.05f,color,metal,.49f,front);
            wall.Box({x,.60f,z+.001f},{2*r,1.412f,.05f},color,0,metal,.49f);
        }
        for (int j=0;j<23;++j) {
            wall.Box({side*(1.407f+.065f*j),1.49f,-.74f},{.041f,3.17f,.12f},Walnut,.006f);
        }
        stage.Cylinder({x,-.091f,0},.51f,.088f,Charcoal,.32f,.45f,{},.008f);
        stage.Cylinder({x,-.048f,0},.509f,.014f,Brass,.79f,.32f,{},.002f);
        stage.Cylinder({x,-.021f,0},.525f,.042f,Limestone,.07f,.51f,{},.009f);
        stage.Cylinder({x,.0006f,0},.486f,.001f,Brass,.79f,.32f,{},0,.482f);
    }
    scene.SetUserKey(wall.Add(scene,"Arched panels"),"studio.wall");
    scene.SetUserKey(stage.Add(scene,"Brass and travertine plinths"),"studio.stage");
}

inline Camera View(bool controls=false) {
    Camera camera;
    camera.Projection=CameraProjection::Orthographic;
    camera.OrthographicHeight=2.30f;
    camera.Target={controls?-.39f:0.f,.942f,0};
    camera.Position={camera.Target.X,1.32f,5.1f};
    camera.NearPlane=.02f;
    camera.FarPlane=26;
    return camera;
}

struct Look {
    HumanPreset Body=HumanPreset::Male;
    int Top=0, Pants=0, Size=0, Finish=0;
    float Chest=0;
    int PantsSize=0, PantsFinish=1;
    float Waist=0, Hips=0, Shoulder=0;
    // Each slot stores an index in its own catalogue. -1 leaves the slot empty.
    int Shoes=0, Hat=0, Bag=-1;
    HumanMeasurements Measurements() const {
        HumanMeasurements body;
        body.ChestCm=Chest;
        body.WaistCm=Waist;
        body.HipsCm=Hips;
        body.ShoulderWidthCm=Shoulder;
        return body;
    }
    bool operator==(const Look&) const=default;
};
struct Piece { const char* Name; const char* File; GarmentStyle Style; };
inline constexpr std::array Tops{
    Piece{"Hoodie","white-hoodie.glb",GarmentStyle::Hoodie},
    Piece{"Crew neck","white-crew-neck-t-shirt.glb",GarmentStyle::CrewNeckTee},
    Piece{"Sweatshirt","crewneck-sweatshirt.glb",GarmentStyle::Hoodie},
    Piece{"Fitted tee","womens-fitted-t-shirt.glb",GarmentStyle::FittedTee},
    Piece{"Polo","low-poly-blue-polo-shirt.glb",GarmentStyle::CrewNeckTee},
    Piece{"Dress shirt","black-dress-shirt.glb",GarmentStyle::DressShirt},
    Piece{"Dress","vintage-athletic-dress-uniform.glb",GarmentStyle::Dress},
    Piece{"Cloak","black-hooded-cloak.glb",GarmentStyle::HoodedCloak}
};
inline constexpr std::array Bottoms{
    Piece{"Wide denim","baggy-wide-leg-jeans.glb",GarmentStyle::WideLegJeans},
    Piece{"Joggers","jogger-sweatpants.glb",GarmentStyle::WideLegJeans},
    Piece{"Denim shorts","denim-shorts.glb",GarmentStyle::GymShorts},
    Piece{"Gym shorts","athletic-gym-shorts.glb",GarmentStyle::GymShorts},
    Piece{"Pleated skirt","pleated-skirt.glb",GarmentStyle::PleatedSkirt},
    Piece{"Denim mini skirt","denim-mini-skirt.glb",GarmentStyle::PleatedSkirt},
    Piece{"Maxi skirt","long-maxi-skirt.glb",GarmentStyle::PleatedSkirt}
};
inline constexpr Piece Sneakers{"Sneakers","white-leather-sneaker.glb",GarmentStyle::Sneaker};
inline constexpr Piece Cap{"Cap","black-baseball-cap.glb",GarmentStyle::BaseballCap};
inline constexpr std::array Footwear{
    Sneakers,
    Piece{"High heels","black-high-heel-shoe.glb",GarmentStyle::HighHeel},
    Piece{"Ankle boots","black-ankle-boot.glb",GarmentStyle::Sneaker},
    Piece{"Work boots","leather-work-boot.glb",GarmentStyle::Sneaker}
};
inline constexpr std::array Headwear{
    Cap,
    Piece{"Eyeglasses","black-frame-eyeglasses.glb",GarmentStyle::Eyeglasses},
    Piece{"Headphones","black-over-ear-headphones.glb",GarmentStyle::Headphones}
};
inline constexpr std::array Bags{Piece{"Handbag","black-leather-handbag.glb",GarmentStyle::Handbag}};
inline constexpr std::array Colors{Color{.13f,.54f,.5f,1},Color{.985f,.89f,.69f,1},Color{.93f,.247f,.081f,1},Color{.13f,.21f,.375f,1}};
inline constexpr std::array Sizes{"S","M","L","XL","XXL"};
inline constexpr float ChestEaseCm=18, HipEaseCm=8;
inline GarmentSpec Pattern(AssetRegistry& assets,const std::filesystem::path& directory,const Piece& piece,int size) {
    auto spec=wardrobe::CatalogSpec(assets,directory,piece.File);
    // The studio starts with a closer cut than the original relaxed jeans.
    if (std::string_view(piece.File)=="baggy-wide-leg-jeans.glb") { spec.Fit.WidthPercent=91; }
    spec.Fit.Size=static_cast<float>(size);
    return spec;
}
inline bool LengthOnlySizing(const GarmentSpec& spec) {
    return spec.Style==GarmentStyle::PleatedSkirt && spec.Fit.Fabric==GarmentFabric::BodyHugging;
}
inline constexpr Look InitialA{HumanPreset::Female,2,2,0,1}, InitialB{};
struct Outfit {
    ObjectId Wearer=NoObject,Top=NoObject,Pants=NoObject,Shoes=NoObject,Hat=NoObject,Bag=NoObject;
    Look Style;
};

class Studio {
    AssetRegistry assets_;
    std::filesystem::path directory_;
    Outfit a_,b_;
    FittingMotion motion_;
    // Only keep five scalar measurements per slot. Pose, colour and the requested
    // ease do not change a reference cut. A different model or pattern does.
    struct SizeTable {
        std::weak_ptr<const ModelAsset> Body;
        GarmentSpec Pattern;
        std::array<std::optional<float>,Sizes.size()> Ease;
    };
    mutable std::array<SizeTable,2> tables_;
    float turn_=0;
    bool pinned_=false;
    GarmentSpec Spec(const Piece& piece,int size=0) {
        return Pattern(assets_,directory_,piece,size);
    }
    static void Dye(Scene& scene,ObjectId piece,Color color) {
        const auto& model=*scene.GetObject(piece).Model;
        for (std::size_t i=0;i<model.Materials.size();++i) {
            auto material=model.Materials[i];
            for(int j=0;j<3;++j) { material.BaseColor[j]*=color[j]; }
            scene.SetMaterial(piece,i,material);
        }
    }
    static void Stand(Scene& scene,ObjectId body) {
        const auto& model=*scene.GetObject(body).Model;
        auto pose=wardrobe_fitting::Standing(model);
        const auto& skeleton=model.Skeleton;
        const auto rest=ComposePose(skeleton,ReferencePoseBuffer(skeleton));
        for (bool left:{true,false}) {
            const wardrobe_fitting::JointRotation elbow(skeleton,rest,left?"Forearm.L":"Forearm.R");
            auto angle=elbow.Rest;
            angle.Rotation=elbow.At(0,0,left?-11.f:11.f);
            pose.Joints.push_back({elbow.Id,angle});
        }
        scene.GetAnimation(body).ApplyPose(pose);
    }
    void Place(Scene& scene,const Outfit& look) {
        const bool edit=&look==&b_;
        Transform station{{edit?.691f:-.691f,0,0}};
        station.Rotation=studio::Rotate({0,1,0},turn_+(!edit && !pinned_?.19f:-.19f));
        if (edit && motion_.Motion()) {
            motion_.Place(scene,look.Wearer,look.Shoes,look.Bag,station);
        } else {
            scene.GetAnimation(look.Wearer).ResetPose();
            Stand(scene,look.Wearer);
            scene.SetTransform(look.Wearer,station);
            station.Position.Y=GroundHeight(scene,look.Wearer,look.Shoes);
            scene.SetTransform(look.Wearer,station);
        }
        if (look.Bag) { HoldBag(scene,look.Wearer,look.Bag,!edit || !motion_.Motion()); }
        scene.ResetOutfitCloth(look.Wearer);
        for (int i=0;i<4;++i) { scene.UpdateOutfitCloth(look.Wearer,wardrobe::FrameSeconds); }
    }
    void Apply(Scene& scene,Outfit& look,const Look& next,bool forcePose=false) {
        const auto previous=look.Style;
        const bool create=!look.Wearer;
        if (!create && !forcePose && next==previous) { return; }
        const auto valid=[](int index,const auto& choices) { return index>=-1 && index<int(choices.size()); };
        if (!valid(next.Top,Tops) || !valid(next.Pants,Bottoms) || !valid(next.Shoes,Footwear) ||
            !valid(next.Hat,Headwear) || !valid(next.Bag,Bags) ||
            next.PantsSize < -1 || next.PantsSize>3 || next.PantsFinish<0 || next.PantsFinish>=int(Colors.size()) ||
            next.Size < -1 || next.Size>3 || next.Finish<0 || next.Finish>=int(Colors.size())) {
            throw std::invalid_argument("Invalid outfit selection.");
        }
        const bool edit=&look==&b_;
        const std::string prefix=edit?"studio.b":"studio.a";
        const bool refitBody=create || next.Body!=previous.Body || next.Measurements()!=previous.Measurements();
        if (refitBody) {
            auto model=MakeHumanModel(next.Body,next.Measurements());
            if (edit) { model=motion_.AnimatedBody(model); }
            if (create) {
                look.Wearer=scene.AddModel(model);
                scene.SetUserKey(look.Wearer,prefix+".body");
            } else { scene.SetModel(look.Wearer,model); }
            Stand(scene,look.Wearer);
        }
        const auto equip=[&](ObjectId& id,const char* slot,const auto& collection,int index,int size=0) {
            if (index==-1) {
                if (id) { scene.RemoveObject(id); id=NoObject; }
                return;
            }
            const auto& piece=collection.at(index);
            auto spec=Spec(piece,size);
            if (id) { scene.SetGarment(id,spec); }
            else {
                id=scene.WearGarment(look.Wearer,spec);
                scene.SetUserKey(id,prefix+slot);
            }
            scene.SetName(id,piece.Name);
        };
        const bool pants=create || previous.Pants!=next.Pants || previous.PantsSize!=next.PantsSize;
        const bool top=create || previous.Top!=next.Top || previous.Size!=next.Size;
        const bool shoes=create || previous.Shoes!=next.Shoes;
        const bool bag=create || previous.Bag!=next.Bag;
        if (pants) { equip(look.Pants,".pants",Bottoms,next.Pants,next.PantsSize); }
        if (top) {
            equip(look.Top,".top",Tops,next.Top,next.Size);
            if (look.Top) {
                ClothEnvironment outer;
                outer.CollideWithInnerGarments=true;
                scene.SetClothEnvironment(look.Top,outer);
            }
        }
        if (shoes) { equip(look.Shoes,".shoes",Footwear,next.Shoes); }
        if (create || previous.Hat!=next.Hat) { equip(look.Hat,".hat",Headwear,next.Hat); }
        if (bag) { equip(look.Bag,".bag",Bags,next.Bag); }
        if (look.Top && (top || refitBody || previous.Finish!=next.Finish)) {
            Dye(scene,look.Top,Colors.at(next.Finish));
        }
        if (look.Pants && (pants || refitBody || previous.PantsFinish!=next.PantsFinish)) {
            Dye(scene,look.Pants,next.PantsFinish==1 ? Color{1,1,1,1} : Colors.at(next.PantsFinish));
        }
        look.Style=next;
        if (forcePose || refitBody || top || pants || shoes || bag) { Place(scene,look); }
    }
public:
    void Build(Scene& scene,const std::filesystem::path& executable) {
        BuildFromDirectory(scene,wardrobe::SourceDirectory(executable));
    }
    void BuildFromDirectory(Scene& scene,const std::filesystem::path& sources) {
        directory_=sources;
        if (directory_.empty()) { throw std::runtime_error("Missing examples/assets/garments catalog."); }
        Showroom(scene);
        a_={};
        b_={};
        motion_={};
        Reset(scene);
        scene.MainCamera=View();
    }
    const Outfit& A() const { return a_; }
    const Outfit& B() const { return b_; }
    unsigned Motion() const { return motion_.Motion(); }
    bool LocalMotion(unsigned clip) const { return motion_.Local(clip); }
    bool Playing() const { return motion_.Playing(); }
    bool Ended() const { return motion_.Ended(); }
    void SelectMotion(Scene& scene,unsigned motion) {
        motion_.Select(scene,motion);
        Place(scene,b_);
    }
    void TogglePlayback(Scene& scene) { motion_.Toggle(scene,b_.Shoes); }
    void Tick(Scene& scene,double deltaSeconds) { motion_.Tick(scene,b_.Shoes,deltaSeconds); }
    void Edit(Scene& scene,const Look& next) { Apply(scene,b_,next); }
    void Pin(Scene& scene) {
        pinned_=true;
        Apply(scene,a_,b_.Style,true);
    }
    // Compare the actual five graded meshes. An open cut is not a zero-ease measurement.
    std::optional<int> ClosestSize(const Scene& scene,float targetCm,bool lower=false) const {
        const auto id=lower?b_.Pants:b_.Top;
        if (!id) { return {}; }
        const auto garment=scene.GetObject(id).Model;
        auto pattern=garment->Garment->Spec;
        // A fitted skirt follows the body at each height. Changing the hem
        // length can perturb the sampled hip contour without grading its width.
        if (LengthOnlySizing(pattern)) { return {}; }
        pattern.Fit.Size=0;
        const auto body=scene.GetObject(b_.Wearer).Model;
        auto& table=tables_[lower ? 1 : 0];
        if (table.Body.lock()!=body || table.Pattern!=pattern) {
            SizeTable next{body,pattern,{}};
            for (std::size_t i=0;i<Sizes.size();++i) {
                pattern.Fit.Size=static_cast<float>(i)-1;
                const auto model=pattern.Fit.Size==garment->Garment->Spec.Fit.Size ?
                    garment : MakeGarmentModel(body,pattern);
                const auto measure=MeasureGarment(model);
                next.Ease[i]=(lower ? measure.Hips : measure.Chest).EaseCm;
            }
            table=std::move(next);
        }
        std::optional<int> best;
        float difference=0;
        for (std::size_t i=0;i<table.Ease.size();++i) {
            if (!table.Ease[i]) { continue; }
            const float d=std::abs(*table.Ease[i]-targetCm);
            if (!best || d<difference) { best=static_cast<int>(i)-1; difference=d; }
        }
        return best;
    }
    void Turn(Scene& scene,float radians) {
        turn_=radians;
        Place(scene,a_);
        Place(scene,b_);
    }
    void Reset(Scene& scene) {
        motion_.Select(scene,0);
        pinned_=false;
        turn_=0;
        Apply(scene,a_,InitialA,true);
        Apply(scene,b_,InitialB,true);
    }
};
} // namespace fitting
