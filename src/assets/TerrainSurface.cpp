#include "TerrainSurface.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace lv {
namespace {

bool InRange(double value, double low, double high) { return value >= low && value <= high; }

std::size_t PaintSize(int width, int height) {
    if (width < 2 || height < 2 || width > MaxTerrainPaintDimension || height > MaxTerrainPaintDimension) {
        throw std::invalid_argument("Terrain texture dimensions must be between 2 and 256.");
    }
    return static_cast<std::size_t>(width)*height;
}

void ValidateLayer(const TerrainLayer& layer) {
    if (static_cast<unsigned>(layer.Pattern) > static_cast<unsigned>(TerrainTile::Snow) ||
        !InRange(layer.TileMeters,.02f,10000) || !InRange(layer.Roughness,.045f,1) ||
        !InRange(layer.NormalStrength,0,2) || !InRange(layer.Variation,0,1) ||
        !std::ranges::all_of(layer.Tint,[](float channel) { return InRange(channel,0,2); })) {
        throw std::invalid_argument("Invalid terrain tile pattern, tint, repeat distance, or roughness.");
    }
    for (const auto* image : {layer.Image.get(),layer.NormalImage.get()}) {
        if (image && (image->Width<2 || image->Height<2 || image->Width>MaxTerrainTileDimension ||
                      image->Height>MaxTerrainTileDimension ||
                      image->Rgba.size()!=std::size_t(image->Width)*image->Height*4)) {
            throw std::invalid_argument("Terrain layer image must contain one RGBA pixel per texel.");
        }
    }
}

TerrainSplatTexel Normalize(const std::array<double,TerrainLayerCount>& weights) {
    const auto sum=std::accumulate(weights.begin(),weights.end(),0.);
    if (sum==0) { return {255,0,0,0}; }
    TerrainSplatTexel texel{};
    std::array<double,TerrainLayerCount> remainder{};
    unsigned left=255;
    for (std::size_t i=0;i<weights.size();++i) {
        const double scaled=255*(weights[i]/sum);
        texel[i]=static_cast<std::uint8_t>(scaled);
        remainder[i]=scaled-texel[i];
        left-=texel[i];
    }
    while (left>0) {
        const auto best=std::ranges::max_element(remainder);
        ++texel[static_cast<std::size_t>(best-remainder.begin())];
        *best=-1;
        --left;
    }
    return texel;
}

void NormalizeMap(TerrainSplatMap& map) {
    if (map.Weights.size()!=PaintSize(map.Width,map.Height)) {
        throw std::invalid_argument("Terrain splat weight count must match its dimensions.");
    }
    for (auto& t:map.Weights) {
        if (std::accumulate(t.begin(),t.end(),0u)!=255) {
            t=Normalize({double(t[0]),double(t[1]),double(t[2]),double(t[3])});
        }
    }
}

double Hash(std::uint32_t x, std::uint32_t z, std::uint32_t seed) {
    auto bits=seed^(x*0x9e3779b9u)^(z*0x85ebca6bu);
    bits=(bits^(bits>>16))*0x7feb352du;
    bits=(bits^(bits>>15))*0x846ca68bu;
    return (bits^(bits>>16))/4294967295.;
}

double Smooth(double t) { return t*t*(3-2*t); }
double Ramp(double start, double end, double value) {
    return Smooth(std::clamp((value-start)/(end-start),0.,1.));
}

// Integer-period sampling also makes the generated tiles seamless.
double Noise(double x, double z, std::uint32_t seed, std::uint32_t period=0) {
    const auto ix=static_cast<std::uint32_t>(x),iz=static_cast<std::uint32_t>(z);
    const auto wrap=[period](std::uint32_t v) { return period ? v%period : v; };
    const auto u=Smooth(x-ix),v=Smooth(z-iz);
    return std::lerp(std::lerp(Hash(wrap(ix),wrap(iz),seed),Hash(wrap(ix+1),wrap(iz),seed),u),
                     std::lerp(Hash(wrap(ix),wrap(iz+1),seed),Hash(wrap(ix+1),wrap(iz+1),seed),u),v);
}

ImageAsset MakeProceduralTile(TerrainTile pattern) {
    constexpr int size=detail::TerrainPatternDimension;
    constexpr std::array palette{
        std::array{90.,118.,47.}, std::array{121.,91.,63.}, std::array{156.,141.,114.},
        std::array{123.,131.,136.}, std::array{197.,153.,97.}, std::array{221.,232.,239.}};
    const auto type=static_cast<unsigned>(pattern);
    const auto& color=palette[type];
    ImageAsset image{size,size,std::vector<std::uint8_t>(size*size*4,255)};
    for (int z=0;z<size;++z) {
        for (int x=0;x<size;++x) {
            const double u=double(x)/size,v=double(z)/size;
            const auto broad=Noise(5*u,5*v,type+19,5)-.5;
            const auto detail=Noise(23*u,23*v,type+31,23)-.5;
            const auto grain=Hash(x,z,type+11)-.5;
            double shade=.40*broad+.32*detail+.13*grain;
            switch (pattern) {
            case TerrainTile::Grass: shade+=.18*Noise(67*u,67*v,19,67); break;
            case TerrainTile::Soil: shade-=.22*Ramp(.20,.42,detail); break;
            case TerrainTile::Gravel: shade+=.38*Ramp(.05,.33,detail)-.18; break;
            case TerrainTile::Rock:
                shade+=.095*std::sin(2*std::numbers::pi*(2*u+5*v+1.9*broad+.4*detail));
                shade-=.17*Ramp(.18,.36,detail);
                break;
            case TerrainTile::Sand: shade+=.12*std::sin(2*std::numbers::pi*(u+9*v+broad)); break;
            case TerrainTile::Snow: shade*=.32; break;
            }
            const auto offset=static_cast<std::size_t>(z*size+x)*4;
            for (std::size_t i=0;i<3;++i) {
                image.Rgba[offset+i]=static_cast<std::uint8_t>(std::clamp(std::lround(color[i]*(1+shade)),0l,255l));
            }
        }
    }
    return image;
}

ImageAsset MakeProceduralNormal(TerrainTile pattern) {
    constexpr int size=detail::TerrainPatternDimension;
    const auto type=static_cast<unsigned>(pattern);
    const auto height=[&](double u,double v) {
        const double broad=Noise(6*u,6*v,type+70,6),detail=Noise(21*u,21*v,type+97,21);
        const double grit=Noise(46*u,46*v,type+112,46);
        switch (pattern) {
        case TerrainTile::Grass: return .004*broad+.006*detail+.004*grit;
        case TerrainTile::Soil: return .008*broad+.006*detail+.002*grit;
        case TerrainTile::Gravel: return .013*Ramp(.37,.78,detail)+.004*grit;
        case TerrainTile::Rock: return .028*broad+.012*detail+.002*grit;
        case TerrainTile::Sand: return .003*broad+.0025*std::sin(2*std::numbers::pi*(u+9*v+.6*broad))+.0008*grit;
        case TerrainTile::Snow: return .006*broad+.0015*detail;
        }
        return 0.;
    };
    std::vector<double> heights(size*size);
    for (int z=0;z<size;++z) {
        for (int x=0;x<size;++x) { heights[z*size+x]=height(double(x)/size,double(z)/size); }
    }
    const auto at=[&](int x,int z) { return heights[((z+size)%size)*size+(x+size)%size]; };
    const auto encoded=[](double value) { return static_cast<std::uint8_t>(std::lround(127.5*(value+1))); };
    ImageAsset image{size,size,std::vector<std::uint8_t>(size*size*4,255)};
    for (int z=0;z<size;++z) {
        for (int x=0;x<size;++x) {
            const double dx=(at(x-1,z)-at(x+1,z))*size*.5;
            const double dz=(at(x,z-1)-at(x,z+1))*size*.5;
            const double scale=1/std::sqrt(dx*dx+dz*dz+1);
            const auto offset=static_cast<std::size_t>(z*size+x)*4;
            image.Rgba[offset]=encoded(dx*scale);
            image.Rgba[offset+1]=encoded(dz*scale);
            image.Rgba[offset+2]=encoded(scale);
        }
    }
    return image;
}

ImageAsset MakeTile(const TerrainLayer& layer) {
    static const std::array patterns{MakeProceduralTile(TerrainTile::Grass),MakeProceduralTile(TerrainTile::Soil),
        MakeProceduralTile(TerrainTile::Gravel),MakeProceduralTile(TerrainTile::Rock),
        MakeProceduralTile(TerrainTile::Sand),MakeProceduralTile(TerrainTile::Snow)};
    auto image=layer.Image ? *layer.Image : patterns[static_cast<unsigned>(layer.Pattern)];
    if (!layer.Image && layer.Tint==std::array{1.f,1.f,1.f}) { return image; }
    for (std::size_t offset=0;offset<image.Rgba.size();offset+=4) {
        for (std::size_t i=0;i<3;++i) {
            image.Rgba[offset+i]=static_cast<std::uint8_t>(std::clamp(std::lround(image.Rgba[offset+i]*layer.Tint[i]),0l,255l));
        }
        image.Rgba[offset+3]=255;
    }
    return image;
}

} // namespace

