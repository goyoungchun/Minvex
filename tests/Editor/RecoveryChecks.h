#pragma once
#include "EditorUI.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>

namespace lv::editor {
namespace recovery {
namespace fs=std::filesystem;
inline void Check(bool value,const char* message) {
    if (!value) throw std::runtime_error(message);
}

inline void Await(EditorUI& ui) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(60);
    while (ui.ImportPreviewPending() && std::chrono::steady_clock::now()<deadline) {
        ui.PollAssetJobs();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    Check(!ui.ImportPreviewPending(),"Preview did not terminate");
}

inline void ImportFailures(EditorUI& ui,const fs::path& folder) {
    const auto path=folder/u8"대형 장면.gltf";
    const auto resource=folder/"mesh.bin";
    constexpr std::size_t triangles=65536;
    constexpr auto bytes=triangles*9*sizeof(float);
    std::ofstream source(path);
    source.exceptions(std::ios::failbit|std::ios::badbit);
    source<<R"({"asset":{"version":"2.0"},"buffers":[{"uri":"mesh.bin","byteLength":)"<<bytes
          <<R"(}],"bufferViews":[{"buffer":0,"byteLength":)"<<bytes
          <<R"(}],"accessors":[{"bufferView":0,"componentType":5126,"count":)"<<triangles*3
          <<R"(,"type":"VEC3","min":[0,0,0],"max":[256,256,0]}],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],
        "nodes":[{"mesh":0}],"scenes":[{"nodes":[0]}],"scene":0})";
    source.close();

    auto& doc=ui.Document;
    const auto selected=doc.Selection();
    const auto original=doc.Assets().front();
    const auto saved=doc.Path();
    doc.RenameObject(selected,"작업 중").Value();
    const auto unchanged=[&] {
        Check(doc.IsDirty() && doc.Path()==saved && doc.Selection()==selected && doc.CanUndo() &&
            !doc.IsEditing() && doc.GetScene().Size()==1 && doc.GetScene().GetObject(selected).Name=="작업 중" &&
            doc.Assets().size()==1 && doc.Assets().front()==original,"Import failure lost the draft");
    };
    ui.Import(path,true);
    Await(ui);
    Check(ui.ImportPreviewError() && !ui.ImportPreviewModel() && !ui.ConfirmImportPreview(),
          "Missing resource accepted");
    unchanged();

