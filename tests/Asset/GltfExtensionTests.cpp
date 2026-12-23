#include "TestHarness.h"
#include <json.hpp>
#include <cstring>
#include <limits>
#include <numbers>

using namespace test;
using Json = nlohmann::json;

namespace {
std::string Base64(const std::string& bytes) {
    constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string text;
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        std::uint32_t word = 0;
        for (std::size_t k = 0; k < 3; ++k) { word = word << 8 | (i+k < bytes.size() ? static_cast<unsigned char>(bytes[i+k]) : 0); }
        for (std::size_t k = 0; k < 4; ++k) { text += i+k > bytes.size() ? '=' : alphabet[word >> (18-6*k) & 63]; }
    }
    return text;
}

// One textured triangle in a node, with an image from the shared fixture.
struct Document {
    Json Root;
    std::string Bytes;
    Document() {
        const auto shared = Json::parse(Read(Fixture("SharedBox.gltf")));
        Root = {{"asset",{{"version","2.0"}}},{"scenes",{{{"nodes",{0}}}}},{"nodes",{{{"mesh",0},{"name","Node"}}}},
            {"images",shared["images"]},{"textures",{{{"source",0}}}},{"materials",{Json::object()}},
            {"meshes",{{{"primitives",{{{"material",0},{"attributes",Json::object()}}}}}}}};
        Attributes()["POSITION"] = Add<float>({0,0,0, 1,0,0, 0,1,0},"VEC3");
        Attributes()["NORMAL"] = Add<float>({0,0,1, 0,0,1, 0,0,1},"VEC3");
    }
    Json& Attributes() { return Root["meshes"][0]["primitives"][0]["attributes"]; }
    template<typename T>
    std::size_t Add(const std::vector<T>& values,const char* type,bool normalized=false) {
        const std::size_t width = std::string_view(type) == "SCALAR" ? 1 : type[3]-'0';
        const auto stride = (width*sizeof(T)+3)/4*4;
        const auto offset = Bytes.size();
        for (std::size_t i = 0; i < values.size(); i += width) {
            const auto start = Bytes.size();
            Bytes.resize(start+(width == 1 ? sizeof(T) : stride));
            std::memcpy(Bytes.data()+start,values.data()+i,width*sizeof(T));
        }
        Json view = {{"buffer",0},{"byteOffset",offset},{"byteLength",Bytes.size()-offset}};
        if (width != 1) { view["byteStride"] = stride; }
        while (Bytes.size()%4) { Bytes += '\0'; }
        const int component = std::is_same_v<T,float> ? 5126 : 5120+int(sizeof(T)-1)*2+std::is_unsigned_v<T>;
        Root["bufferViews"].push_back(view);
        Root["accessors"].push_back({{"bufferView",Root["bufferViews"].size()-1},{"componentType",component},
            {"count",values.size()/width},{"type",type},{"normalized",normalized}});
        return Root["accessors"].size()-1;
    }
    void Animate(const char* path,const char* interpolation,std::size_t times,std::size_t values) {
        Root["animations"] = {{{"samplers",{{{"input",times},{"output",values},{"interpolation",interpolation}}}},
            {"channels",{{{"sampler",0},{"target",{{"node",0},{"path",path}}}}}}}};
    }
    std::string Text() const {
        auto root = Root;
        root["buffers"] = {{{"byteLength",Bytes.size()},{"uri","data:application/octet-stream;base64,"+Base64(Bytes)}}};
        return root.dump();
    }
    lv::ModelHandle Load() const {
        TemporaryDirectory temp;
        Write(temp.File("model.gltf"),Text());
        lv::AssetRegistry registry;
        return registry.LoadModel(temp.File("model.gltf"));
    }
};
bool Near(const std::array<float,2>& a,float x,float y) { return test::Near(a[0],x) && test::Near(a[1],y); }
bool Near(lv::Vec3 a,double x,double y,double z) { return test::Near(a.X,float(x)) && test::Near(a.Y,float(y)) && test::Near(a.Z,float(z)); }
const lv::MeshData& Geometry(const lv::ModelHandle& model) { return model->Meshes[0].Primitives[0].Geometry; }