TerrainSurface MakeTerrainSurface(TerrainSurfacePreset preset, int width, int height) {
    TerrainSurface surface;
    surface.Splat={width,height,std::vector<TerrainSplatTexel>(PaintSize(width,height),{255,0,0,0})};
    const auto layer=[](TerrainTile pattern,std::array<float,3> tint,float metres,float roughness,float normal,float variation) {
        return TerrainLayer{pattern,tint,metres,roughness,{},{},normal,variation};
    };
    switch (preset) {
    case TerrainSurfacePreset::Woodland:
        surface.Layers={layer(TerrainTile::Grass,{1,1,1},2.5f,.83f,.75f,.95f),layer(TerrainTile::Soil,{1,1,1},3,.91f,.8f,.85f),
            layer(TerrainTile::Rock,{1,1,1},5,.76f,1.25f,.9f),layer(TerrainTile::Gravel,{1,1,1},3,.93f,1.1f,.9f)};
        break;
    case TerrainSurfacePreset::Desert:
        surface.Layers={layer(TerrainTile::Sand,{1,1,1},4,.91f,.6f,.8f),layer(TerrainTile::Gravel,{1.1f,.94f,.81f},2,.95f,1.1f,.9f),
            layer(TerrainTile::Rock,{1.4f,.85f,.60f},5,.85f,1.35f,.8f),layer(TerrainTile::Soil,{1.34f,1,.75f},4,.92f,.85f,.95f)};
        break;
    case TerrainSurfacePreset::Alpine:
        surface.Layers={layer(TerrainTile::Grass,{.84f,.86f,.91f},2.5f,.83f,.7f,.95f),layer(TerrainTile::Gravel,{.9f,.92f,1},3,.9f,1.12f,.88f),
            layer(TerrainTile::Rock,{.9f,.94f,1},4,.75f,1.4f,.97f),layer(TerrainTile::Snow,{1,1,1},5,.74f,.48f,.7f)};
        break;
    default: throw std::invalid_argument("Unknown terrain surface preset.");
    }
    return surface;
}

