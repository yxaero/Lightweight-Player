#pragma once
#include "probe_report.hpp"
#include <d3d11_1.h>
#include <dcomp.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

enum class OverlayMode { Off, InFrameHidden, InFrameShown, VisualHidden, VisualShown };

// A fixed opaque control for the generated SDR composition comparison.
class StaticSdrOverlay {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    const OverlayMode mode;
    RECT rect{};
    Ptr<ID3D11DeviceContext1> clearContext;
    Ptr<IDCompositionDevice> composition;
    Ptr<IDCompositionTarget> target;
    Ptr<IDCompositionVisual> videoVisual, patchVisual;
    Ptr<IDCompositionSurface> patchSurface;
    Ptr<IDXGISwapChainMedia> media;
    static constexpr FLOAT color[]{240.f / 255.f, 64.f / 255.f, 192.f / 255.f, 1.f};

    static void check(HRESULT hr, const char *api) {
        if (FAILED(hr))
            throw std::runtime_error(std::string(api) + " 0x" + probe::hex32(static_cast<UINT>(hr)));
    }
    void paintSurface(ID3D11Device *device, LONG patchWidth, LONG patchHeight) {
        Ptr<IDXGISurface> update;
        POINT offset{};
        check(patchSurface->BeginDraw(nullptr, IID_PPV_ARGS(update.GetAddressOf()), &offset),
              "Overlay surface BeginDraw");
        try {
            Ptr<IDXGISurface2> surface;
            check(update.As(&surface), "Overlay update IDXGISurface2");
            Ptr<ID3D11Texture2D> texture;
            UINT subresource{};
            check(surface->GetResource(IID_PPV_ARGS(texture.GetAddressOf()), &subresource),
                  "Overlay surface subresource");
            D3D11_TEXTURE2D_DESC desc{};
            texture->GetDesc(&desc);
            if (!desc.MipLevels || subresource >= desc.ArraySize * desc.MipLevels ||
                desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM || desc.SampleDesc.Count != 1)
                throw std::runtime_error("Unexpected DirectComposition overlay update texture");
            D3D11_RENDER_TARGET_VIEW_DESC view{};
            view.Format = desc.Format;
            const UINT mip = subresource % desc.MipLevels;
            if (desc.ArraySize == 1) {
                view.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
                view.Texture2D.MipSlice = mip;
            } else {
                view.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
                view.Texture2DArray.MipSlice = mip;
                view.Texture2DArray.FirstArraySlice = subresource / desc.MipLevels;
                view.Texture2DArray.ArraySize = 1;
            }
            Ptr<ID3D11RenderTargetView> rtv;
            check(device->CreateRenderTargetView(texture.Get(), &view, &rtv), "Overlay surface RTV");
            const RECT updateRect{offset.x, offset.y, offset.x + patchWidth, offset.y + patchHeight};
            clearContext->ClearView(rtv.Get(), color, &updateRect, 1);
        } catch (...) {
            patchSurface->EndDraw();
            throw;
        }
        check(patchSurface->EndDraw(), "Overlay surface EndDraw");
    }

  public:
    explicit StaticSdrOverlay(OverlayMode selected) : mode(selected) {}
    bool enabled() const { return mode != OverlayMode::Off; }
    bool separate() const { return mode == OverlayMode::VisualHidden || mode == OverlayMode::VisualShown; }
    bool shown() const { return mode == OverlayMode::InFrameShown || mode == OverlayMode::VisualShown; }