void TextureTransform() {
    Document doc;
    doc.Attributes()["TEXCOORD_0"] = doc.Add<float>({9,9, 9,9, 9,9},"VEC2");
    doc.Attributes()["TEXCOORD_1"] = doc.Add<float>({0,0, 1,0, 0,1},"VEC2");
    doc.Root["extensionsUsed"] = doc.Root["extensionsRequired"] = {"KHR_texture_transform"};
    // The example in the extension: the lower left quadrant of the image, rotated by 90 degrees.
    const Json texture = {{"index",0},{"extensions",{{"KHR_texture_transform",
        {{"offset",{0,1}},{"rotation",std::numbers::pi/2},{"scale",{.5,.5}},{"texCoord",1}}}}}};
    auto& material = doc.Root["materials"][0];
    material["pbrMetallicRoughness"]["baseColorTexture"] = texture;
    material["normalTexture"] = texture;
    const auto model = doc.Load();
    const auto& v = Geometry(model).Vertices;
    Check(Near(v[0].TexCoord,0,1) && Near(v[1].TexCoord,0,.5f) && Near(v[2].TexCoord,.5f,1),
        "texture transform selects the documented quadrant and overrides the UV set");
    Check(model->Materials[0].BaseColorTexture == 0 && model->Materials[0].NormalTexture == 0,"textures with equal transforms share one UV");

    material["emissiveTexture"] = {{"index",0}};
    const auto partial = doc.Load();
    Check(!partial->Materials[0].EmissiveTexture && partial->Warnings.size() == 1,"an optional map with another transform is reported and skipped");
    material["normalTexture"] = {{"index",0}};
    ImportRejects([&] { doc.Load(); },lv::ImportErrorCode::UnsupportedFeature,"required maps with different transforms are rejected");

    material = {{"pbrMetallicRoughness",{{"baseColorTexture",{{"index",0},{"texCoord",1}}}}}};
    Check(Near(Geometry(doc.Load()).Vertices[1].TexCoord,1,0),"a second UV set is selected without the extension");
    material["pbrMetallicRoughness"]["baseColorTexture"]["texCoord"] = 2;
    ImportRejects([&] { doc.Load(); },lv::ImportErrorCode::InvalidData,"a missing UV set is rejected");
}

void Quantization() {
    Document doc;
    doc.Attributes()["POSITION"] = doc.Add<std::int16_t>({-32768,0,0, 32767,0,0, 0,32767,0},"VEC3",true);
    doc.Attributes()["NORMAL"] = doc.Add<std::int8_t>({0,0,127, 0,0,127, 0,0,127},"VEC3",true);
    doc.Attributes()["TANGENT"] = doc.Add<std::int8_t>({127,0,0,-128, 127,0,0,127, 127,0,0,-127},"VEC4",true);
    doc.Attributes()["TEXCOORD_0"] = doc.Add<std::uint16_t>({0,0, 1024,0, 0,2048},"VEC2");
    doc.Root["meshes"][0]["primitives"][0]["targets"] = {{{"POSITION",doc.Add<std::int8_t>({0,0,3, 0,0,-4, 0,0,0},"VEC3")}}};
    doc.Root["materials"][0]["pbrMetallicRoughness"]["baseColorTexture"] = {{"index",0},
        {"extensions",{{"KHR_texture_transform",{{"scale",{1/1024.,1/2048.}}}}}}};
    ImportRejects([&] { doc.Load(); },lv::ImportErrorCode::InvalidData,"integer positions require KHR_mesh_quantization");
    doc.Root["extensionsUsed"] = doc.Root["extensionsRequired"] = {"KHR_mesh_quantization","KHR_texture_transform"};
    const auto model = doc.Load();
    const auto& v = Geometry(model).Vertices;
    Check(v[0].Position[0] == -1 && v[1].Position[0] == 1 && v[2].Position[1] == 1,"normalized positions cover [-1,1]");
    Check(v[0].Normal[2] == 1 && v[0].Tangent[3] == -1 && v[1].Tangent[3] == 1,"byte normals and tangents are decoded");
    Check(Near(v[1].TexCoord,1,0) && Near(v[2].TexCoord,0,1),"integer UVs are restored by their texture transform");
    const auto& delta = model->Meshes[0].Primitives[0].MorphTargets[0].PositionDeltas;
    Check(delta[0].Z == 3 && delta[1].Z == -4,"integer morph deltas are decoded");
    doc.Attributes()["NORMAL"] = doc.Add<std::int8_t>({0,0,127, 0,0,127, 0,0,127},"VEC3");
    ImportRejects([&] { doc.Load(); },lv::ImportErrorCode::InvalidData,"integer normals must be normalized");
}