void TerrainGrid::SetSurface(TerrainSurface surface) {
    for (const auto& layer:surface.Layers) { ValidateLayer(layer); }
    NormalizeMap(surface.Splat);
    surface_=std::move(surface);
}

void TerrainGrid::SetSurfaceLayer(std::size_t index, TerrainLayer layer) {
    if (!surface_) { throw std::logic_error("Create a terrain surface before editing its layers."); }
    ValidateLayer(layer);
    surface_->Layers.at(index)=std::move(layer);
}

void TerrainGrid::SetSplatMap(TerrainSplatMap map) {
    if (!surface_) { throw std::logic_error("Create a terrain surface before changing its splat map."); }
    NormalizeMap(map);
    surface_->Splat=std::move(map);
}

void TerrainGrid::GenerateSplatMap(const TerrainSplatRules& rules) {
    if (!surface_) { throw std::logic_error("Create a terrain surface before generating weights."); }
    if (!InRange(rules.RockSlopeDegrees,1,89) || !InRange(rules.HighElevation,0,1) ||
        !InRange(rules.PatchMeters,.01,1e7) || !InRange(rules.Noise,0,1)) {
        throw std::invalid_argument("Invalid splat height, slope, patch scale, or noise.");
    }
    const auto sample=[this](double x,double z) {
        const auto cx=std::clamp(x/layout_.SpacingX,0.,double(layout_.Columns-1));
        const auto cz=std::clamp(z/layout_.SpacingZ,0.,double(layout_.Rows-1));
        const auto col=std::min(static_cast<std::size_t>(cx),layout_.Columns-2);
        const auto row=std::min(static_cast<std::size_t>(cz),layout_.Rows-2);
        const auto index=row*layout_.Columns+col;
        return std::lerp(std::lerp(heights_[index],heights_[index+1],cx-col),
                         std::lerp(heights_[index+layout_.Columns],heights_[index+layout_.Columns+1],cx-col),cz-row);
    };
    const auto [low,high]=std::ranges::minmax(heights_);
    auto& map=surface_->Splat;
    for (int row=0;row<map.Height;++row) {
        for (int col=0;col<map.Width;++col) {
            const double x=(col+.5)*Width()/map.Width,z=(row+.5)*Depth()/map.Height;
            const auto west=std::max(0.,x-layout_.SpacingX),east=std::min(Width(),x+layout_.SpacingX);
            const auto south=std::max(0.,z-layout_.SpacingZ),north=std::min(Depth(),z+layout_.SpacingZ);
            const double dx=(sample(east,z)-sample(west,z))/(east-west);
            const double dz=(sample(x,north)-sample(x,south))/(north-south);
            const double slope=std::atan(std::hypot(dx,dz))*180/std::numbers::pi;
            const double elevation=high>low ? (sample(x,z)-low)/(high-low) : 0.;
            const auto patch=Noise(x/rules.PatchMeters,z/rules.PatchMeters,rules.Seed);
            const auto rock=Ramp(.58*rules.RockSlopeDegrees,rules.RockSlopeDegrees,slope);
            const auto top=Ramp(rules.HighElevation,rules.HighElevation+.18,elevation)*(1-.7*rock);
            const auto cliff=rock*(1-top);
            const auto mixed=rules.Noise*Ramp(.25,.78,patch)*(1-cliff-top);
            map.Weights[static_cast<std::size_t>(row)*map.Width+col]=Normalize({std::max(0.,1-top-cliff-mixed),mixed,cliff,top});
        }
    }
}

