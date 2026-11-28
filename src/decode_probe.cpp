#include "graphics_debug.hpp"
#include "probe_report.hpp"
#include <algorithm>
#include <cctype>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <iostream>
#include <stdexcept>
#include <windows.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
using probe::Json;

namespace {
std::string utf8(const wchar_t *value) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 0)
        throw std::runtime_error("UTF-8 conversion failed");
    std::string result(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value, -1, result.data(), n, nullptr, nullptr);
    result.pop_back();
    return result;
}
std::string guid_text(const GUID &guid) {
    wchar_t text[40]{};
    if (!StringFromGUID2(guid, text, 40))
        throw std::runtime_error("GUID formatting failed");
    return utf8(text);
}
std::string luid_text(LUID id) {
    return probe::hex32(static_cast<UINT>(id.HighPart)) + ":" + probe::hex32(id.LowPart);
}
std::string hr_text(HRESULT hr) { return "0x" + probe::hex32(static_cast<UINT>(hr)); }
void checked(HRESULT hr, const char *api) {
    if (FAILED(hr))
        throw std::runtime_error(std::string(api) + " " + hr_text(hr));
}

Json outputs(IDXGIAdapter1 *adapter, bool &complete) {
    Json rows = Json::array();
    for (UINT i = 0; i < 256; ++i) {
        ComPtr<IDXGIOutput> output;
        HRESULT hr = adapter->EnumOutputs(i, &output);
        if (hr == DXGI_ERROR_NOT_FOUND)
            return rows;
        if (FAILED(hr)) {
            rows.push_back({{"index", i}, {"enumHresult", hr_text(hr)}});
            complete = false;
            return rows;
        }
        DXGI_OUTPUT_DESC desc{};
        hr = output->GetDesc(&desc);
        Json row = {{"index", i}, {"descriptionHresult", hr_text(hr)}};
        if (SUCCEEDED(hr)) {
            row["name"] = utf8(desc.DeviceName);
            row["attached"] = desc.AttachedToDesktop != FALSE;
            row["desktopRect"] = {desc.DesktopCoordinates.left, desc.DesktopCoordinates.top,
                                  desc.DesktopCoordinates.right, desc.DesktopCoordinates.bottom};
        } else
            complete = false;
        rows.push_back(std::move(row));
    }
    throw std::runtime_error("Output enumeration exceeded bound");
}

struct Format {
    DXGI_FORMAT value;
    const char *name;
};
constexpr Format formats[] = {{DXGI_FORMAT_NV12, "NV12"},
                              {DXGI_FORMAT_P010, "P010"},
                              {DXGI_FORMAT_YUY2, "YUY2"},
                              {DXGI_FORMAT_Y210, "Y210"},
                              {DXGI_FORMAT_Y216, "Y216"},
                              {DXGI_FORMAT_P016, "P016"},
                              {DXGI_FORMAT_420_OPAQUE, "420_OPAQUE"},
                              {DXGI_FORMAT_AYUV, "AYUV"},
                              {DXGI_FORMAT_Y410, "Y410"},
                              {DXGI_FORMAT_Y416, "Y416"}};

void consume_rows(unsigned &remaining, unsigned count) {
    if (count > remaining)
        throw std::runtime_error("Capability report exceeded 32768 total observations");
    remaining -= count;
}
Json configurations(ID3D11VideoDevice *video, const D3D11_VIDEO_DECODER_DESC &desc, bool &complete,
                    unsigned &remaining) {
    UINT count = 0;
    const HRESULT hr = video->GetVideoDecoderConfigCount(&desc, &count);
    Json result = {{"countHresult", hr_text(hr)}, {"count", nullptr}, {"entries", Json::array()}};
    if (FAILED(hr)) {
        complete = false;
        return result;
    }
    result["count"] = count;
    if (count > 4096)
        throw std::runtime_error("Configuration count exceeded bound");
    consume_rows(remaining, count);
    for (UINT i = 0; i < count; ++i) {
        D3D11_VIDEO_DECODER_CONFIG cfg{};
        const HRESULT read = video->GetVideoDecoderConfig(&desc, i, &cfg);
        Json entry = {{"index", i}, {"hresult", hr_text(read)}};
        if (SUCCEEDED(read)) {
            entry["bitstreamRaw"] = cfg.ConfigBitstreamRaw;
            entry["minRenderTargets"] = cfg.ConfigMinRenderTargetBuffCount;
            entry["decoderSpecific"] = cfg.ConfigDecoderSpecific;
            entry["encryption"] = {guid_text(cfg.guidConfigBitstreamEncryption),
                                   guid_text(cfg.guidConfigMBcontrolEncryption),
                                   guid_text(cfg.guidConfigResidDiffEncryption)};
        } else
            complete = false;
        result["entries"].push_back(std::move(entry));
    }
    return result;
}

