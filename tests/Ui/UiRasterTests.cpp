#include "TestHarness.h"
#include <minvex/Ui.h>
#include <algorithm>
#include <limits>
#include <random>

using namespace lv;
using namespace test;
namespace {
UiElement Panel(float x,float y,float w,float h,UiColor color) {
    UiElement e;e.Kind=UiKind::Panel;e.Layout={x,y,w,h};e.Normal.Fill.fill(color);return e;
}
// RefreshFonts invalidates retained pixels without changing content or input.
// Compare each incremental update with a complete paint of the same state.
void MatchesFull(UiCanvas& ui,const char* message,int width=320,int height=240,float scale=1) {
    const auto incremental=ui.Rasterize(width,height,scale).Value();
    ui.RefreshFonts().Value();
    Check(incremental==ui.Rasterize(width,height,scale).Value(),message);
}
void GraphPixels() {
    UiCanvas ui;
    auto panel=Panel(0,0,210,110,{0,0,0,0});
    panel.BlocksInput=false;
    panel.Normal.Text={0,0,0,0};
    const auto id=ui.Add(panel).Value();
    const auto empty=ui.Rasterize(220,120).Value();
    UiGraphOptions options{"","",10,{1,0,0,1},false};
    ui.SetRuntimeGraph(id,options).Value();
    ui.PushGraphSample(id,0,-10).Value();
    const auto red=[&](int x,int y) {return ui.Rasterize(220,120).Value()[(y*220+x)*4];};
    Check(red(205,55)>200,"first reading is visible at the right edge");
    ui.PushGraphSample(id,10,10).Value();
    Check(red(5,105)>200&&red(105,55)>200&&red(205,5)>200,"signed values span the inclusive time window");
    ui.PushGraphSample(id,10,10,true).Value();
    Check(red(105,55)==0,"disconnected readings have no interpolated segment");
    ui.PushGraphSample(id,10,-10).Value();
    Check(red(105,55)>200&&red(205,5)==0,"constant values stay centered after replacing the last sample");
    ui.PushGraphSample(id,12,0).Value();
    Check(red(105,55)==0&&red(165,105)>200&&red(185,55)>200,"time positions follow irregular timestamps and expired values leave the scale");
    ui.PushGraphSample(id,25,1).Value();
    Check(red(165,105)==0&&red(205,55)>200,"long idle intervals discard stale history");
    ui.SetRuntimeGraph(id,options).Value();
    ui.PushGraphSample(id,0,-std::numeric_limits<double>::max()).Value();
    ui.PushGraphSample(id,10,std::numeric_limits<double>::max()).Value();
    Check(red(105,55)>200,"opposite finite double limits normalize without overflow");
    ui.SetRuntimeGraph(id,options).Value();
    ui.PushGraphSample(id,0,-1).Value();
    for (std::size_t i=1;i<=MaxUiGraphSamples;++i) ui.PushGraphSample(id,double(i)/MaxUiGraphSamples,1).Value();
    Check(red(195,55)>200&&red(195,5)==0,"sample count evicts the oldest extreme before the time limit");
    ui.SetRuntimeGraph(id,std::nullopt).Value();
    Check(ui.Rasterize(220,120).Value()==empty,"detaching clears old cached pixels");
    options.Line[3]=0;
    ui.SetRuntimeGraph(id,options).Value();
    ui.PushGraphSample(id,1,1).Value();
    Check(ui.Rasterize(220,120).Value()==empty,"transparent strokes leave no trace");
    options.Line[3]=1;
    panel.Layout={10,10,285,150};
    panel.Layout.Rotation=.12f;
    panel.Clip=UiRect{12,12,245,180};
    panel.Normal.Text={1,1,1,1};
    ui.Set(id,panel).Value();
    options.Title="온도";
#if defined(_WIN32) || defined(__APPLE__)
    options.ShowLabels=true;
#endif
    ui.SetRuntimeGraph(id,options).Value();
    ui.PushGraphSample(id,1,1).Value();
    ui.Rasterize(480,360,1.5f).Value();
    ui.PushGraphSample(id,8,3).Value();
    MatchesFull(ui,"graph repaint respects transform, DPI and clipping",480,360,1.5f);
    panel.Visible=false;
    ui.Set(id,panel).Value();
    MatchesFull(ui,"hiding clears the graph",480,360,1.5f);
}
void GraphStyles() {
    UiCanvas ui;
    auto panel=Panel(0,0,210,110,{0,0,0,0});
    panel.Normal.Text={0,0,0,0};
    const auto id=ui.Add(panel).Value();
    UiGraphOptions o{"","",10,{1,0,0,1},false};
    o.ShowLatest=false;
    o.ShowGrid=false;
    o.YRange=UiGraphRange{-1,1};
    o.Kind=UiGraphKind::Line;
    o.Overlays={{"Mean",{0,1,0,1},UiGraphKind::Line,false}};
    ui.SetRuntimeGraph(id,o).Value();
    ui.PushGraphSamples(id,0,std::array{-.6,2.}).Value();
    ui.PushGraphSamples(id,5,std::array{.6,2.}).Value();
    ui.PushGraphSamples(id,10,std::array{-.6,2.}).Value();
    const auto paint=[&] {
        ui.UpdateGraphOptions(id,o).Value();
        return ui.Rasterize(210,110).Value();
    };
    auto pixels=paint();
    const auto original=pixels;
    const auto at=[&](int x,int y,int channel=0) {return pixels[(y*210+x)*4+channel];};
    Check(at(55,55)>180&&at(55,75)==0&&at(55,5,1)==0,"straight lines without fill or hidden channels");
    o.Kind=UiGraphKind::Curve;
    pixels=paint();
    Check(at(55,47)>170&&at(55,55)==0&&at(105,25)>180&&at(155,47)>170,
          "curve bends toward the peak and passes through the measured point");
    o.CurveStrength=.5f;
    pixels=paint();
    Check(at(55,51)>170&&at(55,47)==0&&at(55,55)==0,"half strength lies between the curve and chord");
    o.CurveStrength=0;
    Check(paint()==original,"zero strength renders exactly the straight trace");
    o.CurveStrength=1;
    o.Kind=UiGraphKind::CurveArea;
    o.FillOpacity=.8f;
    pixels=paint();
    Check(at(55,44)==0&&at(55,52)>70&&at(55,75)>30,"area gradient follows the curved boundary");
    o.Kind=UiGraphKind::Step;
    pixels=paint();
    Check(at(55,55)==0&&at(55,85)>180&&at(105,55)>180,"steps hold the earlier value until the next timestamp");
    o.Kind=UiGraphKind::Points;
    o.MarkerRadius=4;
    pixels=paint();
    Check(at(107,25)>180&&at(55,55)==0,"points honor radius without a connecting segment");
    o.MarkerRadius=0;
    o.Kind=UiGraphKind::Bars;
    o.BarWidth=10;
    pixels=paint();
    Check(at(8,70)>200&&at(8,40)==0&&at(105,40)>200&&at(105,70)==0&&at(111,40)==0,
          "positive and negative bars extend from the chosen baseline");
    o.Kind=UiGraphKind::Area;
    o.FillOpacity=.8f;
    pixels=paint();
    Check(at(55,75)>30,"area fills below the trace");
    o.Overlays[0].Visible=true;
    o.Reference=UiGraphReference{0,{0,0,1,1}};
    pixels=paint();
    Check(at(55,5,1)>180&&at(7,55,2)>140&&at(13,55,2)==0,"fixed scale clamps the overlay and draws a dashed reference");
    o.YRange.reset();
    pixels=paint();
    Check(at(105,59)>180&&at(55,5,1)>180,"auto range includes visible channels");
    o.Overlays[0].Visible=false;
    o.YRange=UiGraphRange{-1,1};
    o.Reference.reset();
    o.Kind=UiGraphKind::Line;
    o.WindowSeconds=2;
    pixels=paint();
    Check(at(55,55)==0,"zoom hides old samples");
    o.WindowSeconds=10;
    Check(paint()==original,"zoom and style changes preserve every retained row");
    o.ShowGrid=true;
    o.GridColor=UiColor{0,0,1,1};
    pixels=paint();
    Check(at(55,15,2)>60,"grid has its own color");
    ui.PushGraphSamples(id,10,std::array{-.6,2.},true).Value();
    o.ShowGrid=false;
    o.Overlays[0].Visible=true;
    pixels=paint();
    Check(at(155,55)==0&&at(155,5,1)==0,"a replacement row breaks every series at the same point");
    MatchesFull(ui,"multiseries styling agrees with a complete repaint",420,220,2);
    o.Kind=o.Overlays[0].Kind=UiGraphKind::Bars;
    o.BarWidth=12;
    ui.SetRuntimeGraph(id,o).Value();
    ui.PushGraphSamples(id,0,std::array{1.,-1.}).Value();
    ui.PushGraphSamples(id,.01,std::array{-.8,.8}).Value();
    ui.PushGraphSamples(id,10,std::array{1.,-1.}).Value();
    pixels=paint();
    Check(at(9,20)>200&&at(9,90)>200&&at(21,20,1)>200&&at(21,90,1)>200,
          "dense grouped bars retain both extrema of each channel");
    panel.Layout={1,1,1,1};
    ui.Set(id,panel).Value();
    MatchesFull(ui,"a compact chart also fits a one-pixel panel",8,8,.25f);
}
void GraphCurves() {
    UiCanvas ui;
    const auto id=ui.Add(Panel(0,0,210,110,{0,0,0,0})).Value();
    UiGraphOptions o{"","",10,{1,0,0,1},false};
    o.ShowLatest=o.ShowGrid=false;
    o.YRange=UiGraphRange{-1,1};
    o.Kind=UiGraphKind::Curve;
    o.Overlays={{"Opposite",{0,1,0,1},UiGraphKind::Curve}};
    ui.SetRuntimeGraph(id,o).Value();
    const auto add=[&](double time,double value,bool gap=false) {
        ui.PushGraphSamples(id,time,std::array{value,-value},gap).Value();
    };
    // The steep rise, plateau and reversal must stay inside the measured
    // range even when the two middle samples are separated by only 2 px.
    add(0,-.6);add(3,.4);add(3.1,.6);add(5,.6);add(10,-.6);
    const auto pixels=ui.Rasterize(210,110).Value();
    bool bounded=true;
    for (int y=0;y<110;++y) if (y<23||y>=87)
        for (int x=0;x<210;++x) bounded&=pixels[(y*210+x)*4+3]==0;
    const auto at=[&](int x,int y,int channel) {return pixels[(y*210+x)*4+channel];};
    Check(bounded&&at(85,25,0)>180&&at(85,85,1)>180,"irregular curves preserve extrema and flat spans");
    Check(at(155,47,0)>170&&at(155,62,1)>170,"each channel uses its own tangents");
    o.Kind=UiGraphKind::CurveArea;
    ui.SetRuntimeGraph(id,o).Value();
    add(0,-.6);add(2,.6);add(5,-.4,true);add(10,.4);
    const auto pairs=ui.Rasterize(210,110).Value();
    bool clear=true;
    for (int y=0;y<110;++y) clear&=pairs[(y*210+75)*4+3]==0;
    o.Kind=UiGraphKind::Area;
    o.Overlays.front().Kind=UiGraphKind::Line;
    ui.UpdateGraphOptions(id,o).Value();
    Check(clear&&pairs==ui.Rasterize(210,110).Value(),"breaks isolate tangents, strokes and fills of both pairs");
    o.Kind=o.Overlays.front().Kind=UiGraphKind::Curve;
    ui.SetRuntimeGraph(id,o).Value();
    add(0,.6);add(5,-.4);add(10,.4);
    ui.Rasterize(210,110).Value();
    o.WindowSeconds=5;
    ui.UpdateGraphOptions(id,o).Value();
    add(10,-.2);
    const auto zoom=ui.Rasterize(210,110).Value();
    ui.SetRuntimeGraph(id,o).Value();
    add(5,-.4);add(10,-.2);
    Check(zoom==ui.Rasterize(210,110).Value(),"same-time correction repaints using only visible samples");
    add(10.000000001,.8);add(11,.3);
    MatchesFull(ui,"near-coincident samples survive a scaled curve repaint",420,220,2);
}
void DamageAndStacking() {
    UiCanvas ui;
    auto under=Panel(0,0,300,220,{.1f,.2f,.4f,.8f});ui.Add(under).Value();
    auto a=Panel(28,35,80,65,{1,.1f,.2f,.7f});a.Normal.Radius={12,4,20,1};
    a.Normal.Shadow={0,0,0,.6f};a.Normal.ShadowBlur=9;a.Normal.ShadowX=-7;a.Normal.ShadowY=13;
    const auto first=ui.Add(a).Value();
    auto b=Panel(65,60,110,70,{.1f,1,.2f,.6f});b.Layout.Rotation=.22f;b.Normal.Opacity=.7f;
    const auto second=ui.Add(b).Value();
    MatchesFull(ui,"first raster matches full paint");
    a.Normal.Fill.fill({.8f,.4f,.1f,.4f});ui.Set(first,a).Value();
    MatchesFull(ui,"changed translucent layer repaints overlapping siblings in order");
    a.Layout.X=180;a.Layout.Y=120;a.Layout.Rotation=-.4f;ui.Set(first,a).Value();
    MatchesFull(ui,"moving and rotating clears old pixels including shadow");
    a.Layout.Z=10;a.Layout.X=70;a.Layout.Y=55;ui.Set(first,a).Value();
    MatchesFull(ui,"z reorder repairs old and new stacking positions");
    b.Visible=false;ui.Set(second,b).Value();MatchesFull(ui,"hiding removes cached pixels");
    b.Visible=true;b.Normal.Opacity=0;ui.Set(second,b).Value();MatchesFull(ui,"transparent element contributes no stale pixels");
    b.Normal.Opacity=.6f;ui.Set(second,b).Value();MatchesFull(ui,"restoring opacity repaints content");
    ui.Remove(first).Value();MatchesFull(ui,"removal restores underlying content");
    ui.Undo().Value();MatchesFull(ui,"undo removal restores the element");
    ui.Redo().Value();MatchesFull(ui,"redo removal removes it again");
    auto exported=ui.Rasterize(320,240).Value();const auto original=exported;exported[0]^=255;
    Check(ui.Rasterize(320,240).Value()==original,"raster export is an independent copy of retained pixels");
    ui.Clear().Value();const auto empty=ui.Rasterize(320,240).Value();
    Check(std::all_of(empty.begin(),empty.end(),[](auto byte){return byte==0;}),"clear releases visible cached content");
}
void AncestorsAndViewport() {
    UiCanvas ui;auto root=Panel(30,30,105,80,{.15f,.2f,.3f,1});
    const auto parent=ui.Add(root).Value();
    auto child=Panel(0,0,180,110,{1,.3f,.2f,.8f});child.Parent=parent;
    child.Disabled=child.Normal;child.Disabled->Fill.fill({0,0,1,1});
    const auto id=ui.Add(child).Value();
    MatchesFull(ui,"overflow-visible child can extend beyond parent damage bounds");
    root.Clip=UiRect{40,40,60,50};ui.Set(parent,root).Value();
    MatchesFull(ui,"ancestor viewport clip invalidates outlying child pixels");
    root.Clip.reset();root.Container.Overflow=UiOverflow::Scroll;root.Container.Padding.fill(7);ui.Set(parent,root).Value();
    MatchesFull(ui,"ancestor content clipping invalidates child raster");
    ui.SetScroll(parent,60,35).Value();MatchesFull(ui,"scroll updates transformed child and ancestor clip");
    root.Layout.Rotation=.3f;root.Layout.ScaleX=1.3f;root.Layout.ScaleY=.8f;ui.Set(parent,root).Value();
    MatchesFull(ui,"ancestor affine and nonuniform clipping repairs child pixels");
    root.Enabled=false;ui.Set(parent,root).Value();MatchesFull(ui,"inherited disabled style changes cached child");
    root.Enabled=true;root.Visible=false;ui.Set(parent,root).Value();MatchesFull(ui,"inherited visibility clears entire subtree");
    root.Visible=true;ui.Set(parent,root).Value();MatchesFull(ui,"subtree becomes visible again");
    child.Layout.AnchorX=child.Layout.PivotX=1;child.Layout.X=-3;ui.Set(id,child).Value();
    MatchesFull(ui,"fractional DPI uses resolved dimensions and transforms",355,263,1.5f);
    MatchesFull(ui,"framebuffer resize replaces retained image",277,187,.75f);
    child.Layout.X=2000;ui.Set(id,child).Value();MatchesFull(ui,"moving offscreen removes former pixels",277,187,.75f);
    child.Layout.X=-3;ui.Set(id,child).Value();MatchesFull(ui,"moving onscreen restores clipped pixels",277,187,.75f);
}
void InputAndText() {
#if defined(_WIN32) || defined(__APPLE__)
    UiCanvas ui;UiElement button;button.Kind=UiKind::Button;button.Layout={15,15,185,65};button.Text="Cached 한글";
    button.Normal.Fill.fill({.1f,.2f,.4f,1});button.Hover=button.Normal;button.Hover->Text={1,0,0,1};
    button.Pressed=button.Normal;button.Pressed->Text={0,1,0,1};button.Focused=button.Normal;button.Focused->Text={0,0,1,1};
    const auto id=ui.Add(button).Value();MatchesFull(ui,"text initial raster");
    ui.ProcessInput({UiInputType::Move,40,40},320,240).Value();MatchesFull(ui,"hover text color invalidates retained pixels");
    ui.ProcessInput({UiInputType::Down,40,40},320,240).Value();MatchesFull(ui,"pressed style invalidates retained pixels");
    ui.ProcessInput({UiInputType::Up,250,200},320,240).Value();MatchesFull(ui,"focused style restores pixels after release outside");
    ui.ProcessInput({UiInputType::Cancel},320,240).Value();MatchesFull(ui,"cancel restores normal pixels");
    {
        UiCanvas meter,reference;
        UiElement label;
        label.Layout={11,18,294,154};
        label.Normal.Fill.fill({.018f,.036f,.064f,.96f});
        label.Normal.Radius.fill(8);
        label.Normal.Text={.38f,1,.84f,1};
        const auto id=meter.Add(label).Value();
        // A sub-byte shadow takes the general paint path but rounds to zero.
        label.Normal.Shadow={0,0,0,.0001f};
        const auto full=reference.Add(label).Value();
        for (auto text:{"08:00\nPV  5.6 kW\nStorage  2.0","08:09\nPV  5.6 kW\nStorage  3.0",
                        "08:10\nPV  0\nStorage  3.0","08:10\n\nStorage  3.0",""}) {
            meter.SetRuntimeText(id,text).Value();
            reference.SetRuntimeText(full,text).Value();
            reference.RefreshFonts().Value();
            Check(meter.Rasterize(320,200).Value()==reference.Rasterize(320,200).Value(),
                  "repainting changed meter rows matches a full layered paint including erased glyphs");
        }
    }
    {
        UiCanvas cached;
        auto decorated=button;
        decorated.Layout={25,35,230,85};
        decorated.Layout.Rotation=.29f;
        decorated.Normal.Shadow={0,0,0,.45f};
        decorated.Normal.Opacity=.65f;
        auto backdrop=Panel(5,5,250,180,{.2f,.1f,.5f,.8f});
        cached.Add(backdrop).Value();
        const auto label=cached.Add(decorated).Value();
        auto cover=Panel(70,65,54,90,{.1f,.8f,.2f,.45f});
        cached.Add(cover).Value();
        cached.Rasterize(320,240,1.25f).Value();
        for (const std::string_view value : {"42.125 C", "42.126 C", "42.126", "1", ""}) {
            cached.SetRuntimeText(label,value).Value();
            UiCanvas fresh;
            fresh.Add(backdrop).Value();
            auto authored=decorated;
            authored.Text=value;
            fresh.Add(authored).Value();
            fresh.Add(cover).Value();
            Check(cached.Rasterize(320,240,1.25f).Value()==fresh.Rasterize(320,240,1.25f).Value(),
                  "changed runtime glyphs match complete affine paint with translucent overlapping widgets");
        }
        cached.SetRuntimeText(label,std::nullopt).Value();
        MatchesFull(cached,"restoring authored text after independent glyph updates",320,240,1.25f);
    }
    button.Text="I";ui.Set(id,button).Value();MatchesFull(ui,"shorter text removes old glyph pixels");
    UiTextRun a;a.Text="Rich ";a.Color=UiColor{1,0,1,1};a.Size=26.0f;
    UiTextRun b;b.Text="type";b.Size=14.0f;button.Runs={a,b};ui.Set(id,button).Value();
    MatchesFull(ui,"rich runs replace plain text after incremental update");
    button.Runs[0].Color=UiColor{0,1,1,1};ui.Set(id,button).Value();
    MatchesFull(ui,"rich text RGB changes with unchanged glyph alpha invalidate the affected pixels");
    button.Layout.HeightSizing=UiSizing::Hug;button.Runs[1].Text="wrapping text wrapping text wrapping text";ui.Set(id,button).Value();
    MatchesFull(ui,"intrinsic text size change updates old and new bounds");
    TemporaryDirectory temp;ui.SetFontDirectory(temp.Path/"Font",true).Value();
#if defined(_WIN32)
    const auto font=std::filesystem::path(L"C:/Windows/Fonts/segoeui.ttf");
#else
    const auto font=std::filesystem::path("/System/Library/Fonts/Supplemental/Arial.ttf");
#endif
    if (std::filesystem::exists(font)) {
        std::filesystem::copy_file(font,temp.Path/"Font"/"Local.ttf");
        button.Runs.clear();button.Text="Refresh";button.Typography.FontFile="Local.ttf";ui.Set(id,button).Value();
        ui.Rasterize(320,240).Value();
        Write(temp.Path/"Font"/"Local.ttf","invalid font");ui.RefreshFonts().Value();
        Check(!ui.Rasterize(320,240),"font refresh invalidates cached custom-font pixels and diagnoses new data");
        std::filesystem::copy_file(font,temp.Path/"Font"/"Local.ttf",std::filesystem::copy_options::overwrite_existing);ui.RefreshFonts().Value();
        MatchesFull(ui,"font restored after failed raster repaints successfully");
        ui.SetFontDirectory(temp.Path/"OtherFont",true).Value();Write(temp.Path/"OtherFont"/"Local.ttf","invalid font");
        Check(!ui.Rasterize(320,240),"changing font directory never reuses an old file with the same relative name");
        ui.Undo().Value();MatchesFull(ui,"undo font directory restores its raster after failed replacement");
    }
    button.Layout.HeightSizing=UiSizing::Fixed;button.Layout.X=2000;button.Typography.FontFile="missing.ttf";ui.Set(id,button).Value();
    Check(!ui.Rasterize(320,240),"changed offscreen text still validates missing font");
    button.Typography.FontFile.clear();button.Layout.X=15;ui.Set(id,button).Value();
    MatchesFull(ui,"failed offscreen paint never publishes partial cache state");
    ui.Save(temp.File("ui.json")).Value();button.Text="Before load";ui.Set(id,button).Value();ui.Rasterize(320,240).Value();
    ui.Load(temp.File("ui.json")).Value();MatchesFull(ui,"load remaps IDs and replaces cached content");
    ui.Undo().Value();MatchesFull(ui,"undo load restores previous content and ID space");
    ui.BeginEdit().Value();button.Text="Cancelled text";button.Layout.Y=130;ui.Set(id,button).Value();ui.Rasterize(320,240).Value();
    ui.CancelEdit().Value();MatchesFull(ui,"cancel edit clears intermediate pixels and restores baseline");
#endif
}
void DifferentialUpdates() {
    UiCanvas ui;std::vector<UiId> ids;
    for (int i=0;i<8;++i) {auto e=Panel(float(i*22),float(20+i*11),50,40,{i/8.0f,.4f,.8f,.7f});e.Normal.Radius.fill(9);ids.push_back(ui.Add(e).Value());}
    ui.Rasterize(240,180).Value();std::minstd_rand random(413);
    for (int i=0;i<48;++i) {
        const auto id=ids[random()%ids.size()];auto e=ui.Get(id).Value();
        e.Layout.X=float(int(random()%250)-35);e.Layout.Y=float(int(random()%180)-20);
        e.Layout.Rotation=(int(random()%13)-6)*.12f;e.Layout.ScaleX=.4f+(random()%12)*.1f;e.Layout.ScaleY=.4f+(random()%12)*.1f;
        e.Normal.Opacity=(random()%11)*.1f;e.Layout.Z=int(random()%5);
        if (i%3==0) {e.Normal.Shadow={0,0,0,.5f};e.Normal.ShadowBlur=5;}
        ui.Set(id,e).Value();MatchesFull(ui,"deterministic affine/opacity/stacking update matches complete paint",240,180);
    }
    UiCanvas large;large.Add(Panel(5,5,20,20,{1,0,0,1})).Value();
    auto image=large.Rasterize(3000,3000).Value();
    Check(image[(10*3000+10)*4]==255&&image.back()==0,"image over retained-cache budget still exports correctly");
    MatchesFull(large,"returning from over-budget raster to smaller viewport remains correct",100,100);
}
}
int main() {
    try {GraphPixels();GraphStyles();GraphCurves();DamageAndStacking();AncestorsAndViewport();InputAndText();DifferentialUpdates();}
    catch (const std::exception& error) {Check(false,error.what());}
    return Finish();
}