bool TerrainGrid::ApplyPaint(const TerrainPaintBrush& brush) {
    if (!surface_) { throw std::logic_error("Create a terrain surface before painting."); }
    if (brush.Layer>=TerrainLayerCount || !std::isfinite(brush.X) || !std::isfinite(brush.Z) ||
        !std::isfinite(brush.Radius) || brush.Radius<=0 || !InRange(brush.Opacity,0,1)) {
        throw std::invalid_argument("Invalid terrain paint layer, center, radius or opacity.");
    }
    auto& map=surface_->Splat;
    if (brush.Opacity==0) { return false; }
    const auto bound=[](double world,double extent,int size) {
        return static_cast<int>(std::clamp(world/extent,0.,1.)*size);
    };
    const int firstRow=bound(brush.Z-brush.Radius,Depth(),map.Height);
    const int firstCol=bound(brush.X-brush.Radius,Width(),map.Width);
    const int endRow=std::min(map.Height,1+bound(brush.Z+brush.Radius,Depth(),map.Height));
    const int endCol=std::min(map.Width,1+bound(brush.X+brush.Radius,Width(),map.Width));
    bool changed=false;
    for (int row=firstRow;row<endRow;++row) {
        for (int col=firstCol;col<endCol;++col) {
            const auto distance=std::hypot((col+.5)*Width()/map.Width-brush.X,(row+.5)*Depth()/map.Height-brush.Z);
            if (distance>=brush.Radius) { continue; }
            auto& old=map.Weights[static_cast<std::size_t>(row)*map.Width+col];
            std::array<double,TerrainLayerCount> mixed{};
            const auto amount=brush.Opacity*(1-Smooth(distance/brush.Radius));
            for (std::size_t i=0;i<mixed.size();++i) { mixed[i]=std::lerp(double(old[i]),i==brush.Layer ? 255. : 0.,amount); }
            const auto next=Normalize(mixed);
            changed|=old!=next;
            old=next;
        }
    }
    return changed;
}

