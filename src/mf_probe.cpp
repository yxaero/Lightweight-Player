#include "probe_report.hpp"
#include <dxgi1_4.h>
#include <iostream>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <stdexcept>
#include <windows.h>
#include <wrl/client.h>

using probe::Json;
namespace {
using Microsoft::WRL::ComPtr;
// The pinned mingw-w64 headers omit the Windows 10 MFTEnum2 API. Declaration and attribute from
// microsoft/win32metadata v71.0.45-preview, generation/WinSDK/RecompiledIdlHeaders/um/mfapi.h.
using EnumForAdapter = HRESULT(WINAPI *)(GUID, UINT32, const MFT_REGISTER_TYPE_INFO *,
                                         const MFT_REGISTER_TYPE_INFO *, IMFAttributes *, IMFActivate ***,
                                         UINT32 *);
constexpr GUID adapterAttribute{0x1d39518c, 0xe220, 0x4da8, {0xa0, 0x7f, 0xba, 0x17, 0x25, 0x52, 0xd6, 0xb1}};

void require(HRESULT hr, const char *stage) {
    if (FAILED(hr))
        throw std::runtime_error(std::string(stage) + ": 0x" + probe::hex32(static_cast<UINT>(hr)));
}
LUID resolveAdapter(std::string_view requested, Json &report) {
    auto half = [](std::string_view s) {
        UINT32 number{};
        const auto result = std::from_chars(s.data(), s.data() + s.size(), number, 16);
        if (result.ec != std::errc{} || result.ptr != s.data() + s.size())
            throw std::runtime_error("Invalid adapter LUID");
        return number;
    };
    if (requested.size() != 17 || requested[8] != ':')
        throw std::runtime_error("Expected adapter LUID hhhhhhhh:llllllll");
    const LUID id{half(requested.substr(9)), static_cast<LONG>(half(requested.substr(0, 8)))};
    ComPtr<IDXGIFactory4> factory;
    require(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "DXGI factory");
    ComPtr<IDXGIAdapter1> adapter;
    require(factory->EnumAdapterByLuid(id, IID_PPV_ARGS(&adapter)), "DXGI requested adapter");
    DXGI_ADAPTER_DESC1 desc{};
    require(adapter->GetDesc1(&desc), "DXGI adapter description");
    if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) || desc.AdapterLuid.HighPart != id.HighPart ||
        desc.AdapterLuid.LowPart != id.LowPart)
        throw std::runtime_error("Requested physical DXGI adapter unavailable");
    report["adapterLuid"] = probe::hex32(static_cast<UINT>(desc.AdapterLuid.HighPart)) + ":" +
                            probe::hex32(desc.AdapterLuid.LowPart);
    return desc.AdapterLuid;
}
std::string text(const wchar_t *s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 0)
        throw std::runtime_error("Invalid activation text");
    std::string result(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, -1, result.data(), n, nullptr, nullptr);
    result.pop_back();
    return result;
}
std::string guid(const GUID &value) {
    wchar_t s[40]{};
    if (!StringFromGUID2(value, s, 40))
        throw std::runtime_error("GUID conversion failed");
    return text(s);
}
Json spelling(IMFAttributes *attrs, REFGUID key) {
    UINT32 n = 0;
    if (FAILED(attrs->GetStringLength(key, &n)) || n > 4096)
        return nullptr;
    std::wstring value(n + 1, L'\0');
    if (FAILED(attrs->GetString(key, value.data(), n + 1, nullptr)))
        return nullptr;
    return text(value.c_str());
}
struct Candidates {
    IMFActivate **array = nullptr;
    UINT32 count = 0;
    ~Candidates() {
        if (array) {
            for (UINT32 i = 0; i < count; ++i)
                if (array[i])
                    array[i]->Release();
            CoTaskMemFree(array);
        }
    }
};
Json enumerate(REFGUID subtype, bool &complete, EnumForAdapter scoped = nullptr,
               IMFAttributes *filter = nullptr) {
    const MFT_REGISTER_TYPE_INFO input = {MFMediaType_Video, subtype};
    Candidates c;
    const auto hr = scoped ? scoped(MFT_CATEGORY_VIDEO_DECODER, MFT_ENUM_FLAG_HARDWARE, &input, nullptr,
                                    filter, &c.array, &c.count)
                           : MFTEnumEx(MFT_CATEGORY_VIDEO_DECODER, MFT_ENUM_FLAG_HARDWARE, &input, nullptr,
                                       &c.array, &c.count);
    Json r = {{"inputSubtype", guid(subtype)},
              {"flags", MFT_ENUM_FLAG_HARDWARE},
              {"outputFilter", nullptr},
              {"hresult", "0x" + probe::hex32(static_cast<unsigned>(hr))},
              {"count", nullptr},
              {"candidates", Json::array()}};
    if (FAILED(hr)) {
        complete = false;
        return r;
    }
    if (c.count > 512)
        throw std::runtime_error("Candidate count exceeded bound");
    if (c.count && !c.array)
        throw std::runtime_error("Missing candidate array");
    r["count"] = c.count;
    for (UINT32 i = 0; i < c.count; ++i) {
        if (!c.array[i])
            throw std::runtime_error("Missing activation object");
        GUID id{};
        const auto got = c.array[i]->GetGUID(MFT_TRANSFORM_CLSID_Attribute, &id);
        Json row = {{"index", i},
                    {"clsid", nullptr},
                    {"clsidHresult", "0x" + probe::hex32(static_cast<unsigned>(got))},
                    {"name", spelling(c.array[i], MFT_FRIENDLY_NAME_Attribute)},
                    {"registration", spelling(c.array[i], MFT_ENUM_HARDWARE_URL_Attribute)}};
        if (SUCCEEDED(got))
            row["clsid"] = guid(id);
        else
            complete = false;
        r["candidates"].push_back(std::move(row));
    }
    return r;
}
} // namespace
int main(int argc, char **argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "mf_probe discover [--select {canonical-uppercase-CLSID}]\n"
                     "mf_probe discover-adapter <hhhhhhhh:llllllll>\n";
        return 0;
    }
    Json r = {{"schemaVersion", 1},
              {"status", "FAIL"},
              {"decodeStatus", "NOT_TESTED"},
              {"renderStatus", "NOT_TESTED"},
              {"adapterLuid", nullptr}};
    try {
        const bool scoped = argc == 3 && std::string_view(argv[1]) == "discover-adapter";
        if (!scoped && ((argc != 2 && argc != 4) || std::string_view(argv[1]) != "discover" ||
                        (argc == 4 && std::string_view(argv[2]) != "--select")))
            throw std::runtime_error("See --help");
        const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(com))
            throw std::runtime_error("COM initialization failed");
        struct Uninit {
            ~Uninit() { CoUninitialize(); }
        } uninit;
        const auto started = MFStartup(MF_VERSION);
        if (FAILED(started))
            throw std::runtime_error("MFStartup: 0x" + probe::hex32(static_cast<UINT>(started)));
        struct Stop {
            ~Stop() { MFShutdown(); }
        } stop;
        bool complete = true;
        r["category"] = guid(MFT_CATEGORY_VIDEO_DECODER);
        EnumForAdapter query = nullptr;
        ComPtr<IMFAttributes> filter;
        if (scoped) {
            r["requestedLuid"] = argv[2];
            r["enumerationApi"] = "MFTEnum2";
            const auto id = resolveAdapter(argv[2], r);
            // MFStartup is imported from mfplat, which remains loaded for the duration of the process.
            const auto module = GetModuleHandleW(L"mfplat.dll");
            query = module ? reinterpret_cast<EnumForAdapter>(GetProcAddress(module, "MFTEnum2")) : nullptr;
            if (!query) {
                r["status"] = "BLOCKED";
                throw std::runtime_error("System mfplat.dll does not expose MFTEnum2");
            }
            require(MFCreateAttributes(&filter, 1), "MFCreateAttributes");
            require(filter->SetBlob(adapterAttribute, reinterpret_cast<const UINT8 *>(&id), sizeof(id)),
                    "SetBlob MFT_ENUM_ADAPTER_LUID");
            r["adapterFilter"] = {
                {"attribute", guid(adapterAttribute)}, {"type", "blob"}, {"bytes", sizeof(id)}};
        }
        r["h264"] = enumerate(MFVideoFormat_H264, complete, query, filter.Get());
        r["hevc"] = enumerate(MFVideoFormat_HEVC, complete, query, filter.Get());
        if (argc == 4) {
            bool found = false;
            for (auto key : {"h264", "hevc"})
                for (const auto &c : r[key]["candidates"])
                    if (c["clsid"] == argv[3])
                        found = true;
            if (!found)
                throw std::runtime_error("Requested hardware decoder CLSID not enumerated");
        }
        r["status"] = complete ? "PASS" : "FAIL";
        if (!complete)
            r["reason"] = "One or more enumeration or identity calls failed";
    } catch (const std::exception &e) {
        r["reason"] = e.what();
    }
    std::cout << r.dump(2) << '\n';
    return r["status"] == "PASS" ? 0 : 2;
}