    std::ofstream data(resource,std::ios::binary);
    data.exceptions(std::ios::failbit|std::ios::badbit);
    for (int j=0;j<256;++j) for (int i=0;i<256;++i) {
        const float x=float(i),y=float(j);
        const float points[]{x,y,0,x+1,y,0,x,y+1,0};
        data.write(reinterpret_cast<const char*>(points),sizeof(points));
    }
    data.close();
    ui.RefreshImportPreview({});
    Check(ui.ImportPreviewPending(),"No asynchronous preview");
    ui.CancelImportPreview();
    Check(!ui.ImportPreviewPending() && !ui.HasImportPreview() && !ui.ConfirmImportPreview(),"Cancelled import committed");
    unchanged();
    ui.Import(path,true);
    for (int i=0;i<2;++i) {
        ImportSettings small;
        if (i==0) small.MaxFileBytes=1024;
        else small.MaxVertices=1024;
        ui.RefreshImportPreview(small);
        Await(ui);
        Check(ui.ImportPreviewError() && ui.ImportPreviewError()->Code==ErrorCode::InsufficientResource &&
              !ui.ImportPreviewModel() && !ui.ConfirmImportPreview(),"Import limit did not reject the file");
        unchanged();
    }
    const auto start=std::chrono::steady_clock::now();
    ui.RefreshImportPreview({});
    Await(ui);
    unchanged();
    Check(!ui.ImportPreviewError() && ui.ImportPreviewModel() &&
          ui.ImportPreviewModel()->Meshes.at(0).Primitives.at(0).Geometry.Vertices.size()==3*triangles,
          "Retry lost geometry or published an older job");
    std::printf("Recovered 196608 vertices in %.2f ms\n",
                std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
    Check(ui.ConfirmImportPreview() && !ui.HasImportPreview() && doc.GetScene().Size()==2,
          "Recovered preview did not place exactly once");
    doc.Undo().Value();
    unchanged();
    doc.Undo().Value();
    Check(!doc.IsDirty(),"Undo failed to reach original save point");
}

inline void Equipment(EditorUI& ui,const fs::path& folder,AssetId asset) {
    auto& doc=ui.Document;
    const auto animation=doc.ImportModel(MINVEX_EDITOR_ANIMATION_SAMPLE).Value();
    const auto rig=doc.PlaceModel(animation).Value();
    doc.SetUserKey(rig,"rig").Value();
    doc.SetSocket(rig,{"mount","Tip"}).Value();
    Transform offset;
    offset.Position.X=.2f;
    const auto item=doc.PlaceModel(asset).Value();
    doc.SetUserKey(item,"equipment").Value();
    doc.AttachToSocket(item,rig,"mount",offset).Value();
    doc.PlayAnimation(rig,0).Value();
    doc.SeekAnimation(rig,.5).Value();
    doc.PauseAnimation(rig).Value();
    const auto expected=doc.GetScene().GetWorldTransform(item);
    const auto file=folder/"equipment.mvxscene.json";
    doc.Save(file).Value();
    ui.RequestNew();
    ui.RequestOpen(file);
    const auto& scene=doc.GetScene();
    const auto parent=scene.FindObjectByUserKey("rig");
    const auto child=scene.FindObjectByUserKey("equipment");
    Check(!doc.IsDirty() && parent && child && scene.GetObject(child).Parent==parent &&
          scene.GetObject(child).AttachmentSocket=="mount" &&
          scene.GetObject(parent).Animation.State()==PlaybackState::Paused &&
          scene.GetWorldTransform(child).Elements==expected.Elements,"Equipment or pose did not reopen");
    doc.SeekAnimation(parent,.1).Value();
    Check(scene.GetWorldTransform(child).Elements!=expected.Elements,"Equipment did not follow the animated joint");
    doc.Undo().Value();
    Check(!doc.IsDirty() && scene.GetWorldTransform(child).Elements==expected.Elements,"Undo lost socket pose");
    std::puts("Equipment and animation reopen passed");
}

inline void Fonts(EditorUI& ui,const fs::path& folder) {
#if defined(_WIN32)
    const fs::path font="C:/Windows/Fonts/malgun.ttf";
#else
    const fs::path font="/System/Library/Fonts/AppleSDGothicNeo.ttc";
#endif
    if (!fs::is_regular_file(font)) {
        std::puts("Korean font recovery skipped: no system font");
        return;
    }
    auto& canvas=ui.Viewport.Ui;
    canvas.SetFontDirectory(folder/"Font",true).Value();
    UiElement title;
    title.Text="장비 설정";
    title.Layout={10,10,240,60};
    title.Typography.FontFile=font.filename();
    canvas.Add(title).Value();
    Check(!canvas.Rasterize(320,120),"Missing font silently accepted");
    canvas.SetFontDirectory(font.parent_path(),false).Value();
    canvas.RefreshFonts().Value();
    for (const float scale:{1.f,1.5f,2.f,1.f}) {
        const int w=int(320*scale),h=int(120*scale);
        const auto pixels=canvas.Rasterize(w,h,scale).Value();
        Check(pixels.size()==std::size_t(w*h*4) &&
              std::any_of(pixels.begin(),pixels.end(),[](auto value){return value!=0;}),
              "Korean text did not recover at the requested DPI scale");
    }
    std::puts("Korean font recovery and 100/150/200/100 percent UI raster passed");
}
} // namespace recovery
} // namespace lv::editor
