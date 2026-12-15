#pragma once

#include "DisplayCapture.h"

#if defined(_WIN32)
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#undef GetObject
#elif defined(__APPLE__)
#import <Cocoa/Cocoa.h>
#endif

namespace capture {

// Encode linear RGB once. Alpha stays linear and unassociated on both platforms.
inline void SavePng(const std::filesystem::path& path, int width, int height,
                    std::span<const std::uint8_t> rgba, bool alreadySrgb=false) {
    if (width<=0 || height<=0 || rgba.size()!=std::uint64_t(width)*height*4 || rgba.size()>UINT32_MAX) {
        throw std::invalid_argument("Unexpected RGBA capture size.");
    }
    const auto encode = [&](std::uint8_t* pixels, bool bgr) {
        const auto rgb=[&](std::uint8_t c) {return alreadySrgb ? c:SrgbByte(c);};
        for (std::size_t i=0; i<rgba.size(); i+=4) {
            pixels[i] = rgb(rgba[i+(bgr ? 2 : 0)]);
            pixels[i+1] = rgb(rgba[i+1]);
            pixels[i+2] = rgb(rgba[i+(bgr ? 0 : 2)]);
            pixels[i+3] = rgba[i+3];
        }
    };
#if defined(_WIN32)
    using Microsoft::WRL::ComPtr;
    const auto check = [](HRESULT status) {
        if (FAILED(status)) { throw std::runtime_error("Cannot write PNG with Windows Imaging Component."); }
    };
    struct Apartment {
        HRESULT status = CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        ~Apartment() { if (SUCCEEDED(status)) { CoUninitialize(); } }
    } apartment;
    if (apartment.status!=RPC_E_CHANGED_MODE) { check(apartment.status); }
    ComPtr<IWICImagingFactory> factory;
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
    ComPtr<IWICStream> stream;
    check(factory->CreateStream(&stream));
    check(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE));
    ComPtr<IWICBitmapEncoder> encoder;
    check(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder));
    check(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache));
    ComPtr<IWICBitmapFrameEncode> frame;
    check(encoder->CreateNewFrame(&frame,nullptr));
    check(frame->Initialize(nullptr));
    check(frame->SetSize(width,height));
    auto format = GUID_WICPixelFormat32bppBGRA;
    check(frame->SetPixelFormat(&format));
    if (format!=GUID_WICPixelFormat32bppBGRA) { throw std::runtime_error("PNG encoder needs BGRA8."); }
    ComPtr<IWICMetadataQueryWriter> metadata;
    check(frame->GetMetadataQueryWriter(&metadata));
    PROPVARIANT intent{};
    intent.vt = VT_UI1; // Perceptual intent (0) in the PNG sRGB chunk.
    check(metadata->SetMetadataByName(L"/sRGB/RenderingIntent",&intent));
    std::vector<std::uint8_t> pixels(rgba.size());
    encode(pixels.data(),true);
    check(frame->WritePixels(height,UINT(width)*4,UINT(pixels.size()),pixels.data()));
    check(frame->Commit());
    check(encoder->Commit());
#elif defined(__APPLE__)
    @autoreleasepool {
        NSBitmapImageRep* bitmap = [[NSBitmapImageRep alloc]
            initWithBitmapDataPlanes:nullptr pixelsWide:width pixelsHigh:height
            bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
            bitmapFormat:NSBitmapFormatAlphaNonpremultiplied bytesPerRow:NSInteger(width)*4 bitsPerPixel:32];
        if (!bitmap.bitmapData) { throw std::runtime_error("Cannot allocate a PNG bitmap."); }
        encode(bitmap.bitmapData,false);
        auto tagged = [bitmap bitmapImageRepByRetaggingWithColorSpace:[NSColorSpace sRGBColorSpace]];
        auto png = [tagged representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        auto file = [[NSFileManager defaultManager] stringWithFileSystemRepresentation:path.c_str()
                                                                              length:path.native().size()];
        if (!file || ![png writeToFile:file atomically:YES]) { throw std::runtime_error("Cannot write PNG."); }
    }
#endif
}
} // namespace capture
