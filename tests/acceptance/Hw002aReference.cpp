// Independent SDK observer. Build separately from the product and redirect stdout privately.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <objbase.h>
#include <charconv>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
template<typename T> class Ref {
public:
    T* ptr = nullptr;
    Ref() = default;
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    ~Ref() { if (ptr) ptr->Release(); }
};

std::string hr_text(HRESULT hr) {
    char value[11]{};
    std::snprintf(value, sizeof value, "0x%08lx", static_cast<unsigned long>(hr));
    return value;
}
std::string luid_text(LUID id) {
    char value[18]{};
    std::snprintf(value, sizeof value, "%08lx:%08lx", static_cast<unsigned long>(id.HighPart), id.LowPart);
    return value;
}
std::string guid_text(const GUID& id) {
    wchar_t value[39]{};
    if (StringFromGUID2(id, value, 39) != 39) throw std::runtime_error("Format GUID");
    std::string result;
    for (auto c : value) if (c) result.push_back(static_cast<char>(c));
    return result;
}
void require(HRESULT hr, const char* call) {
    if (FAILED(hr)) throw std::runtime_error(std::string(call) + " " + hr_text(hr));
}
UINT dimension(std::string_view text) {
    UINT value{};
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !value || value > 16384)
        throw std::runtime_error("Expected integer dimension 1..16384");
    return value;
}
template<typename... Args> void row(const char* type, const Args&... args) {
    std::cout << type;
    ((std::cout << '\t' << args), ...);
    std::cout << '\n';
}

void observe_formats(ID3D11VideoDevice* video, UINT profile, const GUID& guid, UINT width, UINT height) {
    constexpr DXGI_FORMAT formats[] = {DXGI_FORMAT_NV12, DXGI_FORMAT_P010, DXGI_FORMAT_YUY2,
                                        DXGI_FORMAT_Y210, DXGI_FORMAT_Y216, DXGI_FORMAT_P016,
                                        DXGI_FORMAT_420_OPAQUE, DXGI_FORMAT_AYUV, DXGI_FORMAT_Y410, DXGI_FORMAT_Y416};
    for (auto format : formats) {
        BOOL supported = FALSE;
        const auto hr = video->CheckVideoDecoderFormat(&guid, format, &supported);
        row("format", profile, static_cast<unsigned>(format), hr_text(hr), FAILED(hr) ? "-" : (supported ? "1" : "0"));
        if (FAILED(hr) || !supported) continue;
        const D3D11_VIDEO_DECODER_DESC desc{guid, width, height, format};
        UINT count = 0;
        const auto read = video->GetVideoDecoderConfigCount(&desc, &count);
        row("count", profile, static_cast<unsigned>(format), hr_text(read), FAILED(read) ? "-" : std::to_string(count));
        if (FAILED(read)) continue;
        if (count > 4096) throw std::runtime_error("Configuration count exceeds observer limit");
        for (UINT i = 0; i < count; ++i) {
            D3D11_VIDEO_DECODER_CONFIG config{};
            const auto cfg = video->GetVideoDecoderConfig(&desc, i, &config);
            if (FAILED(cfg)) { row("config", profile, static_cast<unsigned>(format), i, hr_text(cfg)); continue; }
            row("config", profile, static_cast<unsigned>(format), i, hr_text(cfg), config.ConfigBitstreamRaw,
                config.ConfigMinRenderTargetBuffCount, config.ConfigDecoderSpecific,
                guid_text(config.guidConfigBitstreamEncryption), guid_text(config.guidConfigMBcontrolEncryption),
                guid_text(config.guidConfigResidDiffEncryption));
        }
    }
}

