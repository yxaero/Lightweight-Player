// Independent Media Foundation registration observer. Redirect stdout to a private file.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <cstdio>
#include <string>

static std::string guid_ascii(const GUID& value) {
    wchar_t characters[39]{};
    if (StringFromGUID2(value, characters, 39) != 39) return {};
    std::string out;
    for (auto c : characters) if (c) out += static_cast<char>(c);
    return out;
}

static bool observe(const char* codec, REFGUID subtype) {
    MFT_REGISTER_TYPE_INFO input{MFMediaType_Video, subtype};
    IMFActivate** items = nullptr;
    UINT32 size = 0;
    const auto hr = MFTEnumEx(MFT_CATEGORY_VIDEO_DECODER, MFT_ENUM_FLAG_HARDWARE,
                              &input, nullptr, &items, &size);
    std::printf("enumeration\t%s\t0x%08lx\t", codec, static_cast<unsigned long>(hr));
    if (FAILED(hr)) { std::puts("-"); return false; }
    std::printf("%u\n", size);
    bool valid = size <= 512 && (size == 0 || items);
    for (UINT32 i = 0; items && i < size; ++i) {
        if (!items[i]) { valid = false; continue; }
        if (size <= 512) {
            PROPVARIANT identity{};
            const auto read = items[i]->GetItem(MFT_TRANSFORM_CLSID_Attribute, &identity);
            const auto id = SUCCEEDED(read) && identity.vt == VT_CLSID && identity.puuid
                          ? guid_ascii(*identity.puuid) : std::string{};
            if (id.empty()) valid = false;
            std::printf("candidate\t%s\t%s\n", codec, id.empty() ? "-" : id.c_str());
            PropVariantClear(&identity);
        }
        items[i]->Release();
    }
    CoTaskMemFree(items);
    return valid;
}

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    if (FAILED(MFStartup(MF_VERSION))) { CoUninitialize(); return 2; }
    const bool avc = observe("h264", MFVideoFormat_H264);
    const bool hevc = observe("hevc", MFVideoFormat_HEVC);
    MFShutdown();
    CoUninitialize();
    return avc && hevc ? 0 : 1;
}
