#pragma once
#include "probe_report.hpp"
#include "sdr_overlay.hpp"
#include <windows.h>

#include <chrono>
#include <d3d11_1.h>
#include <dxgi1_5.h>
#include <thread>
#include <wrl/client.h>

// Diagnostic for progressive, limited-range BT.709 SDR. No audio or player controls.
class SdrPresenter {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    struct Window {
        HWND handle{};
        ~Window() {
            if (handle && IsWindow(handle))
                DestroyWindow(handle);
        }
    } window;
    struct DeadlineTimer {
        HANDLE handle{};
        ~DeadlineTimer() {
            if (handle)
                CloseHandle(handle);
        }
    } timer;
    Ptr<ID3D11Device> device;
    Ptr<ID3D11DeviceContext> immediate;
    Ptr<ID3D11VideoDevice> video;
    Ptr<ID3D11VideoContext1> context;
    Ptr<ID3D11VideoProcessorEnumerator> enumerator;
    Ptr<ID3D11VideoProcessor> processor;
    Ptr<IDXGISwapChain1> chain;
    StaticSdrOverlay overlay;
    Ptr<ID3D11Texture2D> staging;
    UINT width{}, height{};
    const bool allowTearing;
    HMONITOR presentationMonitor{};
    std::chrono::steady_clock::time_point start{};
    std::int64_t firstPts{};
    std::optional<std::int64_t> lastPresentedPts;
    static void check(HRESULT hr, const char *api) {
        if (FAILED(hr))
            throw std::runtime_error(std::string(api) + " 0x" + probe::hex32(static_cast<UINT>(hr)));
    }
    static LRESULT CALLBACK messages(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
        if (message == WM_CLOSE) {
            DestroyWindow(hwnd);
            return 0;
        }
        return DefWindowProcW(hwnd, message, w, l);
    }
    void pumpWindow() const {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!IsWindow(window.handle) || !IsWindowVisible(window.handle) || IsIconic(window.handle))
            throw std::runtime_error("Presentation window closed or minimized");
    }
    void waitForSubmission(std::chrono::steady_clock::time_point deadline) const {
        using TimerTicks = std::chrono::duration<LONGLONG, std::ratio<1, 10000000>>;
        for (;;) {
            pumpWindow();
            const auto remaining = deadline - std::chrono::steady_clock::now();
            if (remaining <= std::chrono::steady_clock::duration::zero())
                return;
            LARGE_INTEGER due{};
            due.QuadPart = -std::chrono::ceil<TimerTicks>(remaining).count();
            if (!SetWaitableTimer(timer.handle, &due, 0, nullptr, nullptr, FALSE))
                throw std::runtime_error("Could not arm the presentation timer");
            // PTS span is bounded to 90 s. Let input and window close interrupt the one-shot wait.
            const auto timeout = std::chrono::ceil<std::chrono::milliseconds>(remaining).count() + 500;
            const auto result = MsgWaitForMultipleObjectsEx(1, &timer.handle, static_cast<DWORD>(timeout),
                                                            QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (result != WAIT_OBJECT_0 && result != WAIT_OBJECT_0 + 1)
                throw std::runtime_error("Presentation timer wait failed or timed out");
        }
    }
    void setup(ID3D11Texture2D *input, const RECT &crop, const DXGI_RATIONAL &rate,
               const std::string &selected, probe::Json &r) {
        input->GetDevice(&device);
        device->GetImmediateContext(&immediate);
        check(device.As(&video), "ID3D11VideoDevice");
        check(immediate.As(&context), "ID3D11VideoContext1");
        Ptr<IDXGIDevice> dx;
        check(device.As(&dx), "IDXGIDevice");
        Ptr<IDXGIAdapter> adapter;
        check(dx->GetAdapter(&adapter), "GetAdapter");
        Ptr<IDXGIFactory2> factory;
        check(adapter->GetParent(IID_PPV_ARGS(factory.GetAddressOf())), "IDXGIFactory2");
        auto &presentation = r["presentation"];
        presentation = {{"policy", allowTearing ? "allow-tearing" : "synchronized"},
                        {"tearingFeatureSupported", nullptr},
                        {"activePanelVrr", nullptr},
                        {"displayedFrames", nullptr},
                        {"acceptedPresents", 0},
                        {"occludedPresents", 0}};
        if (allowTearing && overlay.enabled())
            throw std::runtime_error("Static overlay comparison requires synchronized presentation");
        if (allowTearing) {
            Ptr<IDXGIFactory5> factory5;
            const HRESULT query = factory.As(&factory5);
            BOOL supported = FALSE;
            const HRESULT hr = SUCCEEDED(query)
                                   ? factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                                                                   &supported, sizeof(supported))
                                   : query;
            presentation["tearingQueryHresult"] = "0x" + probe::hex32(static_cast<UINT>(hr));
            if (FAILED(hr)) {
                r["renderStatus"] = "BLOCKED";
                check(hr, "DXGI windowed tearing capability query");
            }
            presentation["tearingFeatureSupported"] = supported != FALSE;
            if (!supported) {
                r["renderStatus"] = "SKIPPED";
                throw std::runtime_error("DXGI reports windowed tearing is unsupported");
            }
            timer.handle = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                                  TIMER_MODIFY_STATE | SYNCHRONIZE);
            if (!timer.handle) {
                const DWORD error = GetLastError();
                r["renderStatus"] = "BLOCKED";
                throw std::runtime_error("High-resolution presentation timer unavailable, Win32 " +
                                         std::to_string(error));
            }
        }
        UINT srcWidth = crop.right - crop.left, srcHeight = crop.bottom - crop.top;
        width = std::min<UINT>(srcWidth, 960);
        height = std::max<UINT>(1, static_cast<UINT>(std::uint64_t(width) * srcHeight / srcWidth));
        if (height > 720) {
            height = 720;
            width = std::max<UINT>(1, static_cast<UINT>(std::uint64_t(height) * srcWidth / srcHeight));
        }
        SetProcessDPIAware();
        WNDCLASSW wc{};
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpfnWndProc = messages;
        wc.lpszClassName = L"Phase0SdrVideoProbe";
        if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            throw std::runtime_error("Window registration failed");
        RECT rect{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
        constexpr DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
        const DWORD exStyle = overlay.separate() ? WS_EX_NOREDIRECTIONBITMAP : 0;
        if (!AdjustWindowRectEx(&rect, style, FALSE, exStyle))
            throw std::runtime_error("Window sizing failed");
        window.handle = CreateWindowExW(exStyle, wc.lpszClassName, L"Phase 0 SDR video diagnostic", style,
                                        CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                                        rect.bottom - rect.top, nullptr, nullptr, wc.hInstance, nullptr);
        if (!window.handle)
            throw std::runtime_error("CreateWindowExW failed");
        presentation["windowHwnd"] = reinterpret_cast<std::uintptr_t>(window.handle);
        DXGI_SWAP_CHAIN_DESC1 swap{};
        swap.Width = width;
        swap.Height = height;
        swap.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        swap.SampleDesc.Count = 1;
        swap.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        swap.BufferCount = 2;
        swap.SwapEffect =
            overlay.separate() ? DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL : DXGI_SWAP_EFFECT_FLIP_DISCARD;
        swap.Scaling = DXGI_SCALING_STRETCH;
        swap.AlphaMode = overlay.separate() ? DXGI_ALPHA_MODE_IGNORE : DXGI_ALPHA_MODE_UNSPECIFIED;
        swap.Flags = allowTearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
        if (overlay.separate())
            check(factory->CreateSwapChainForComposition(device.Get(), &swap, nullptr, &chain),
                  "CreateSwapChainForComposition");
        else
            check(
                factory->CreateSwapChainForHwnd(device.Get(), window.handle, &swap, nullptr, nullptr, &chain),
                "CreateSwapChainForHwnd");
        if (allowTearing)
            check(factory->MakeWindowAssociation(window.handle, DXGI_MWA_NO_ALT_ENTER),
                  "MakeWindowAssociation");
        DXGI_SWAP_CHAIN_DESC1 negotiated{};
        check(chain->GetDesc1(&negotiated), "GetDesc1");
        BOOL fullscreen{};
        if (!overlay.separate())
            check(chain->GetFullscreenState(&fullscreen, nullptr), "GetFullscreenState");
        if (negotiated.SwapEffect != swap.SwapEffect || negotiated.BufferCount != swap.BufferCount ||
            negotiated.Format != swap.Format || negotiated.Width != width || negotiated.Height != height ||
            (overlay.separate() &&
             (negotiated.Scaling != swap.Scaling || negotiated.AlphaMode != swap.AlphaMode)) ||
            (allowTearing && (fullscreen || !(negotiated.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING))))
            throw std::runtime_error("Unexpected negotiated swap chain for presentation");
        Ptr<IDXGISwapChain3> sc;
        check(chain.As(&sc), "IDXGISwapChain3");
        UINT flags{};
        check(sc->CheckColorSpaceSupport(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, &flags),
              "CheckColorSpaceSupport");
        if (!(flags & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT))
            throw std::runtime_error("SDR RGB swap-chain colorspace unavailable");
        check(sc->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709), "SetColorSpace1");
        Ptr<IDXGIOutput> output;
        if (overlay.separate()) {
            // Composition swap chains do not expose GetContainingOutput. Match the HWND monitor
            // against physical outputs on the adapter that owns the actual decoder device.
            const auto monitor = MonitorFromWindow(window.handle, MONITOR_DEFAULTTONULL);
            if (!monitor)
                throw std::runtime_error("No monitor contains the overlay test window");
            for (UINT i = 0;; ++i) {
                Ptr<IDXGIOutput> candidate;
                const auto hr = adapter->EnumOutputs(i, &candidate);
                if (hr == DXGI_ERROR_NOT_FOUND)
                    break;
                check(hr, "Enumerate composition display outputs");
                DXGI_OUTPUT_DESC desc{};
                check(candidate->GetDesc(&desc), "Composition output description");
                if (desc.AttachedToDesktop && desc.Monitor == monitor) {
                    output = std::move(candidate);
                    break;
                }
            }
            if (!output)
                throw std::runtime_error("Composition window is not on an output of the decode adapter");
        } else {
            check(chain->GetContainingOutput(&output), "GetContainingOutput");
        }
        DXGI_OUTPUT_DESC outputDesc{};
        check(output->GetDesc(&outputDesc), "GetDesc(output)");
        presentationMonitor = outputDesc.Monitor;
        const std::wstring_view displayName(outputDesc.DeviceName);
        presentation["outputDevice"] = std::string(displayName.begin(), displayName.end());
        DEVMODEW current{};
        current.dmSize = sizeof(current);
        if (EnumDisplaySettingsW(outputDesc.DeviceName, ENUM_CURRENT_SETTINGS, &current))
            presentation["displayMode"] = {{"width", current.dmPelsWidth},
                                           {"height", current.dmPelsHeight},
                                           {"nominalHz", current.dmDisplayFrequency}};
        Ptr<IDXGIAdapter> routed;
        check(output->GetParent(IID_PPV_ARGS(routed.GetAddressOf())), "Output adapter");
        DXGI_ADAPTER_DESC ad{};
        check(routed->GetDesc(&ad), "Output adapter description");
        const auto outputLuid = probe::hex32(static_cast<UINT>(ad.AdapterLuid.HighPart)) + ":" +
                                probe::hex32(ad.AdapterLuid.LowPart);
        if (outputLuid != selected)
            throw std::runtime_error("Display and decode adapter LUID differ");
        D3D11_VIDEO_PROCESSOR_CONTENT_DESC content{};
        content.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
        D3D11_TEXTURE2D_DESC tex{};
        input->GetDesc(&tex);
        content.InputWidth = tex.Width;
        content.InputHeight = tex.Height;
        content.OutputWidth = width;
        content.OutputHeight = height;
        content.InputFrameRate = rate;
        content.OutputFrameRate = rate;
        content.Usage = D3D11_VIDEO_USAGE_PLAYBACK_NORMAL;
        check(video->CreateVideoProcessorEnumerator(&content, &enumerator), "CreateVideoProcessorEnumerator");
        UINT inFlags{}, outFlags{};
        check(enumerator->CheckVideoProcessorFormat(tex.Format, &inFlags), "Input format check");
        check(enumerator->CheckVideoProcessorFormat(swap.Format, &outFlags), "Output format check");
        if (!(inFlags & D3D11_VIDEO_PROCESSOR_FORMAT_SUPPORT_INPUT) ||
            !(outFlags & D3D11_VIDEO_PROCESSOR_FORMAT_SUPPORT_OUTPUT))
            throw std::runtime_error("Processor format tuple unavailable");
        check(video->CreateVideoProcessor(enumerator.Get(), 0, &processor), "CreateVideoProcessor");
        context->VideoProcessorSetStreamColorSpace1(processor.Get(), 0,
                                                    DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709);
        context->VideoProcessorSetOutputColorSpace1(processor.Get(), DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
        context->VideoProcessorSetStreamFrameFormat(processor.Get(), 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
        context->VideoProcessorSetStreamAutoProcessingMode(processor.Get(), 0, FALSE);
        RECT dest{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
        context->VideoProcessorSetStreamSourceRect(processor.Get(), 0, TRUE, &crop);
        context->VideoProcessorSetStreamDestRect(processor.Get(), 0, TRUE, &dest);
        context->VideoProcessorSetOutputTargetRect(processor.Get(), TRUE, &dest);
        overlay.initialize(device.Get(), immediate.Get(), dx.Get(), chain.Get(), window.handle, width, height,
                           presentation);
        ShowWindow(window.handle, SW_SHOWNORMAL);
        UpdateWindow(window.handle);
        presentation.update(probe::Json{
            {"outputLuid", outputLuid},
            {"swapEffect",
             negotiated.SwapEffect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL ? "FLIP_SEQUENTIAL" : "FLIP_DISCARD"},
            {"swapChainType", overlay.separate() ? "composition" : "hwnd"},
            {"outputAttribution",
             overlay.separate() ? "HWND monitor on decode adapter" : "swap chain containing output"},
            {"swapScaling", static_cast<UINT>(negotiated.Scaling)},
            {"windowExStyle", exStyle},
            {"buffers", negotiated.BufferCount},
            {"swapChainFlags", negotiated.Flags},
            {"windowed", fullscreen == FALSE},
            {"syncInterval", allowTearing ? 0 : 1},
            {"presentFlags", allowTearing ? DXGI_PRESENT_ALLOW_TEARING : 0},
            {"pacingMethod", allowTearing ? "per-window one-shot timer before Present"
                                          : "message wait before video processing"},
            {"decoderSubresource", 0},
            {"destinationRect", {0, 0, width, height}},
            {"processorInputFormat", static_cast<UINT>(tex.Format)},
            {"outputFormat", "B8G8R8A8_UNORM"},
            {"inputColor", "YCBCR_STUDIO_G22_LEFT_P709"},
            {"outputColor", "RGB_FULL_G22_NONE_P709"},
            {"sourceRect", {crop.left, crop.top, crop.right, crop.bottom}},
            {"size", {width, height}},
            {"blits", 0},
            {"acceptedPresents", 0},
            {"validationCopies", 0},
            {"validationMaps", 0},
            {"applicationUploads", 0},
            {"ordinaryReadbacks", 0},
            {"ordinaryResourceCopies", 0},
            {"scanoutMode", nullptr}});
        LARGE_INTEGER frequency{};
        if (!QueryPerformanceFrequency(&frequency))
            throw std::runtime_error("Presentation clock unavailable");
        presentation["qpcFrequency"] = frequency.QuadPart;
    }

  public:
    explicit SdrPresenter(bool requestTearing, OverlayMode mode = OverlayMode::Off)
        : overlay(mode), allowTearing(requestTearing) {}
    SdrPresenter(const SdrPresenter &) = delete;
    SdrPresenter &operator=(const SdrPresenter &) = delete;
    void show(ID3D11Texture2D *input, const RECT &crop, const DXGI_RATIONAL &rate,
              const std::string &selected, unsigned frame, std::int64_t pts, bool capture,
              probe::Json &report) {
        D3D11_TEXTURE2D_DESC desc{};
        input->GetDesc(&desc);
        if (desc.ArraySize != 1 || desc.MipLevels != 1)
            throw std::runtime_error("An unambiguous single decoder subresource is required");
        if (!chain) {
            setup(input, crop, rate, selected, report);
            start = std::chrono::steady_clock::now();
            firstPts = pts;
        }
        Ptr<ID3D11Device> owner;
        input->GetDevice(&owner);
        if (owner.Get() != device.Get())
            throw std::runtime_error("Decoded resource changed D3D11 device");
        pumpWindow();
        if (pts < firstPts || firstPts < -90000ll * 86400 || firstPts > 90000ll * 86400 ||
            pts > firstPts + 90000 * 90)
            throw std::runtime_error("Missing or out-of-bounds presentation clock");
        if (allowTearing && lastPresentedPts && pts <= *lastPresentedPts)
            throw std::runtime_error("VRR presentation requires increasing source timestamps");
        const auto deadline = start + std::chrono::microseconds((pts - firstPts) * 1000000 / 90000);
        while (!allowTearing && std::chrono::steady_clock::now() < deadline) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 4, QS_ALLINPUT);
            pumpWindow();
        }
        Ptr<ID3D11Texture2D> back;
        check(chain->GetBuffer(0, IID_PPV_ARGS(back.GetAddressOf())), "GetBuffer");
        D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC id{};
        id.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
        Ptr<ID3D11VideoProcessorInputView> iv;
        check(video->CreateVideoProcessorInputView(input, enumerator.Get(), &id, &iv),
              "Decoder texture input view");
        D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC od{};
        od.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
        Ptr<ID3D11VideoProcessorOutputView> ov;
        check(video->CreateVideoProcessorOutputView(back.Get(), enumerator.Get(), &od, &ov),
              "Swap chain output view");
        Ptr<ID3D11Resource> sourceView, targetView;
        iv->GetResource(&sourceView);
        ov->GetResource(&targetView);
        if (sourceView.Get() != static_cast<ID3D11Resource *>(input) ||
            targetView.Get() != static_cast<ID3D11Resource *>(back.Get()))
            throw std::runtime_error("Processor view does not reference the selected texture");
        auto &r = report["presentation"];
        r["viewIdentityChecks"] = frame + 1;
        D3D11_VIDEO_PROCESSOR_STREAM stream{};
        stream.Enable = TRUE;
        stream.pInputSurface = iv.Get();
        const auto blit = context->VideoProcessorBlt(processor.Get(), ov.Get(), frame, 1, &stream);
        r["lastBlitHresult"] = "0x" + probe::hex32(static_cast<UINT>(blit));
        check(blit, "VideoProcessorBlt");
        r["blits"] = frame + 1;
        ov.Reset();
        overlay.draw(device.Get(), back.Get(), r, frame);
        if (capture) {
            if (width != 384 || height != 64 || frame >= 16)
                throw std::runtime_error("RGB validation requires the 16-frame unscaled control");
            if (!staging) {
                D3D11_TEXTURE2D_DESC d{};
                back->GetDesc(&d);
                d.BindFlags = 0;
                d.MiscFlags = 0;
                d.Usage = D3D11_USAGE_STAGING;
                d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                check(device->CreateTexture2D(&d, nullptr, &staging), "Create validation texture");
            }
            immediate->CopyResource(staging.Get(), back.Get());
            r["validationCopies"] = frame + 1;
            D3D11_MAPPED_SUBRESOURCE mapped{};
            check(immediate->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map processed output");
            r["validationMaps"] = frame + 1;
            struct Unmap {
                ID3D11DeviceContext *ctx;
                ID3D11Resource *res;
                ~Unmap() { ctx->Unmap(res, 0); }
            } unmap{immediate.Get(), staging.Get()};
            r["captureRowPitch"] = mapped.RowPitch;
            probe::Json points = probe::Json::array();
            auto sample = [&](unsigned x, unsigned y) {
                const auto *px =
                    static_cast<const unsigned char *>(mapped.pData) + y * mapped.RowPitch + 4 * x;
                points.push_back({x, y, px[2], px[1], px[0]});
            };
            for (unsigned bit = 0; bit < 24; ++bit)
                sample(bit * 16 + 8, 8);
            sample(160, 32);
            sample(160, 33);
            r["rgbSamples"].push_back(std::move(points));
            if (overlay.enabled()) {
                points = probe::Json::array();
                sample(208, 24);
                sample(240, 32);
                sample(272, 40);
                sample(176, 24);
                sample(304, 32);
                sample(240, 56);
                r["overlay"]["rgbSamples"].push_back(std::move(points));
            }
        }
        if (overlay.enabled()) {
            RECT client{};
            if (!GetClientRect(window.handle, &client) || client.right != static_cast<LONG>(width) ||
                client.bottom != static_cast<LONG>(height) ||
                MonitorFromWindow(window.handle, MONITOR_DEFAULTTONULL) != presentationMonitor)
                throw std::runtime_error("Overlay test window geometry or output changed");
        }
        if (allowTearing) {
            waitForSubmission(deadline);
            if (MonitorFromWindow(window.handle, MONITOR_DEFAULTTONULL) != presentationMonitor)
                throw std::runtime_error("VRR test window moved off the measured output");
        }
        const auto submit = std::chrono::steady_clock::now();
        LARGE_INTEGER qpc{};
        if (!QueryPerformanceCounter(&qpc))
            throw std::runtime_error("Presentation timestamp unavailable");
        const auto hr = chain->Present(allowTearing ? 0 : 1, allowTearing ? DXGI_PRESENT_ALLOW_TEARING : 0);
        r["lastPresentHresult"] = "0x" + probe::hex32(static_cast<UINT>(hr));
        if (hr == DXGI_STATUS_OCCLUDED)
            r["occludedPresents"] = 1;
        if (hr != S_OK)
            throw std::runtime_error("Present returned 0x" + probe::hex32(static_cast<UINT>(hr)));
        r["acceptedPresents"] = frame + 1;
        if (!capture)
            overlay.sampleMediaStats(chain.Get(), r, frame);
        lastPresentedPts = pts;
        // Call times and media timestamps are distinct from physical scanout times.
        r["submitElapsedUs"].push_back(
            std::chrono::duration_cast<std::chrono::microseconds>(submit - start).count());
        r["submitQpcTicks"].push_back(qpc.QuadPart);
        r["elapsedMs"] =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start)
                .count();
    }
};