void query(IDXGIAdapter1 *adapter, const std::string &wanted, UINT w, UINT h,
           probe::graphics_debug::Session *diagnostics, bool &complete, Json &result) {
    ComPtr<ID3D11Device> device;
    const UINT flags = D3D11_CREATE_DEVICE_VIDEO_SUPPORT | (diagnostics ? D3D11_CREATE_DEVICE_DEBUG : 0);
    D3D_FEATURE_LEVEL level{};
    const HRESULT created = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, nullptr, 0,
                                              D3D11_SDK_VERSION, &device, &level, nullptr);
    if (diagnostics)
        diagnostics->created(created, flags, device.Get());
    checked(created, "D3D11CreateDevice");
    ComPtr<IDXGIDevice> dxgi;
    checked(device.As(&dxgi), "Query IDXGIDevice");
    ComPtr<IDXGIAdapter> actual;
    checked(dxgi->GetAdapter(&actual), "IDXGIDevice::GetAdapter");
    DXGI_ADAPTER_DESC actualDesc{};
    checked(actual->GetDesc(&actualDesc), "IDXGIAdapter::GetDesc");
    const auto used = luid_text(actualDesc.AdapterLuid);
    if (used != wanted)
        throw std::runtime_error("Created device adapter LUID mismatch");
    ComPtr<ID3D11VideoDevice> video;
    checked(device.As(&video), "Query ID3D11VideoDevice");
    const UINT count = video->GetVideoDecoderProfileCount();
    if (count > 1024)
        throw std::runtime_error("Profile count exceeded bound");
    unsigned remaining = 32768;
    consume_rows(remaining, count);
    result = {{"actualLuid", used},
              {"featureLevel", static_cast<UINT>(level)},
              {"profileCount", count},
              {"profiles", Json::array()}};
    for (UINT i = 0; i < count; ++i) {
        GUID guid{};
        const HRESULT hr = video->GetVideoDecoderProfile(i, &guid);
        Json profile = {
            {"index", i}, {"hresult", hr_text(hr)}, {"guid", nullptr}, {"formats", Json::array()}};
        if (SUCCEEDED(hr)) {
            profile["guid"] = guid_text(guid);
            for (const auto &fmt : formats) {
                consume_rows(remaining, 1);
                BOOL supported = FALSE;
                const HRESULT tested = video->CheckVideoDecoderFormat(&guid, fmt.value, &supported);
                Json row = probe::format_result(static_cast<std::int32_t>(tested), supported != FALSE);
                row["name"] = fmt.name;
                row["dxgiFormat"] = static_cast<UINT>(fmt.value);
                row["configurations"] = nullptr;
                if (FAILED(tested))
                    complete = false;
                else if (supported)
                    row["configurations"] =
                        configurations(video.Get(), {guid, w, h, fmt.value}, complete, remaining);
                profile["formats"].push_back(std::move(row));
            }
        } else
            complete = false;
        result["profiles"].push_back(std::move(profile));
    }
}
} // namespace