TerrainGrid MakeTerrainDraft(TerrainLayout layout, TerrainSurfacePreset preset, const MountainPreset& relief) {
    TerrainGrid grid(layout);
    grid.GenerateMountain(relief);
    if (relief.MaximumHeight>0 && preset!=TerrainSurfacePreset::Alpine) {
        for (std::size_t row=0;row<layout.Rows;++row) {
            for (std::size_t col=0;col<layout.Columns;++col) {
                const auto height=grid.Heights()[row*layout.Columns+col]/relief.MaximumHeight;
                const auto shaped=preset==TerrainSurfacePreset::Desert ?
                    .42*height+.58*(Ramp(.16,.30,height)*.4+Ramp(.55,.70,height)*.6) : Smooth(height);
                grid.SetHeight(col,row,shaped*relief.MaximumHeight);
            }
        }
    }
    grid.SetSurface(MakeTerrainSurface(preset));
    TerrainSplatRules rules;
    rules.Seed=relief.Seed;
    rules.RockSlopeDegrees=preset==TerrainSurfacePreset::Woodland ? 54 : 39;
    rules.HighElevation=preset==TerrainSurfacePreset::Alpine ? .64 : .77;
    grid.GenerateSplatMap(rules);
    return grid;
}

namespace detail {
const ImageAsset& TerrainLayerNormal(const TerrainLayer& layer) {
    if (layer.NormalImage) { return *layer.NormalImage; }
    static const std::array normals{MakeProceduralNormal(TerrainTile::Grass),MakeProceduralNormal(TerrainTile::Soil),
        MakeProceduralNormal(TerrainTile::Gravel),MakeProceduralNormal(TerrainTile::Rock),
        MakeProceduralNormal(TerrainTile::Sand),MakeProceduralNormal(TerrainTile::Snow)};
    return normals[static_cast<unsigned>(layer.Pattern)];
}

std::array<int,2> TerrainNormalExtent(const TerrainSurface& surface,int limit) {
    std::array<int,2> extent{};
    if (limit<1) { return extent; }
    for (const auto& layer:surface.Layers) {
        if (layer.NormalStrength==0) { continue; }
        int w=layer.NormalImage ? layer.NormalImage->Width:TerrainPatternDimension;
        int h=layer.NormalImage ? layer.NormalImage->Height:TerrainPatternDimension;
        while (w>limit || h>limit) { w=std::max(1,w/2);h=std::max(1,h/2); }
        extent={std::max(extent[0],w),std::max(extent[1],h)};
    }
    return extent;
}

void AddTerrainSurfaceTextures(ModelAsset& model, const TerrainSurface& surface) {
    ImageAsset mask{surface.Splat.Width,surface.Splat.Height,{}};
    mask.Rgba.reserve(surface.Splat.Weights.size()*4);
    for (const auto& weights:surface.Splat.Weights) { mask.Rgba.insert(mask.Rgba.end(),weights.begin(),weights.end()); }
    model.Images.push_back(std::move(mask));
    model.Textures.push_back({TerrainSplatTexture,TextureWrap::ClampToEdge,TextureWrap::ClampToEdge});
    for (const auto& layer:surface.Layers) {
        model.Textures.push_back({model.Images.size()});
        model.Images.push_back(MakeTile(layer));
    }
}
} // namespace detail
} // namespace lv