void observe_device(IDXGIFactory6* factory, LUID selected, UINT width, UINT height) {
    Ref<IDXGIAdapter1> adapter;
    require(factory->EnumAdapterByLuid(selected, IID_PPV_ARGS(&adapter.ptr)), "EnumAdapterByLuid");
    Ref<ID3D11Device> device;
    require(D3D11CreateDevice(adapter.ptr, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
                              nullptr, 0, D3D11_SDK_VERSION, &device.ptr, nullptr, nullptr), "D3D11CreateDevice");
    Ref<IDXGIDevice> dxgi;
    Ref<IDXGIAdapter> actual;
    DXGI_ADAPTER_DESC identity{};
    require(device.ptr->QueryInterface(IID_PPV_ARGS(&dxgi.ptr)), "Query IDXGIDevice");
    require(dxgi.ptr->GetAdapter(&actual.ptr), "GetAdapter");
    require(actual.ptr->GetDesc(&identity), "GetDesc");
    Ref<ID3D11VideoDevice> video;
    require(device.ptr->QueryInterface(IID_PPV_ARGS(&video.ptr)), "Query ID3D11VideoDevice");
    const auto profiles = video.ptr->GetVideoDecoderProfileCount();
    row("device", luid_text(identity.AdapterLuid), profiles, width, height);
    if (profiles > 1024) throw std::runtime_error("Profile count exceeds observer limit");
    for (UINT p = 0; p < profiles; ++p) {
        GUID guid{};
        const auto hr = video.ptr->GetVideoDecoderProfile(p, &guid);
        row("profile", p, hr_text(hr), SUCCEEDED(hr) ? guid_text(guid) : "-");
        if (SUCCEEDED(hr)) observe_formats(video.ptr, p, guid, width, height);
    }
}
}

int main(int argc, char** argv) {
    try {
        if (argc != 4) throw std::runtime_error("Usage: Hw002aReference width height adapterLuid");
        const UINT width = dimension(argv[1]), height = dimension(argv[2]);
        const std::string selected = argv[3];
        Ref<IDXGIFactory6> factory;
        require(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory.ptr)), "CreateDXGIFactory2");
        LUID selectedId{};
        bool found = false;
        for (UINT a = 0; ; ++a) {
            if (a == 256) throw std::runtime_error("Adapter count exceeds observer limit");
            Ref<IDXGIAdapter4> adapter;
            const auto hr = factory.ptr->EnumAdapterByGpuPreference(a, DXGI_GPU_PREFERENCE_UNSPECIFIED,
                                                                   IID_PPV_ARGS(&adapter.ptr));
            if (hr == DXGI_ERROR_NOT_FOUND) break;
            require(hr, "EnumAdapterByGpuPreference");
            DXGI_ADAPTER_DESC3 desc{};
            require(adapter.ptr->GetDesc3(&desc), "GetDesc3");
            const auto id = luid_text(desc.AdapterLuid);
            const bool software = (desc.Flags & DXGI_ADAPTER_FLAG3_SOFTWARE) != 0;
            row("adapter", id, desc.VendorId, desc.DeviceId, software ? 1 : 0);
            if (id == selected && !software) { selectedId = desc.AdapterLuid; found = true; }
            for (UINT o = 0; ; ++o) {
                if (o == 256) throw std::runtime_error("Output count exceeds observer limit");
                Ref<IDXGIOutput> output;
                const auto enumerated = adapter.ptr->EnumOutputs(o, &output.ptr);
                if (enumerated == DXGI_ERROR_NOT_FOUND) break;
                if (FAILED(enumerated)) { row("output-error", id, o, hr_text(enumerated)); break; }
                DXGI_OUTPUT_DESC route{};
                const auto read = output.ptr->GetDesc(&route);
                if (FAILED(read)) { row("description-error", id, o, hr_text(read)); continue; }
                row("output", id, o, route.AttachedToDesktop ? 1 : 0, route.DesktopCoordinates.left,
                    route.DesktopCoordinates.top, route.DesktopCoordinates.right, route.DesktopCoordinates.bottom);
            }
        }
        if (!found) throw std::runtime_error("Requested hardware adapter unavailable");
        observe_device(factory.ptr, selectedId, width, height);
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