void CubicAnimation() {
    const float unused = std::numeric_limits<float>::quiet_NaN();
    Document doc;
    const auto times = doc.Add<float>({0,2},"SCALAR");
    const auto curve = [&](const char* path,const char* type,const std::vector<float>& values) {
        doc.Animate(path,"CUBICSPLINE",times,doc.Add<float>(values,type));
    };
    // x follows t^3 on [0,2]: value 0 to 8, slope 0 to 12. Exact for a cubic Hermite curve.
    curve("translation","VEC3",{unused,unused,unused, 0,0,1, 0,1,0,  12,1,0, 8,2,1, unused,unused,unused});
    auto model = doc.Load();
    const auto sample = [&](double t) { return lv::EvaluateAnimation(model->Skeleton,model->Animations[0],t).LocalTransforms[0]; };
    for (double t : {0.,.25,1.,1.7,2.}) { Check(Near(sample(t).Position,t*t*t,t,1),"cubic translation follows its analytic curve"); }

    const float h = std::numbers::sqrt2_v<float>/2;
    curve("rotation","VEC4",{0,0,0,0, 0,0,0,1, 0,0,0,0,  0,0,0,0, 0,0,h,h, 0,0,0,0});
    model = doc.Load();
    const auto q = sample(.5).Rotation;
    const double a = 27/32., b = 5/32., n = std::hypot(b*h,a+b*h);
    Check(test::Near(q.Z,float(b*h/n)) && test::Near(q.W,float((a+b*h)/n)),"cubic rotation is interpolated by component and normalized");
    curve("rotation","VEC4",{0,0,0,0, 0,0,0,1, 0,0,0,0,  0,0,0,0, 0,0,0,-1, 0,0,0,0});
    model = doc.Load();
    Check(std::abs(sample(1).Rotation.W) > .999f,"a cubic rotation through zero stays a valid rotation");

    curve("scale","VEC3",{0,0,0, 1,1,1, 0,0,0,  0,0,0, 2,2,2, 0,0,0});
    model = doc.Load();
    Check(Near(sample(1).Scale,1.5,1.5,1.5),"cubic scale is interpolated");
    curve("scale","VEC3",{0,0,0, 1,1,1, -9,0,0,  9,0,0, 1,1,1, 0,0,0});
    ImportRejects([&] { doc.Load(); },lv::ImportErrorCode::InvalidData,"a cubic scale that overshoots zero is rejected");
    curve("translation","VEC3",{0,0,0, 0,0,0, unused,0,0,  0,0,0, 0,0,0, 0,0,0});
    ImportRejects([&] { doc.Load(); },lv::ImportErrorCode::InvalidData,"a nonfinite tangent is rejected");
    curve("translation","VEC3",{0,0,0, 0,0,0, 0,0,0, 0,0,0});
    ImportRejects([&] { doc.Load(); },lv::ImportErrorCode::InvalidData,"cubic output needs three elements per key");

    doc.Animate("rotation","LINEAR",times,doc.Add<std::int16_t>({0,0,0,32767, 0,0,32767,0},"VEC4",true));
    model = doc.Load();
    Check(test::Near(sample(1).Rotation.Z,h) && test::Near(sample(1).Rotation.W,h),"normalized integer rotations are decoded");

    doc.Root["meshes"][0]["primitives"][0]["targets"] = Json::array();
    for (int i = 0; i < 2; ++i) {
        doc.Root["meshes"][0]["primitives"][0]["targets"].push_back({{"POSITION",doc.Add<float>({0,0,1, 0,0,1, 0,0,1},"VEC3")}});
    }
    // Two targets per part: t^3/8 and a constant.
    curve("weights","SCALAR",{unused,unused, 0,.5f, 0,0,  1.5f,0, 1,.5f, unused,unused});
    model = doc.Load();
    lv::AnimationPlayer player;
    player.Bind(model);
    player.Play(0);
    for (double t : {0.,.5,1.,1.9}) {
        player.Seek(t);
        const auto weights = player.EvaluateMorphWeights(0);
        Check(test::Near(weights[0],float(t*t*t/8)) && test::Near(weights[1],.5f),"cubic morph weights follow their analytic curve");
    }
    curve("weights","SCALAR",{0,0, 0,0, 2000,0,  -2000,0, 0,0, 0,0});
    ImportRejects([&] { doc.Load(); },lv::ImportErrorCode::InvalidData,"a cubic morph curve cannot leave the weight range");

    auto clip = model->Animations[0];
    clip.MorphTracks[0].InTangents.pop_back();
    Rejects([&] { lv::ValidateAnimation(model->Skeleton,clip); },"cubic tracks require every tangent");
    clip = model->Animations[0];
    clip.MorphTracks[0].Interpolation = lv::AnimationInterpolation::Linear;
    Rejects([&] { lv::ValidateAnimation(model->Skeleton,clip); },"linear tracks have no tangents");
}

void DegenerateTriangles() {
    Document doc;
    doc.Attributes() = {{"POSITION",doc.Add<float>({0,0,0, 1,0,0, 0,1,0, 2,2,2},"VEC3")}};
    doc.Root["meshes"][0]["primitives"][0]["indices"] = doc.Add<std::uint16_t>({0,2,1, 3,3,3},"SCALAR");
    const auto model = doc.Load();
    const auto& v = Geometry(model).Vertices;
    Check(v.size() == 6 && v[0].Normal[2] == -1 && v[3].Normal[2] == 1,"a zero-area triangle does not reject the mesh");
    TemporaryDirectory temp;
    Write(temp.File("flat.obj"),"v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\nf 1 1 2\n");
    lv::AssetRegistry registry;
    Check(registry.LoadModel(temp.File("flat.obj"))->Meshes[0].Primitives[0].Geometry.Indices.size() == 6,"OBJ accepts zero-area triangles too");
}

void Base64Input() {
    const Document doc;
    TemporaryDirectory temp;
    const auto text = doc.Text();
    const auto start = text.find("base64,")+7;
    for (const char c : {'*','=','\x80'}) {
        auto bad = text;
        bad[start+5] = c;
        Write(temp.File("bad.gltf"),bad);
        lv::AssetRegistry registry;
        ImportRejects([&] { registry.LoadModel(temp.File("bad.gltf")); },lv::ImportErrorCode::InvalidData,"invalid base64 characters are rejected");
    }
}
} // namespace

void TestGltfExtensions() {
    TextureTransform();
    Quantization();
    CubicAnimation();
    DegenerateTriangles();
    Base64Input();
}