    void initialize(ID3D11Device *device, ID3D11DeviceContext *immediate, IDXGIDevice *dx,
                    IDXGISwapChain1 *chain, HWND hwnd, LONG width, LONG height, probe::Json &presentation) {
        if (!enabled())
            return;
        rect = {width / 2, height / 4, 3 * width / 4, 3 * height / 4};
        auto &receipt = presentation["overlay"];
        receipt = {{"path", separate() ? "separate-visual" : "in-frame"},
                   {"shown", shown()},
                   {"rect", {rect.left, rect.top, rect.right, rect.bottom}},
                   {"rgba", {240, 64, 192, 255}},
                   {"windowHwnd", reinterpret_cast<std::uintptr_t>(hwnd)},
                   {"sceneCommits", 0},
                   {"drawCalls", 0},
                   {"staticSurfaceDraws", 0},
                   {"backBufferDraws", 0},
                   {"backBufferIdentityChecks", 0},
                   {"visualAttached", false},
                   {"videoVisualUsesSwapChain", false},
                   {"visualOrder", nullptr},
                   {"staticContentType", nullptr},
                   {"rgbSamples", probe::Json::array()}};
        if (rect.right <= rect.left || rect.bottom <= rect.top)
            throw std::runtime_error("Diagnostic video too small for the bounded overlay");
        if (shown()) {
            check(immediate->QueryInterface(IID_PPV_ARGS(clearContext.GetAddressOf())),
                  "Overlay D3D11.1 context");
            D3D11_FEATURE_DATA_D3D11_OPTIONS options{};
            check(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options)),
                  "Overlay ClearView feature");
            if (!options.ClearView)
                throw std::runtime_error("GPU does not support bounded overlay ClearView");
        }
        if (!separate())
            return;
        check(DCompositionCreateDevice(dx, IID_PPV_ARGS(composition.GetAddressOf())),
              "DCompositionCreateDevice");
        check(composition->CreateTargetForHwnd(hwnd, TRUE, &target), "CreateTargetForHwnd");
        check(composition->CreateVisual(&videoVisual), "Create video visual");
        check(videoVisual->SetContent(chain), "Set video visual swap chain");
        receipt["videoVisualUsesSwapChain"] = true;
        check(target->SetRoot(videoVisual.Get()), "Set video visual root");
        if (shown()) {
            const LONG patchWidth = rect.right - rect.left;
            const LONG patchHeight = rect.bottom - rect.top;
            check(composition->CreateSurface(patchWidth, patchHeight, DXGI_FORMAT_B8G8R8A8_UNORM,
                                             DXGI_ALPHA_MODE_PREMULTIPLIED, &patchSurface),
                  "Create distinct overlay surface");
            paintSurface(device, patchWidth, patchHeight);
            receipt["staticContentType"] = "IDCompositionSurface";
            receipt["drawCalls"] = receipt["staticSurfaceDraws"] = 1;
            check(composition->CreateVisual(&patchVisual), "Create overlay visual");
            check(patchVisual->SetContent(patchSurface.Get()), "Set overlay surface content");
            check(patchVisual->SetOffsetX(static_cast<float>(rect.left)), "Set overlay X");
            check(patchVisual->SetOffsetY(static_cast<float>(rect.top)), "Set overlay Y");
            check(videoVisual->AddVisual(patchVisual.Get(), TRUE, nullptr), "Attach overlay above video");
            receipt["visualAttached"] = true;
            receipt["visualOrder"] = "child above video root content";
        }
        check(composition->Commit(), "Commit overlay scene");
        receipt["sceneCommits"] = 1;
    }
    void draw(ID3D11Device *device, ID3D11Texture2D *back, probe::Json &presentation, unsigned frame) {
        if (mode != OverlayMode::InFrameShown)
            return;
        Ptr<ID3D11RenderTargetView> rtv;
        check(device->CreateRenderTargetView(back, nullptr, &rtv), "Video buffer overlay RTV");
        Ptr<ID3D11Resource> resource;
        rtv->GetResource(&resource);
        if (resource.Get() != static_cast<ID3D11Resource *>(back))
            throw std::runtime_error("Overlay RTV does not reference the video swap chain buffer");
        auto &receipt = presentation["overlay"];
        receipt["backBufferIdentityChecks"] = frame + 1;
        clearContext->ClearView(rtv.Get(), color, &rect, 1);
        receipt["drawCalls"] = receipt["backBufferDraws"] = frame + 1;
    }
    void sampleMediaStats(IDXGISwapChain1 *chain, probe::Json &presentation, unsigned frame) {
        if (!enabled())
            return;
        auto &stats = presentation["overlay"]["mediaStatistics"];
        if (frame == 0) {
            const HRESULT hr = chain->QueryInterface(IID_PPV_ARGS(media.GetAddressOf()));
            stats = {{"interfaceHresult", "0x" + probe::hex32(static_cast<UINT>(hr))},
                     {"resultCounts", probe::Json::object()},
                     {"compositionModeSamples", probe::Json::object()}};
        }
        if (!media)
            return;
        DXGI_FRAME_STATISTICS_MEDIA result{};
        const HRESULT hr = media->GetFrameStatisticsMedia(&result);
        auto &counts = stats["resultCounts"];
        const auto code = "0x" + probe::hex32(static_cast<UINT>(hr));
        counts[code] = counts.value(code, 0u) + 1;
        if (hr != S_OK)
            return;
        // Consecutive queries may describe the same prior present. Count samples only.
        const char *modeName;
        switch (result.CompositionMode) {
        case DXGI_FRAME_PRESENTATION_MODE_COMPOSED:
            modeName = "composed";
            break;
        case DXGI_FRAME_PRESENTATION_MODE_OVERLAY:
            modeName = "overlay";
            break;
        case DXGI_FRAME_PRESENTATION_MODE_NONE:
            modeName = "none";
            break;
        case DXGI_FRAME_PRESENTATION_MODE_COMPOSITION_FAILURE:
            modeName = "composition-failure";
            break;
        default:
            modeName = "unknown";
            break;
        }
        auto &modes = stats["compositionModeSamples"];
        modes[modeName] = modes.value(modeName, 0u) + 1;
        stats["lastPresentCount"] = result.PresentCount;
    }
};
