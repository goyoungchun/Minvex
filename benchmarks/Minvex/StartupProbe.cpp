#include <minvex/Version.h>
#include <minvex/Viewer.h>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <windows.h>
#include <dwmapi.h>

namespace {
constexpr int Width = 1280, Height = 720;
long long Counter() {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

// The first callback precedes drawing. Only accept a composed client area
// containing geometry on the uniform clear color, with the app in front.
struct Observation {
    long long Ticks = 0;
    int Changed = 0;
    std::vector<RGBQUAD> Preview;

    bool Capture(HWND window) {
        DWORD pid = 0, cloaked = 0;
        RECT bounds{};
        if (!window || !GetWindowThreadProcessId(window, &pid) || pid != GetCurrentProcessId() ||
            !IsWindowVisible(window) || IsIconic(window) || window != GetForegroundWindow() ||
            FAILED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || cloaked ||
            !GetClientRect(window, &bounds) || bounds.right != Width || bounds.bottom != Height) {
            throw std::runtime_error("Expected a visible foreground 1280x720 client area.");
        }
        if (FAILED(DwmFlush())) { throw std::runtime_error("Cannot wait for desktop composition."); }
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB};
        HDC source = GetDC(window);
        HDC memory = source ? CreateCompatibleDC(source) : nullptr;
        void* pixels = nullptr;
        HBITMAP bitmap = memory ? CreateDIBSection(source, &info, DIB_RGB_COLORS, &pixels, nullptr, 0) : nullptr;
        HGDIOBJ previous = bitmap ? SelectObject(memory, bitmap) : nullptr;
        const bool copied = previous && BitBlt(memory, 0, 0, Width, Height, source, 0, 0, SRCCOPY) && GdiFlush();
        const auto captured = Counter();
        if (previous) { SelectObject(memory, previous); }
        if (memory) { DeleteDC(memory); }
        if (source) { ReleaseDC(window, source); }
        if (!copied || !pixels || window != GetForegroundWindow()) {
            if (bitmap) { DeleteObject(bitmap); }
            throw std::runtime_error("Client readback failed or the window lost focus.");
        }
        const auto* data = static_cast<const RGBQUAD*>(pixels);
        // Exclude rounded window edges from the background reference.
        const auto background = data[16 * Width + 16];
        const auto different = [background](RGBQUAD p) {
            return std::max({std::abs(p.rgbBlue - background.rgbBlue), std::abs(p.rgbGreen - background.rgbGreen),
                             std::abs(p.rgbRed - background.rgbRed)}) >= 16;
        };
        Changed = 0;
        int corners = 0;
        Preview.clear();
        for (int y = 0; y < Height; y += 4) {
            for (int x = 0; x < Width; x += 4) {
                const auto p = data[y * Width + x];
                const bool inside = x >= 12 && x < Width - 12 && y >= 12 && y < Height - 12;
                Preview.push_back(inside ? p : background);
                if (inside && different(p)) {
                    ++Changed;
                    if ((x < 32 || x >= Width - 32) && (y < 32 || y >= Height - 32)) { ++corners; }
                }
            }
        }
        DeleteObject(bitmap);
        if (corners || Changed < Width * Height / 1600) { return false; }
        Ticks = captured;
        return true;
    }

    void Save(const std::filesystem::path& path) const {
        BITMAPINFOHEADER info{sizeof(BITMAPINFOHEADER), Width/4, -Height/4, 1, 32, BI_RGB};
        constexpr DWORD offset = sizeof(BITMAPFILEHEADER) + sizeof(info);
        const auto bytes = static_cast<DWORD>(Preview.size() * sizeof(RGBQUAD));
        BITMAPFILEHEADER header{0x4d42, offset + bytes, 0, 0, offset};
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(&header), sizeof(header));
        file.write(reinterpret_cast<const char*>(&info), sizeof(info));
        file.write(reinterpret_cast<const char*>(Preview.data()), bytes);
        file.close();
        if (!file) { throw std::runtime_error("Cannot save model preview."); }
    }
};
}

int wmain(int argc, wchar_t** argv) {
    const auto entry = Counter();
    try {
        if (argc != 3) { throw std::invalid_argument("Expected a model file and output directory."); }
        const std::filesystem::path path(argv[1]), output(argv[2]);
        lv::AssetRegistry assets;
        const auto importStart = Counter();
        const auto model = assets.LoadModel(path);
        const auto importEnd = Counter();
        if (assets.Size() != 1 || !model || model->Meshes.empty()) { throw std::runtime_error("Empty import."); }
        lv::ViewerOptions options;
        options.Width = Width;
        options.Height = Height;
        options.Title = "Minvex startup " + std::to_string(GetCurrentProcessId());
        options.VSync = options.HighDpi = options.AutoFrame = options.EnableDefaultInput = false;
        options.ClearColor = {.035f, .045f, .065f, 1};
        options.Quality = lv::MakeQualityProfile(lv::QualityPreset::Low);
        options.Quality.Overrides.TargetFps = 0;
        options.Quality.Overrides.OnDemand = lv::OnDemandMode::Off;
        lv::Viewer viewer(options);
        viewer.GetScene().AddModel(model);
        viewer.FrameScene().Value();

        Observation image;
        image.Preview.reserve(Width * Height / 16);
        long long firstCallback = 0;
        std::optional<lv::TelemetrySnapshot> snapshot;
        lv::ViewerRunOptions run;
        run.FrameLimit = 5;
        run.OnFrame = [&](lv::Viewer& active, const lv::ViewerFrameInfo& frame) {
            if (frame.FramebufferWidth != Width || frame.FramebufferHeight != Height) {
                throw std::runtime_error("Unexpected framebuffer size.");
            }
            if (!frame.FrameNumber) { firstCallback = Counter(); return; }
            if (!image.Capture(FindWindowA(nullptr, options.Title.c_str()))) { return; }
            snapshot = active.GetTelemetry().Value();
            if (!snapshot->Live || !snapshot->Frames.TotalRenderedFrames || !snapshot->Frames.DrawCalls ||
                !snapshot->Frames.Triangles || snapshot->Hardware.Backend != lv::GraphicsBackend::D3D11) {
                throw std::runtime_error("No live D3D11 model draw.");
            }
            active.RequestClose();
        };
        viewer.Run(run).Value();
        if (!snapshot || !firstCallback || !image.Ticks) { throw std::runtime_error("Model display not observed."); }
        image.Save(output / "model.bmp");
        lv::SaveTelemetry(*snapshot, output / "telemetry.json").Value();
        LARGE_INTEGER frequency{};
        QueryPerformanceFrequency(&frequency);
        std::ofstream file(output / "probe.json");
        file << "{\"format\":\"MinvexStartupProbe\",\"version\":1,\"engineVersion\":\"" << lv::Version
             << "\",\"compiler\":\"" << MINVEX_STARTUP_COMPILER
             << "\",\"ticksPerSecond\":" << frequency.QuadPart << ",\"entry\":" << entry
             << ",\"importStart\":" << importStart << ",\"importEnd\":" << importEnd
             << ",\"firstCallback\":" << firstCallback << ",\"observed\":" << image.Ticks
             << ",\"changedPixels\":" << image.Changed << ",\"meshes\":" << model->Meshes.size() << "}\n";
        file.close();
        if (!file) { throw std::runtime_error("Cannot save startup data."); }
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Minvex startup: %s\n", error.what());
        return 1;
    }
}
