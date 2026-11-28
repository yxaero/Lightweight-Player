// Independent Windows SDK observer. Accepts a DXGI adapter LUID and emits private TSV.
#include <cstdio>
#include <dxgi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <string_view>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace {
bool findPhysical(std::string_view name, LUID &luid) {
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        return false;
    for (UINT n = 0; n < 128; ++n) {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(n, &adapter)))
            return false;
        DXGI_ADAPTER_DESC1 info{};
        if (FAILED(adapter->GetDesc1(&info)))
            return false;
        char id[18]{};
        std::snprintf(id, sizeof(id), "%08lx:%08lx", static_cast<unsigned long>(info.AdapterLuid.HighPart),
                      info.AdapterLuid.LowPart);
        if (!(info.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && name.size() == 17 &&
            _strnicmp(name.data(), id, 17) == 0) {
            luid = info.AdapterLuid;
            std::printf("adapter\t%s\n", id);
            return true;
        }
    }
    return false;
}

using Enumerate = HRESULT(STDAPICALLTYPE *)(GUID, UINT32, const MFT_REGISTER_TYPE_INFO *,
                                            const MFT_REGISTER_TYPE_INFO *, IMFAttributes *, IMFActivate ***,
                                            UINT32 *);
bool observe(Enumerate query, IMFAttributes *attributes, const char *codec, GUID subtype) {
    MFT_REGISTER_TYPE_INFO input{MFMediaType_Video, subtype};
    UINT32 count{};
    IMFActivate **entries{};
    const auto hr = query(MFT_CATEGORY_VIDEO_DECODER, MFT_ENUM_FLAG_HARDWARE, &input, nullptr, attributes,
                          &entries, &count);
    std::printf("enumeration\t%s\t0x%08lx\t", codec, static_cast<unsigned long>(hr));
    if (FAILED(hr))
        std::puts("-");
    else
        std::printf("%u\n", count);
    bool ok = hr == S_OK && (!count || entries) && count <= 512;
    for (UINT32 n = 0; entries && n < count; ++n) {
        if (!entries[n]) {
            ok = false;
            continue;
        }
        if (count <= 512 && SUCCEEDED(hr)) {
            PROPVARIANT value{};
            wchar_t id[39]{};
            const auto read = entries[n]->GetItem(MFT_TRANSFORM_CLSID_Attribute, &value);
            if (FAILED(read) || value.vt != VT_CLSID || !value.puuid ||
                StringFromGUID2(*value.puuid, id, 39) != 39)
                ok = false;
            else
                std::printf("candidate\t%s\t%ls\n", codec, id);
            PropVariantClear(&value);
        }
        entries[n]->Release();
    }
    CoTaskMemFree(entries);
    return ok;
}

bool run(const char *name) {
    LUID id{};
    if (!findPhysical(name, id))
        return false;
    GUID attribute{};
    // Official SDK mfapi.h, microsoft/win32metadata tag v71.0.45-preview.
    if (FAILED(CLSIDFromString(L"{1D39518C-E220-4DA8-A07F-BA172552D6B1}", &attribute)))
        return false;
    ComPtr<IMFAttributes> filter;
    if (FAILED(MFCreateAttributes(&filter, 1)))
        return false;
    PROPVARIANT value{};
    value.vt = VT_VECTOR | VT_UI1;
    value.caub = {sizeof(id), reinterpret_cast<BYTE *>(&id)};
    if (FAILED(filter->SetItem(attribute, value)))
        return false;
    const auto module = GetModuleHandleW(L"mfplat.dll");
    const auto query = module ? reinterpret_cast<Enumerate>(GetProcAddress(module, "MFTEnum2")) : nullptr;
    if (!query)
        return false;
    const bool avc = observe(query, filter.Get(), "h264", MFVideoFormat_H264);
    const bool hevc = observe(query, filter.Get(), "hevc", MFVideoFormat_HEVC);
    return avc && hevc;
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 2 || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
        return 2;
    bool ok = false;
    if (SUCCEEDED(MFStartup(MF_VERSION))) {
        ok = run(argv[1]);
        MFShutdown();
    }
    CoUninitialize();
    return ok ? 0 : 2;
}
