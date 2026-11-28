#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "probe_report.hpp"
#include <array>
#include <chrono>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mpv/client.h>
#include <mpv/render.h>
#include <mpv/render_d3d11.h>
#include <psapi.h>
#include <stdexcept>
#include <windows.h>
#include <wrl/client.h>

namespace {
using Microsoft::WRL::ComPtr;
using probe::Json;
using Clock = std::chrono::steady_clock;

std::string utf8(std::wstring_view str) {
    std::string result(WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, str.data(),
                                           static_cast<int>(str.size()), nullptr, 0, nullptr, nullptr),
                       '\0');
    if (!str.empty() &&
        (result.empty() ||
         !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, str.data(), static_cast<int>(str.size()),
                              result.data(), static_cast<int>(result.size()), nullptr, nullptr)))
        throw std::runtime_error("UTF-8 conversion failed");
    return result;
}
void check(HRESULT hr, const char *name) {
    if (FAILED(hr))
        throw std::runtime_error(std::string(name) + " 0x" + probe::hex32(static_cast<unsigned>(hr)));
}
void mpcheck(int rc, const char *name) {
    if (rc < 0)
        throw std::runtime_error(std::string(name) + ": " + mpv_error_string(rc));
}
void recordLog(Json &r, const mpv_event &event) {
    auto *line = static_cast<const mpv_event_log_message *>(event.data);
    if (r["log"].size() < 1400)
        r["log"].push_back({line->prefix, line->text});
    else
        r["logTruncated"] = true;
}
std::string luid(LUID id) {
    return probe::hex32(static_cast<unsigned>(id.HighPart)) + ":" + probe::hex32(id.LowPart);
}
struct Handle {
    HANDLE value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ~Handle() {
        if (value)
            CloseHandle(value);
    }
};
void wake(void *arg) { SetEvent(static_cast<Handle *>(arg)->value); }
LRESULT CALLBACK messages(HWND window, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_CLOSE) {
        SetWindowLongPtrW(window, GWLP_USERDATA, 1);
        return 0;
    }
    return DefWindowProcW(window, msg, w, l);
}
struct Window {
    HWND hwnd{};
    Window() {
        WNDCLASSW wc{};
        wc.lpszClassName = L"LightweightEmbeddedMpvProbe";
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpfnWndProc = messages;
        if (!RegisterClassW(&wc))
            throw std::runtime_error("RegisterClassW");
        RECT rect{0, 0, 384, 64};
        const DWORD style = WS_CAPTION | WS_SYSMENU;
        if (!AdjustWindowRect(&rect, style, FALSE))
            throw std::runtime_error("AdjustWindowRect");
        hwnd = CreateWindowExW(0, wc.lpszClassName, L"Lightweight Player embedded D3D11 diagnostic",
                               style | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                               rect.bottom - rect.top, nullptr, nullptr, wc.hInstance, nullptr);
        if (!hwnd)
            throw std::runtime_error("CreateWindowExW");
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        RECT client{};
        if (!IsWindowVisible(hwnd) || IsIconic(hwnd) || !GetClientRect(hwnd, &client) ||
            client.right != 384 || client.bottom != 64)
            throw std::runtime_error("Diagnostic client is not visible at the fixture size");
    }
    ~Window() {
        if (hwnd)
            DestroyWindow(hwnd);
    }
};
struct Output {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> immediate;
    ComPtr<IDXGISwapChain1> chain;
    ComPtr<ID3D11Texture2D> staging;
    Output(HWND window, const std::string &requested, Json &r) {
        ComPtr<IDXGIFactory2> factory;
        check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");
        ComPtr<IDXGIAdapter1> adapter;
        DXGI_ADAPTER_DESC1 desc{};
        for (UINT i = 0;; ++i) {
            HRESULT hr = factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf());
            if (hr == DXGI_ERROR_NOT_FOUND)
                throw std::runtime_error("Requested adapter absent");
            check(hr, "EnumAdapters1");
            check(adapter->GetDesc1(&desc), "GetDesc1");
            if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && luid(desc.AdapterLuid) == requested)
                break;
        }
        D3D_FEATURE_LEVEL level{};
        check(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT, nullptr,
                                0, D3D11_SDK_VERSION, &device, &level, &immediate),
              "D3D11CreateDevice");
        ComPtr<IDXGIDevice> dxgi;
        check(device.As(&dxgi), "IDXGIDevice");
        ComPtr<IDXGIAdapter> actual;
        check(dxgi->GetAdapter(&actual), "GetAdapter");
        DXGI_ADAPTER_DESC ad{};
        check(actual->GetDesc(&ad), "GetDesc");
        if (luid(ad.AdapterLuid) != requested)
            throw std::runtime_error("Device LUID mismatch");
        r["adapterLuid"] = requested;
        r["adapterName"] = utf8(ad.Description);
        r["vendorId"] = ad.VendorId;
        r["deviceId"] = ad.DeviceId;
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = 384;
        sd.Height = 64;
        sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        check(factory->CreateSwapChainForHwnd(device.Get(), window, &sd, nullptr, nullptr, &chain),
              "CreateSwapChainForHwnd");
        HWND bound{};
        check(chain->GetHwnd(&bound), "GetHwnd");
        if (bound != window)
            throw std::runtime_error("Swap-chain HWND mismatch");
        r["hwnd"] = reinterpret_cast<uintptr_t>(window);
        r["swapChainHwnd"] = reinterpret_cast<uintptr_t>(bound);
        r["hostTargetSameDevice"] = false;
    }
    ComPtr<ID3D11Texture2D> target(Json &r) {
        ComPtr<ID3D11Texture2D> texture;
        check(chain->GetBuffer(0, IID_PPV_ARGS(&texture)), "GetBuffer");
        ComPtr<ID3D11Device> actual;
        texture->GetDevice(&actual);
        ComPtr<IUnknown> a, b;
        check(actual.As(&a), "target device identity");
        check(device.As(&b), "host device identity");
        if (a.Get() != b.Get())
            throw std::runtime_error("Target device mismatch");
        D3D11_TEXTURE2D_DESC d{};
        texture->GetDesc(&d);
        if (d.Width != 384 || d.Height != 64 || d.Format != DXGI_FORMAT_B8G8R8A8_UNORM ||
            !(d.BindFlags & D3D11_BIND_RENDER_TARGET))
            throw std::runtime_error("Unexpected target");
        r["hostTargetSameDevice"] = true;
        r["target"] = {{"format", "B8G8R8A8_UNORM"}, {"width", d.Width}, {"height", d.Height}, {"buffer", 0}};
        return texture;
    }
    Json sample(ID3D11Texture2D *tex) {
        if (!staging) {
            D3D11_TEXTURE2D_DESC d{};
            tex->GetDesc(&d);
            d.Usage = D3D11_USAGE_STAGING;
            d.BindFlags = 0;
            d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            d.MiscFlags = 0;
            check(device->CreateTexture2D(&d, nullptr, &staging), "Create staging");
        }
        immediate->CopyResource(staging.Get(), tex);
        D3D11_MAPPED_SUBRESOURCE m{};
        check(immediate->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m), "Map validation");
        std::array<std::array<int, 5>, 26> samples{};
        for (int i = 0; i < 26; ++i) {
            int x = i < 24 ? i * 16 + 8 : 160, y = i < 24 ? 8 : 32 + i - 24;
            const auto *px = static_cast<const unsigned char *>(m.pData) + m.RowPitch * y + 4 * x;
            samples[i] = {x, y, px[2], px[1], px[0]};
        }
        immediate->Unmap(staging.Get(), 0);
        return samples;
    }
};
Json modules() {
    std::array<HMODULE, 512> mods{};
    DWORD bytes{};
    if (!EnumProcessModules(GetCurrentProcess(), mods.data(), sizeof(mods), &bytes) || bytes > sizeof(mods))
        throw std::runtime_error("Module inventory unavailable");
    Json paths = Json::array();
    for (size_t i = 0; i < bytes / sizeof(HMODULE); ++i) {
        std::array<wchar_t, 32768> buf{};
        DWORD n = GetModuleFileNameW(mods[i], buf.data(), static_cast<DWORD>(buf.size()));
        if (!n || n >= buf.size())
            throw std::runtime_error("Module path unavailable");
        paths.push_back(utf8({buf.data(), n}));
    }
    return paths;
}
Json value(mpv_event_property *prop) {
    if (!prop || !prop->data)
        return nullptr;
    if (prop->format == MPV_FORMAT_STRING)
        return *static_cast<char **>(prop->data);
    if (prop->format == MPV_FORMAT_DOUBLE)
        return *static_cast<double *>(prop->data);
    if (prop->format == MPV_FORMAT_INT64)
        return *static_cast<int64_t *>(prop->data);
    return nullptr;
}
void run(const std::string &source, const std::string &requested, const std::string &mode,
         const std::string &intent, const std::string &interop, const std::string &cacheMode,
         const std::string &cacheDirectory, Json &r) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto origin = Clock::now();
    auto us = [&] {
        return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - origin).count();
    };
    Window window;
    Output output(window.hwnd, requested, r);
    Handle signal;
    if (!signal.value)
        throw std::runtime_error("CreateEvent");
    std::unique_ptr<mpv_handle, decltype(&mpv_terminate_destroy)> client(mpv_create(), mpv_terminate_destroy);
    if (!client)
        throw std::runtime_error("mpv_create");
    auto *c = client.get();
    auto option = [&](const char *key, const char *v) {
        const int rc = mpv_set_option_string(c, key, v);
        r["optionResults"][key] = rc;
        mpcheck(rc, key);
        r["options"][key] = v;
    };
    for (const char *key :
         {"config", "load-scripts", "ytdl", "osc", "load-auto-profiles", "load-console", "load-stats-overlay",
          "load-select", "load-positioning", "audio", "sub", "autoload-files", "access-references",
          "save-position-on-quit", "framedrop", "terminal", "audio-display"})
        option(key, "no");
    option("gpu-shader-cache", cacheMode == "on" ? "yes" : "no");
    if (!cacheMode.empty()) {
        option("gpu-shader-cache-dir", cacheDirectory.c_str());
        r["cacheExperiment"] = {{"mode", cacheMode}, {"directory", cacheDirectory}};
    }
    option("vo", "libmpv");
    if (!interop.empty())
        option("gpu-hwdec-interop", interop.c_str());
    option("hwdec", mode.c_str());
    if (mode != "no")
        option("hwdec-software-fallback", "no");
    option("keep-open", "no");
    option("demuxer", "lavf");
    option("demuxer-lavf-o", "protocol_whitelist=none");
    if (intent == "pixels")
        option("pause", "yes");
    mpcheck(mpv_initialize(c), "mpv_initialize");
    r["apiVersion"] = mpv_client_api_version();
    mpcheck(mpv_request_log_messages(c, "v"), "request log");
    mpv_set_wakeup_callback(c, wake, &signal);
    const char *api = MPV_RENDER_API_TYPE_D3D11;
    mpv_d3d11_init_params init{output.device.Get()};
    mpv_render_param args[] = {{MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(api)},
                               {MPV_RENDER_PARAM_D3D11_INIT_PARAMS, &init},
                               {}};
    mpv_render_context *raw = nullptr;
    int createRc = mpv_render_context_create(&raw, c, args);
    r["renderContextRc"] = createRc;
    mpcheck(createRc, "D3D11 render context");
    std::unique_ptr<mpv_render_context, decltype(&mpv_render_context_free)> render(raw,
                                                                                   mpv_render_context_free);
    mpv_render_context_set_update_callback(raw, wake, &signal);
    uint64_t id = 1;
    for (const char *name :
         {"hwdec-current", "hwdec-interop", "video-dec-params/pixelformat", "video-params/pixelformat",
          "video-params/hw-pixelformat", "video-out-params/pixelformat", "current-vo", "video-codec",
          "vo-configured", "pause", "video-params/colormatrix", "video-params/colorlevels"})
        mpcheck(mpv_observe_property(c, id++, name, MPV_FORMAT_STRING), name);
    mpcheck(mpv_observe_property(c, id++, "time-pos", MPV_FORMAT_DOUBLE), "time-pos");
    for (const char *name : {"decoder-frame-drop-count", "frame-drop-count"})
        mpcheck(mpv_observe_property(c, id++, name, MPV_FORMAT_INT64), name);
    const char *load[] = {"loadfile", source.c_str(), "replace", nullptr};
    mpcheck(mpv_command_async(c, 100, load), "loadfile");
    size_t pending = 0;
    bool done = false, closePosted = false, loaded = false;
    while (!done && us() < 15000000) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (GetWindowLongPtrW(window.hwnd, GWLP_USERDATA)) {
            r["endReason"] = "window-close";
            break;
        }
        for (;;) {
            auto *e = mpv_wait_event(c, 0);
            if (e->event_id == MPV_EVENT_NONE)
                break;
            if (e->event_id == MPV_EVENT_PROPERTY_CHANGE) {
                auto *p = static_cast<mpv_event_property *>(e->data);
                r["events"].push_back({{"us", us()}, {"name", p->name}, {"value", value(p)}});
            } else if (e->event_id == MPV_EVENT_LOG_MESSAGE) {
                recordLog(r, *e);
            } else if (e->event_id == MPV_EVENT_GET_PROPERTY_REPLY && pending &&
                       e->reply_userdata == 1000 + pending) {
                auto &rec = r["presented"][pending - 1];
                rec["frozenPlaybackTime"] =
                    e->error < 0 ? Json(nullptr) : value(static_cast<mpv_event_property *>(e->data));
                rec["ptsReplyRc"] = e->error;
                rec["ptsReplyUs"] = us();
                pending = 0;
                const char *step[] = {"frame-step", nullptr};
                mpcheck(mpv_command_async(c, 101, step), "frame-step");
            } else if (e->event_id == MPV_EVENT_FILE_LOADED) {
                loaded = true;
                r["fileLoaded"] = true;
            } else if (e->event_id == MPV_EVENT_COMMAND_REPLY && e->error < 0)
                throw std::runtime_error(mpv_error_string(e->error));
            else if (e->event_id == MPV_EVENT_END_FILE) {
                auto *end = static_cast<mpv_event_end_file *>(e->data);
                r["endReason"] = end->reason == MPV_END_FILE_REASON_EOF ? "eof" : "error";
                r["endReasonCode"] = end->reason;
                r["endError"] = end->error;
                done = true;
            } else if (e->event_id == MPV_EVENT_QUEUE_OVERFLOW)
                throw std::runtime_error("Client event queue overflow");
        }
        if (mpv_render_context_update(raw) & MPV_RENDER_UPDATE_FRAME) {
            mpv_render_frame_info frame{};
            mpcheck(mpv_render_context_get_info(raw, {MPV_RENDER_PARAM_NEXT_FRAME_INFO, &frame}),
                    "next frame info");
            auto texture = output.target(r);
            mpv_d3d11_fbo fbo{texture.Get()};
            int block = 0;
            mpv_render_param params[] = {
                {MPV_RENDER_PARAM_D3D11_FBO, &fbo}, {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block}, {}};
            Json row = {{"beginUs", us()},
                        {"flags", frame.flags},
                        {"targetTime", frame.target_time},
                        {"presentCount", r["presented"].size() + 1},
                        {"frozenPlaybackTime", nullptr}};
            const int rc = mpv_render_context_render(raw, params);
            row["renderReturnUs"] = us();
            row["renderRc"] = rc;
            mpcheck(rc, "render frame");
            if (intent == "pixels") {
                row["rgbSamples"] = output.sample(texture.Get());
                r["hostReadbacks"] = r["hostReadbacks"].get<unsigned>() + 1;
            }
            const HRESULT hr = output.chain->Present(1, 0);
            row["presentUs"] = us();
            row["presentHr"] = static_cast<int32_t>(hr);
            r["presented"].push_back(std::move(row));
            if (hr != S_OK)
                throw std::runtime_error("Present did not submit a visible frame: 0x" +
                                         probe::hex32(static_cast<unsigned>(hr)));
            mpv_render_context_report_swap(raw);
            const auto n = r["presented"].size();
            if (n == 3) {
                r["activeModules"] = modules();
                r["activeModulesAtPresent"] = n;
            }
            if (n > 192)
                throw std::runtime_error("Presentation bound exceeded");
            if (intent == "pixels" && loaded && !pending && (frame.flags & MPV_RENDER_FRAME_INFO_PRESENT) &&
                !(frame.flags & MPV_RENDER_FRAME_INFO_REDRAW)) {
                pending = n;
                // No audio. Read the paused playback position before issuing the next frame-step.
                mpcheck(mpv_get_property_async(c, 1000 + pending, "time-pos", MPV_FORMAT_DOUBLE),
                        "paused playback time");
            }
            if (intent == "close" && n >= 5 && loaded && !closePosted) {
                closePosted = PostMessageW(window.hwnd, WM_CLOSE, 0, 0) != FALSE;
                r["closePosted"] = closePosted;
            }
        }
        if (r["events"].size() > 2500)
            throw std::runtime_error("Property event bound exceeded");
        if (!done)
            MsgWaitForMultipleObjects(1, &signal.value, FALSE, 10, QS_ALLINPUT);
    }
    r["loadedModules"] = modules();
    if (r["endReason"].is_null())
        r["endReason"] = "timeout";
    mpv_render_context_set_update_callback(raw, nullptr, nullptr);
    mpv_set_wakeup_callback(c, nullptr, nullptr);
    r["teardownStartUs"] = us();
    render.reset();
    // The renderer can retire its final GPU query while its context is being freed.
    const auto previousLogs = r["log"].size();
    for (size_t i = 0;; ++i) {
        auto *event = mpv_wait_event(c, 0);
        if (event->event_id == MPV_EVENT_NONE)
            break;
        if (i >= 4096 || event->event_id == MPV_EVENT_QUEUE_OVERFLOW)
            throw std::runtime_error("Client teardown event bound exceeded");
        if (event->event_id == MPV_EVENT_LOG_MESSAGE)
            recordLog(r, *event);
    }
    r["logsDuringTeardown"] = r["log"].size() - previousLogs;
    client.reset();
    if (!DestroyWindow(window.hwnd))
        throw std::runtime_error("DestroyWindow");
    r["windowReleased"] = !IsWindow(window.hwnd);
    window.hwnd = nullptr;
    r["teardownEndUs"] = us();
}
} // namespace
int wmain(int argc, wchar_t **argv) {
    const bool cacheExperiment = argc >= 9 && std::wstring_view(argv[argc - 3]) == L"--shader-cache";
    const int baseArgs = argc - (cacheExperiment ? 3 : 0);
    if (baseArgs != 6 && baseArgs != 7) {
        std::cerr << "Expected generated MP4, adapter LUID, decode mode, steady|pixels|close, output JSON, "
                     "optional interop driver and optional --shader-cache off|on directory\n";
        return 2;
    }
    Json r = {{"status", "FAIL"},    {"endReason", nullptr},    {"endError", nullptr},
              {"hostReadbacks", 0},  {"events", Json::array()}, {"presented", Json::array()},
              {"log", Json::array()}};
    try {
        const std::string mode = utf8(argv[3]), intent = utf8(argv[4]);
        if (mode != "no" && mode != "d3d11va" && mode != "d3d11va-copy" && mode != "qsv" &&
            mode != "qsv-copy")
            throw std::runtime_error("Invalid decode mode");
        if (intent != "steady" && intent != "pixels" && intent != "close")
            throw std::runtime_error("Invalid intent");
        r["mode"] = mode;
        r["intent"] = intent;
        r["source"] = utf8(argv[1]);
        r["expectedAdapterLuid"] = utf8(argv[2]);
        const std::string interop = baseArgs == 7 ? utf8(argv[6]) : "";
        if (!interop.empty() && interop != "d3d11va" && interop != "qsv-d3d11-m0")
            throw std::runtime_error("Unknown diagnostic interop driver");
        std::string cacheMode, cacheDirectory;
        if (cacheExperiment) {
            cacheMode = utf8(argv[argc - 2]);
            const std::filesystem::path directory(argv[argc - 1]);
            if ((cacheMode != "on" && cacheMode != "off") || !directory.is_absolute() ||
                !std::filesystem::is_directory(directory))
                throw std::runtime_error("Invalid shader cache experiment");
            cacheDirectory = utf8(directory.wstring());
        }
        run(utf8(argv[1]), utf8(argv[2]), mode, intent, interop, cacheMode, cacheDirectory, r);
        bool activeMode = false, conflict = false, activeVo = false;
        for (const auto &e : r["events"]) {
            if (e["name"] == "hwdec-current" && !e["value"].is_null()) {
                activeMode |= e["value"] == mode;
                conflict |= e["value"] != mode;
            }
            activeVo |= e["name"] == "current-vo" && e["value"] == "libmpv";
        }
        const bool ended = intent == "close" ? r["endReason"] == "window-close" : r["endReason"] == "eof";
        if (ended && activeMode && !conflict && activeVo && r["presented"].size() >= 2)
            r["status"] = "PASS";
    } catch (const std::exception &e) {
        r["error"] = e.what();
    }
    std::ofstream stream{std::filesystem::path(argv[5]), std::ios::binary};
    stream << r.dump(2);
    stream.close();
    if (!stream)
        return 4;
    return r["status"] == "PASS" ? 0 : 3;
}
