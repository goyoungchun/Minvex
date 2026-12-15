#pragma once
#include <minvex/Result.h>
#include <array>
#include <cstdint>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lv {
using UiId = std::uint64_t;
inline constexpr UiId NoUi = 0;
using UiColor = std::array<float,4>; // Straight sRGB + linear alpha, [0,1].
inline constexpr std::size_t MaxUiGraphSamples = 4096;
inline constexpr std::size_t MaxUiGraphSeries = 4; // Primary plus three overlays.
enum class UiGraphKind { Line, Area, Step, Bars, Points, Curve, CurveArea };
struct UiGraphSeries {
    std::string Name; // Legend, up to 64 UTF-8 bytes.
    UiColor Color{1,.73f,.29f,1};
    UiGraphKind Kind=UiGraphKind::Line;
    bool Visible=true; // Hidden channels still receive samples.
    bool operator==(const UiGraphSeries&) const = default;
};
struct UiGraphRange {
    double Minimum=0,Maximum=1;
    bool operator==(const UiGraphRange&) const = default;
};
struct UiGraphReference {
    double Value=0;
    UiColor Color{1,.61f,.3f,.9f};
    bool operator==(const UiGraphReference&) const = default;
};
struct UiGraphOptions {
    std::string Title, Unit; // Single-line UTF-8, up to 128 and 32 bytes.
    double WindowSeconds = 10; // Positive, ending at the most recent sample.
    UiColor Line{.25f,.92f,.81f,1};
    bool ShowLabels = true; // Native title, latest value and axes at 240x120 or larger.
    UiGraphKind Kind=UiGraphKind::Area;
    float LineWidth=2.2f, MarkerRadius=0, BarWidth=14; // .5..12, 0..10, 1..128 logical pixels.
    float FillOpacity=.2f; // Area and CurveArea gradient.
    double BarBaseline=0;
    bool ShowGrid=true, ShowLatest=true;
    std::optional<UiColor> GridColor; // Defaults to subdued panel text.
    std::optional<UiGraphRange> YRange; // Otherwise auto-scale all visible series.
    std::optional<UiGraphReference> Reference; // Dashed horizontal guide.
    std::optional<unsigned> Decimals; // 0..6, otherwise five significant digits.
    std::vector<UiGraphSeries> Overlays; // Same timestamps, units and Y axis.
    float CurveStrength=1; // 0 = straight, 1 = shape-preserving cubic through the samples.
    bool operator==(const UiGraphOptions&) const = default;
};
enum class UiKind { Text, Button, Panel, NumberInput };
enum class UiAlign { Start, Center, End };
struct UiRect { float X=0,Y=0,Width=0,Height=0; bool operator==(const UiRect&) const = default; };
enum class UiSizing { Fixed, Fill, Hug };
enum class UiFlow { Absolute, Row, Column, Grid };
enum class UiJustify { Start, Center, End, SpaceBetween, SpaceAround };
enum class UiCrossAlign { Start, Center, End, Stretch };
enum class UiOverflow { Visible, Clip, Scroll };
struct UiLayout {
    float X=24,Y=24,Width=240,Height=48;
    float AnchorX=0,AnchorY=0,PivotX=0,PivotY=0;
    float Rotation=0,ScaleX=1,ScaleY=1; // Radians; rotation/scale around pivot.
    int Z=0; // Sibling stacking order; stable insertion order within each Z.
    UiSizing WidthSizing=UiSizing::Fixed,HeightSizing=UiSizing::Fixed;
    float MinWidth=1,MinHeight=1,MaxWidth=2048,MaxHeight=2048,Flex=1;
    bool Absolute=false; // Opt out of the parent's flow.
    int Order=0; // Flow layout order; does not change Z or keyboard creation order.
    bool operator==(const UiLayout&) const = default;
};
struct UiContainer {
    UiFlow Flow=UiFlow::Absolute;
    std::array<float,4> Padding{0,0,0,0};
    float GapX=8,GapY=8;
    int Columns=2; // Uniform grid tracks.
    UiJustify Justify=UiJustify::Start;
    UiCrossAlign Align=UiCrossAlign::Start;
    UiOverflow Overflow=UiOverflow::Visible;
    bool operator==(const UiContainer&) const = default;
};
struct UiTextStyle {
    std::string Family; // Empty selects OS UI font. UTF-8.
    std::filesystem::path FontFile; // Empty = system; otherwise relative to Font directory.
    float Size=18,LineHeight=1.25f,LetterSpacing=0;
    int Weight=400; // 100..900
    bool Italic=false,Underline=false,StrikeThrough=false,Wrap=true;
    UiAlign Horizontal=UiAlign::Start,Vertical=UiAlign::Center;
    std::array<float,4> Padding{12,8,12,8}; // Left, top, right, bottom.
    bool operator==(const UiTextStyle&) const = default;
};
// Missing overrides inherit the element's typography / active text color.
struct UiTextRun {
    std::string Text;
    std::optional<std::string> Family;
    std::optional<std::filesystem::path> FontFile;
    std::optional<float> Size,LetterSpacing;
    std::optional<int> Weight;
    std::optional<bool> Italic,Underline,StrikeThrough;
    std::optional<UiColor> Color;
    bool operator==(const UiTextRun&) const = default;
};
struct UiStyle {
    UiColor Text{1,1,1,1};
    std::array<UiColor,4> Fill{{{0,0,0,0},{0,0,0,0},{0,0,0,0},{0,0,0,0}}}; // TL, TR, BR, BL.
    std::array<float,4> Radius{0,0,0,0}; // TL, TR, BR, BL, logical pixels.
    UiColor Border{0,0,0,0},Shadow{0,0,0,0};
    float BorderWidth=0,ShadowX=0,ShadowY=4,ShadowBlur=8,Opacity=1;
    bool operator==(const UiStyle&) const = default;
};
struct UiNumberInput {
    std::optional<double> InitialValue, Minimum, Maximum; // Inclusive bounds.
    std::string Unit; // Display suffix, UTF-8, at most 64 bytes.
    bool operator==(const UiNumberInput&) const = default;
};
enum class UiNumberState { Empty, Valid, Invalid };
struct UiNumberValue {
    UiNumberState State = UiNumberState::Empty;
    std::string Text; // Current decimal buffer without the unit.
    std::optional<double> Value; // Present only in the Valid state.
};
struct UiElement {
    UiId Id=NoUi; // Assigned by Add; ignored in Add's description.
    std::string Name,Text;
    UiKind Kind=UiKind::Text;
    UiLayout Layout;
    UiTextStyle Typography;
    UiStyle Normal;
    // Optional complete overrides, not partial patches.
    std::optional<UiStyle> Hover,Pressed,Focused,Disabled;
    bool Visible=true,Enabled=true,BlocksInput=true;
    std::optional<UiRect> Clip; // Viewport-aligned logical clip, also clips shadow/input.
    UiId Parent=NoUi; // Parent must be a Panel; Remove removes its subtree.
    UiContainer Container;
    std::vector<UiTextRun> Runs; // When nonempty, replaces Text for display.
    std::optional<UiNumberInput> Number; // Required for NumberInput; Text is its empty placeholder.
    std::string BindingKey; // Optional unique, case-sensitive UTF-8 (up to 128 bytes); persisted.
    bool operator==(const UiElement&) const = default;
};
struct UiLayoutBox {
    UiId Id=NoUi;
    float Width=0,Height=0,ContentWidth=0,ContentHeight=0,ScrollX=0,ScrollY=0;
    // Local top-left to viewport: x'=a*x+c*y+tx, y'=b*x+d*y+ty.
    std::array<float,6> Transform{1,0,0,1,0,0};
    bool Visible=true,Enabled=true;
};
struct UiHistoryState { bool CanUndo=false,CanRedo=false,Editing=false,Dirty=false; std::size_t UndoCount=0,RedoCount=0; };
struct UiFont { std::string Family; std::filesystem::path File; };
enum class UiInputType { Move,Down,Up,Cancel,Tab,ActivateDown,ActivateUp,Scroll,Character,Backspace,ClearNumber,Dismiss,SelectAll };
struct UiInput {
    UiInputType Type=UiInputType::Move;
    float X=0,Y=0;
    bool Shift=false,Repeat=false;
    float ScrollX=0,ScrollY=0;
    char32_t Character=0;
};
// Retained, viewport-space overlay; construct/use/destroy on one owner thread.
// No global font installation, callbacks, graphics handles or Scene ownership.
namespace detail { class UiRenderer; }
class UiCanvas final {
public:
    UiCanvas();
    ~UiCanvas();
    UiCanvas(const UiCanvas&)=delete;
    UiCanvas& operator=(const UiCanvas&)=delete;
    Result<UiId> Add(const UiElement& description);
    Result<void> Set(UiId id,const UiElement& description);
    // Plain display text for Text/Button, including an empty string. Pass nullopt
    // to restore authored Text/Runs. Excluded from Get, save and edit history.
    Result<void> SetRuntimeText(UiId id,std::optional<std::string_view> text);
    // Start an empty, auto-scaled time series on a Panel. nullopt removes it.
    // The canvas owns the options and samples, outside document and edit history.
    Result<void> SetRuntimeGraph(UiId id,const std::optional<UiGraphOptions>& options);
    // Restyle or zoom within the last MaxUiGraphSamples rows. Keep channel order and count.
    Result<void> UpdateGraphOptions(UiId id,const UiGraphOptions& options);
    // Nonnegative, nondecreasing seconds and finite values. Equal times replace
    // the newest sample. Use breakBefore after missing readings or a reconnect.
    Result<void> PushGraphSample(UiId id,double timeSeconds,double value,bool breakBefore=false);
    // One complete row. Supply the primary value followed by each overlay in order.
    Result<void> PushGraphSamples(UiId id,double timeSeconds,std::span<const double> values,bool breakBefore=false);
    Result<UiNumberValue> GetNumberInput(UiId id) const;
    // Updates the runtime buffer. nullopt clears it; invalid numbers leave it unchanged.
    Result<void> SetNumberInputValue(UiId id,std::optional<double> value);
    Result<UiElement> Get(UiId id) const; // Independent copy.
    Result<UiId> FindByBindingKey(std::string_view key) const; // NoUi when absent.
    Result<std::vector<UiElement>> Elements() const;
    Result<void> Remove(UiId id);
    Result<void> Clear();
    Result<std::vector<UiLayoutBox>> ResolveLayout(float logicalWidth,float logicalHeight) const;
    Result<void> SetScroll(UiId id,float x,float y); // Runtime only, clamped during layout.
    Result<void> BeginEdit();
    Result<void> CommitEdit();
    Result<void> CancelEdit();
    Result<void> Undo();
    Result<void> Redo();
    Result<UiHistoryState> History() const;
    Result<void> ClearHistory(); // Keeps content and its dirty state.
    Result<bool> ProcessInput(const UiInput& input,float logicalWidth,float logicalHeight);
    Result<std::vector<UiId>> PollActivations(); // Drains queue; at most 1024.
    Result<void> SetFontDirectory(const std::filesystem::path& directory,bool create=false);
    Result<std::filesystem::path> FontDirectory() const;
    Result<std::vector<UiFont>> Fonts(bool includeSystem=true) const; // Explicit rescan.
    Result<void> RefreshFonts(); // Invalidates raster cache after changing font files.
    Result<void> Save(const std::filesystem::path& path) const;
    Result<void> Load(const std::filesystem::path& path); // Transactional; runtime IDs remapped.
    std::uint64_t Revision() const noexcept; // Owner thread, for render integration.
    UiId Focused() const noexcept;
    bool Empty() const noexcept;
    // Pixel export uses native text shaping. Premultiplied RGBA8, top-left origin.
    // width/height 1..4096, scale .25..4; unsupported OS returns UnsupportedFeature.
    Result<std::vector<std::uint8_t>> Rasterize(int width,int height,float scale=1) const;
private:
    friend class detail::UiRenderer;
    struct RasterRegion {
        int X=0,Y=0,Width=0,Height=0;
        std::vector<std::uint8_t> Pixels;
    };
    // The renderer can apply a partial uploads when its bitmap matches the CPU
    // cache revision. Other consumers get the complete, independent bitmap.
    Result<std::vector<RasterRegion>> RasterizeRegions(int width,int height,float scale,
        std::optional<std::uint64_t> uploadedRevision) const;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace lv