int main(int argc, char **argv) {
    const std::string command = argc > 1 ? argv[1] : "";
    if (command == "--help" && argc == 2) {
        std::cout
            << "decode_probe adapters\n"
               "decode_probe profiles --adapter hhhhhhhh:llllllll --width N --height N [--debug]\n"
               "Writes private JSON to stdout. Exit 0 complete, 2 error or incomplete, 3 software adapter.\n";
        return 0;
    }
    Json result = {{"schemaVersion", 1},
                   {"command", command},
                   {"adapters", Json::array()},
                   {"status", "FAIL"},
                   {"initStatus", "NOT_TESTED"},
                   {"decodeStatus", "NOT_TESTED"},
                   {"renderStatus", "NOT_TESTED"},
                   {"fidelityStatus", "NOT_TESTED"},
                   {"transferStatus", "NOT_TESTED"},
                   {"powerStatus", "NOT_TESTED"},
                   {"negotiatedSurface", nullptr}};
    int exitCode = 2;
    std::optional<probe::graphics_debug::Session> diagnostics;
    Json queryResult;
    try {
        if (command != "adapters" && command != "profiles")
            throw std::runtime_error("Expected adapters or profiles; see --help");
        std::string wanted;
        unsigned w = 0, h = 0;
        bool debug = false;
        for (int i = 2; i < argc; ++i) {
            const std::string key = argv[i];
            if (command != "profiles")
                throw std::runtime_error("adapters takes no options");
            if (key == "--debug" && !debug) {
                debug = true;
                continue;
            }
            if (++i >= argc)
                throw std::runtime_error("Missing option value");
            const std::string value = argv[i];
            if (key == "--adapter" && wanted.empty())
                wanted = value;
            else if (key == "--width" && !w)
                w = probe::dimension(value).value_or(0);
            else if (key == "--height" && !h)
                h = probe::dimension(value).value_or(0);
            else
                throw std::runtime_error("Unknown or duplicate option");
            if ((key == "--width" && !w) || (key == "--height" && !h))
                throw std::runtime_error("Dimension must be 1 through 16384");
        }
        if (command == "profiles") {
            if (!w || !h || wanted.size() != 17 || wanted[8] != ':' ||
                wanted.find_first_not_of("abcdefABCDEF0123456789:") != std::string::npos ||
                wanted.find(':') != wanted.rfind(':'))
                throw std::runtime_error("Expected LUID and both dimensions");
            std::transform(wanted.begin(), wanted.end(), wanted.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            result["requestedLuid"] = wanted;
            result["width"] = w;
            result["height"] = h;
            result["debugLayerRequested"] = debug;
            if (debug) {
                diagnostics.emplace();
                result["capabilityStatus"] = "NOT_TESTED";
                diagnostics->start();
            }
        }
        ComPtr<IDXGIFactory1> factory;
        if (diagnostics)
            checked(diagnostics->createFactory(factory.GetAddressOf()), "Create DXGI enumeration factory");
        else
            checked(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())), "CreateDXGIFactory1");
        bool complete = true, software = false;
        ComPtr<IDXGIAdapter1> selected;
        for (UINT i = 0;; ++i) {
            if (i == 256)
                throw std::runtime_error("Adapter count exceeded bound");
            ComPtr<IDXGIAdapter1> adapter;
            const HRESULT hr = factory->EnumAdapters1(i, &adapter);
            if (hr == DXGI_ERROR_NOT_FOUND)
                break;
            checked(hr, "EnumAdapters1");
            DXGI_ADAPTER_DESC1 desc{};
            const HRESULT read = adapter->GetDesc1(&desc);
            Json row = {{"index", i}, {"hresult", hr_text(read)}};
            if (SUCCEEDED(read)) {
                const auto luid = luid_text(desc.AdapterLuid);
                const bool sw = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
                row.update({{"luid", luid},
                            {"name", utf8(desc.Description)},
                            {"vendorId", desc.VendorId},
                            {"deviceId", desc.DeviceId},
                            {"software", sw},
                            {"outputs", outputs(adapter.Get(), complete)}});
                if (wanted == luid) {
                    selected = adapter;
                    software = sw;
                }
            } else
                complete = false;
            result["adapters"].push_back(std::move(row));
        }
        if (command == "profiles" && !selected)
            throw std::runtime_error("Requested adapter not enumerated");
        if (command == "profiles" && software) {
            result["status"] = "SKIPPED";
            result["reason"] = "Selected adapter is software";
            exitCode = 3;
        } else {
            if (command == "profiles") {
                query(selected.Get(), wanted, w, h, diagnostics ? &*diagnostics : nullptr, complete,
                      queryResult);
                result["query"] = std::move(queryResult);
                if (diagnostics)
                    result["capabilityStatus"] = complete ? "PASS" : "FAIL";
            }
            if (!complete)
                result["reason"] =
                    "At least one enumeration or query returned an error; see per-call HRESULTs";
            result["status"] = complete ? "PASS" : "FAIL";
            exitCode = complete ? 0 : 2;
        }
    } catch (const std::exception &e) {
        result["reason"] = e.what();
        if (diagnostics && !queryResult.is_null()) {
            result["query"] = std::move(queryResult);
            result["capabilityStatus"] = "FAIL";
        }
    }
    // All workload-owned graphics references have left scope. Drain the retained device queue before
    // releasing it, then collect the process queue and the external-reference report.
    if (diagnostics) {
        try {
            const auto status = diagnostics->finish();
            diagnostics->data["status"] = status;
            if (exitCode == 0 && status != "PASS") {
                result["status"] = status;
                result["reason"] = "The requested graphics diagnostics did not pass; see diagnostics";
                exitCode = 2;
            } else if (exitCode == 2 && status == "BLOCKED" &&
                       diagnostics->data["deviceCreation"]["status"] == "BLOCKED") {
                result["status"] = "BLOCKED";
            }
        } catch (const std::exception &e) {
            diagnostics->data["status"] = "FAIL";
            diagnostics->data["reason"] = e.what();
            if (exitCode != 3) {
                result["status"] = "FAIL";
                exitCode = 2;
            }
        }
        result["diagnostics"] = std::move(diagnostics->data);
    }
    std::cout << result.dump(2, ' ', false, Json::error_handler_t::replace) << '\n';
    return exitCode;
}
