#include "mf_sample_pixels.hpp"
#include "probe_report.hpp"
#include <windows.h>

#include <algorithm>
#include <bcrypt.h>
#include <cstring>
#include <d3d9.h>
#include <evr.h>
#include <filesystem>
#include <iostream>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mftransform.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
using probe::Json;
namespace {
constexpr unsigned width = 384, height = 64, frameLimit = 16;
constexpr DWORD stream = 0;
struct ApiError {
    const char *stage;
    HRESULT hr;
};
void check(HRESULT hr, const char *stage) {
    if (FAILED(hr))
        throw ApiError{stage, hr};
}
std::string hex(HRESULT hr) { return "0x" + probe::hex32(static_cast<unsigned>(hr)); }
std::string guid(REFGUID id) {
    wchar_t s[40]{};
    if (!StringFromGUID2(id, s, 40))
        throw std::runtime_error("GUID conversion failed");
    return std::string(s, s + wcslen(s));
}
struct Format {
    const wchar_t *argument;
    const char *name;
    const GUID *id;
};
const Format formats[] = {{L"NV12", "NV12", &MFVideoFormat_NV12},
                          {L"P010", "P010", &MFVideoFormat_P010},
                          {L"Y210", "Y210", &MFVideoFormat_Y210},
                          {L"Y216", "Y216", &MFVideoFormat_Y216}};

Json readType(IMFMediaType *type) {
    GUID major{}, sub{};
    UINT32 w{}, h{};
    check(type->GetGUID(MF_MT_MAJOR_TYPE, &major), "Get major type");
    check(type->GetGUID(MF_MT_SUBTYPE, &sub), "Get subtype");
    check(MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &w, &h), "Get frame size");
    if (major != MFMediaType_Video)
        throw std::runtime_error("Selected stream is not video");
    Json result = {{"subtype", guid(sub)}, {"width", w}, {"height", h}};
    if (sub == MFVideoFormat_H264)
        result["codec"] = "h264";
    if (sub == MFVideoFormat_HEVC)
        result["codec"] = "hevc";
    for (const auto &f : formats)
        if (sub == *f.id)
            result["format"] = f.name;
    return result;
}
void inspectOutput(IMFSourceReader *reader, const Format &fmt, Json &r) {
    ComPtr<IMFMediaType> type;
    check(reader->GetCurrentMediaType(stream, &type), "GetCurrentMediaType");
    r["output"] = readType(type.Get());
    auto &out = r["output"];
    if (out.value("format", std::string()) != fmt.name || out["width"] != width || out["height"] != height)
        throw std::runtime_error("Unexpected negotiated output subtype or size");
    // The five fixed controls occupy the complete frame. Reject other apertures.
    for (auto *key : {&MF_MT_MINIMUM_DISPLAY_APERTURE, &MF_MT_GEOMETRIC_APERTURE, &MF_MT_PAN_SCAN_APERTURE}) {
        MFVideoArea area{};
        UINT32 bytes{};
        const auto hr = type->GetBlob(*key, reinterpret_cast<BYTE *>(&area), sizeof(area), &bytes);
        if (hr == MF_E_ATTRIBUTENOTFOUND)
            continue;
        check(hr, "Read output aperture");
        if (bytes != sizeof(area) || area.OffsetX.value || area.OffsetX.fract || area.OffsetY.value ||
            area.OffsetY.fract || area.Area.cx != static_cast<LONG>(width) ||
            area.Area.cy != static_cast<LONG>(height))
            throw std::runtime_error("Unknown output aperture for generated control");
    }
    out["crop"] = {0, 0, width, height};
    UINT32 stride{};
    out["defaultStride"] = SUCCEEDED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride))
                               ? Json(static_cast<LONG>(stride))
                               : Json(nullptr);
}
void inspectChain(IMFSourceReader *reader, Json &r) {
    r["transforms"] = Json::array();
    r["chainComplete"] = false;
    r["identityComplete"] = false;
    ComPtr<IMFSourceReaderEx> ex;
    const auto exHr = reader->QueryInterface(IID_PPV_ARGS(&ex));
    r["chainInterfaceHresult"] = hex(exHr);
    if (FAILED(exHr))
        return;
    bool identities = true, decoder = false;
    for (DWORD i = 0; i < 16; ++i) {
        GUID category{}, clsid{};
        ComPtr<IMFTransform> t;
        auto hr = ex->GetTransformForStream(stream, i, &category, &t);
        r["chainHresult"] = hex(hr);
        if (hr == MF_E_INVALIDINDEX) {
            r["chainComplete"] = true;
            r["identityComplete"] = identities && decoder;
            return;
        }
        if (FAILED(hr) || !t)
            return;
        decoder |= category == MFT_CATEGORY_VIDEO_DECODER;
        Json row = {{"index", i}, {"category", guid(category)}, {"clsid", nullptr}};
        // Report the module containing the observed COM interface table. A proxy module may
        // own the table, so its name cannot supply a missing transform class identifier.
        const void *vtable{};
        std::memcpy(&vtable, static_cast<const void *>(t.Get()), sizeof(vtable));
        HMODULE owner{};
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               static_cast<const wchar_t *>(vtable), &owner)) {
            std::wstring path(32768, L'\0');
            const auto n = GetModuleFileNameW(owner, path.data(), static_cast<DWORD>(path.size()));
            if (n && n < path.size()) {
                path.resize(n);
                const auto utf8 = std::filesystem::path(path).u8string();
                row["interfaceTableModule"] = std::string(utf8.begin(), utf8.end());
            }
        }
        ComPtr<IMFAttributes> attrs;
        hr = t->GetAttributes(&attrs);
        row["attributesHresult"] = hex(hr);
        if (SUCCEEDED(hr) && attrs) {
            hr = attrs->GetGUID(MFT_TRANSFORM_CLSID_Attribute, &clsid);
            row["clsidAttributeHresult"] = hex(hr);
        }
        if (SUCCEEDED(hr) && clsid != GUID_NULL)
            row["identitySource"] = "MFT_TRANSFORM_CLSID_Attribute";
        else {
            ComPtr<IPersist> persist;
            hr = t.As(&persist);
            if (SUCCEEDED(hr))
                hr = persist->GetClassID(&clsid);
            row["persistClassIdHresult"] = hex(hr);
            if (SUCCEEDED(hr) && clsid != GUID_NULL)
                row["identitySource"] = "IPersist::GetClassID";
        }
        if (row.contains("identitySource"))
            row["clsid"] = guid(clsid);
        else
            identities = false;
        r["transforms"].push_back(std::move(row));
    }
}
void validateSample(IMFSample *sample, LONGLONG pts, const Format &fmt, Json &r) {
    DWORD buffers{};
    check(sample->GetBufferCount(&buffers), "GetBufferCount");
    if (buffers != 1)
        throw std::runtime_error("Expected exactly one video buffer");
    auto &frames = r["frames"];
    frames.push_back({{"pts100ns", pts}, {"sha256", nullptr}, {"bufferType", "unknown"}});
    auto &frame = frames.back();
    DWORD sampleFlags{};
    check(sample->GetSampleFlags(&sampleFlags), "GetSampleFlags");
    frame["sampleFlags"] = sampleFlags;
    LONGLONG duration{};
    if (SUCCEEDED(sample->GetSampleDuration(&duration)))
        frame["duration100ns"] = duration;
    LONGLONG sampleTime{};
    check(sample->GetSampleTime(&sampleTime), "GetSampleTime");
    frame["sampleTime100ns"] = sampleTime;
    if (sampleTime != pts)
        throw std::runtime_error("Sample and reader timestamps differ");
    ComPtr<IMFMediaBuffer> buf;
    check(sample->GetBufferByIndex(0, &buf), "GetBufferByIndex");
    ComPtr<IMFDXGIBuffer> dxgi;
    const auto dxHr = buf.As(&dxgi);
    frame["dxgiBufferHresult"] = hex(dxHr);
    ComPtr<IDirect3DSurface9> d3d9;
    const auto d9Hr = MFGetService(buf.Get(), MR_BUFFER_SERVICE, IID_PPV_ARGS(&d3d9));
    frame["d3d9ServiceHresult"] = hex(d9Hr);
    if (SUCCEEDED(dxHr) || SUCCEEDED(d9Hr)) {
        frame["bufferType"] = SUCCEEDED(dxHr) ? "DXGI" : "D3D9";
        throw std::runtime_error("Received a Direct3D buffer in the system-memory trial");
    }
    if (dxHr != E_NOINTERFACE ||
        (d9Hr != E_NOINTERFACE && d9Hr != MF_E_UNSUPPORTED_SERVICE && d9Hr != E_NOTIMPL))
        throw std::runtime_error("Could not determine video buffer backing");
    const bool packed = *fmt.id == MFVideoFormat_Y210 || *fmt.id == MFVideoFormat_Y216;
    const bool eight = *fmt.id == MFVideoFormat_NV12;
    const unsigned stride = width * (packed ? 4u : eight ? 1u : 2u);
    const unsigned need = packed ? stride * height : stride * height * 3 / 2;
    std::vector<BYTE> bytes(need);
    ComPtr<IMF2DBuffer> two;
    const auto hr = buf.As(&two);
    if (SUCCEEDED(hr)) {
        check(mfprobe::copyPacked2D(two.Get(), bytes), "Copy packed IMF2DBuffer");
        frame["layoutMethod"] = "IMF2DBuffer::ContiguousCopyTo";
    } else {
        if (hr != E_NOINTERFACE)
            check(hr, "Query IMF2DBuffer");
        BYTE *start{};
        DWORD cap{}, len{};
        check(buf->Lock(&start, &cap, &len), "IMFMediaBuffer::Lock");
        struct Unlock {
            IMFMediaBuffer *b;
            ~Unlock() { b->Unlock(); }
        } unlock{buf.Get()};
        r["validationLocks"] = r["validationLocks"].get<unsigned>() + 1;
        if (!start || cap < len || len != need ||
            (!r["output"]["defaultStride"].is_null() && r["output"]["defaultStride"] != stride))
            throw std::runtime_error("Noncontiguous or ambiguous linear image layout");
        std::copy_n(start, need, bytes.data());
        frame["layoutMethod"] = "IMFMediaBuffer::Lock packed rows";
    }
    frame["bytes"] = need;
    frame["packedStride"] = stride;
    frame["bufferType"] = "system-memory";
    r["validationCopies"] = r["validationCopies"].get<unsigned>() + 1;
    frame["sha256"] = mfprobe::canonicalHash(bytes, width, height, packed, eight);
    r["frameHashes"].push_back(frame["sha256"]);
}
void verifyFixturePath(const std::filesystem::path &file) {
    if (!file.is_absolute() || file.root_name().native().size() != 2 ||
        file.root_name().native()[1] != L':' || file.native().find(L':', 2) != std::wstring::npos)
        throw std::runtime_error("Expected an absolute drive path without alternate data streams");
    const auto drive = GetDriveTypeW(file.root_path().c_str());
    if (drive != DRIVE_FIXED && drive != DRIVE_RAMDISK && drive != DRIVE_REMOVABLE)
        throw std::runtime_error("A local data drive is required");
    auto path = file.root_path();
    for (const auto &part : file.relative_path()) {
        if (part.empty() || part == L"." || part == L"..")
            throw std::runtime_error("Ambiguous source path");
        path /= part;
        const auto attrs = GetFileAttributesW(path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
            throw std::runtime_error("Missing or reparse-point source path");
    }
    const auto name = file.filename().native();
    if (name != L"avc420-long.mp4" && name != L"hevc420-long.mp4" && name != L"avc422-intra.mp4" &&
        name != L"avc422-long.mp4" && name != L"hevc422-long.mp4")
        throw std::runtime_error("Expected a generated Phase 0 fixture filename");
    if (!std::filesystem::is_regular_file(file) || std::filesystem::file_size(file) > 16 * 1024 * 1024)
        throw std::runtime_error("Expected bounded local MP4 file");
}
void run(const std::filesystem::path &file, const char *codec, const Format &fmt, Json &r) {
    verifyFixturePath(file);
    ComPtr<IMFByteStream> bytes;
    check(MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE, file.c_str(),
                       &bytes),
          "MFCreateFile");
    ComPtr<IMFAttributes> attrs;
    check(MFCreateAttributes(&attrs, 5), "MFCreateAttributes");
    check(attrs->SetUINT32(MF_READWRITE_DISABLE_CONVERTERS, TRUE), "Disable converters");
    check(attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, FALSE), "Disable hardware MFTs");
    check(attrs->SetUINT32(MF_SOURCE_READER_DISABLE_DXVA, TRUE), "Request DXVA disabled");
    check(attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, FALSE), "Disable video processing");
    check(attrs->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, FALSE),
          "Disable advanced processing");
    ComPtr<IMFSourceReader> reader;
    check(MFCreateSourceReaderFromByteStream(bytes.Get(), attrs.Get(), &reader),
          "MFCreateSourceReaderFromByteStream");
    ComPtr<IMFMediaType> native;
    check(reader->GetNativeMediaType(stream, 0, &native), "GetNativeMediaType");
    r["input"] = readType(native.Get());
    r["input"]["streamIndex"] = stream;
    if (r["input"].value("codec", std::string()) != codec || r["input"]["width"] != width ||
        r["input"]["height"] != height)
        throw std::runtime_error("Wrong source codec or dimensions");
    check(reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE), "Deselect all streams");
    check(reader->SetStreamSelection(stream, TRUE), "Select video stream");
    ComPtr<IMFMediaType> wanted;
    check(MFCreateMediaType(&wanted), "MFCreateMediaType");
    check(wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video), "Set video major type");
    check(wanted->SetGUID(MF_MT_SUBTYPE, *fmt.id), "Set requested subtype");
    check(reader->SetCurrentMediaType(stream, nullptr, wanted.Get()), "SetCurrentMediaType");
    inspectOutput(reader.Get(), fmt, r);
    r["initialOutput"] = r["output"];
    r["stage"] = "ReadSample";
    for (unsigned i = 0; i < 128; ++i) {
        DWORD actual{}, flags{};
        LONGLONG pts{};
        ComPtr<IMFSample> sample;
        check(reader->ReadSample(stream, 0, &actual, &flags, &pts, &sample), "ReadSample");
        r["reads"].push_back(
            {{"stream", actual}, {"flags", flags}, {"sample", bool(sample)}, {"pts100ns", pts}});
        if (sample)
            r["samplesReturned"] = r["samplesReturned"].get<unsigned>() + 1;
        constexpr DWORD acceptedFlags = static_cast<DWORD>(MF_SOURCE_READERF_ENDOFSTREAM) |
                                        static_cast<DWORD>(MF_SOURCE_READERF_STREAMTICK) |
                                        static_cast<DWORD>(MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED);
        if (actual != stream || (flags & ~acceptedFlags))
            throw std::runtime_error("Unexpected stream or stream change/error flags");
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
            inspectOutput(reader.Get(), fmt, r);
            r["reads"].back()["currentOutput"] = r["output"];
        }
        if (sample) {
            r["decodedFrames"] = r["decodedFrames"].get<unsigned>() + 1;
            if (r["decodedFrames"] > frameLimit)
                throw std::runtime_error("More frames than the generated control");
            r["timestamps100ns"].push_back(pts);
            validateSample(sample.Get(), pts, fmt, r);
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            r["drained"] = true;
            if (r["decodedFrames"] != frameLimit)
                throw std::runtime_error("Incorrect number of decoded frames");
            inspectChain(reader.Get(), r);
            r["stage"] = "complete";
            r["status"] = "PASS";
            return;
        }
    }
    throw std::runtime_error("Read limit exceeded before EOS");
}
} // namespace
int wmain(int argc, wchar_t **argv) {
    if (argc == 2 && std::wstring_view(argv[1]) == L"--help") {
        std::cout << "mf_reader_probe <absolute generated mp4> <h264|hevc> <NV12|P010|Y210|Y216> 16\n";
        return 0;
    }
    Json r = {{"status", "FAIL"},
              {"stage", "arguments"},
              {"hresult", nullptr},
              {"requestedFormat", nullptr},
              {"settings",
               {{"hardwareTransforms", false},
                {"dxvaDisabledRequested", true},
                {"d3dManagerSupplied", false},
                {"convertersDisabled", true},
                {"videoProcessing", false},
                {"advancedVideoProcessing", false}}},
              {"transforms", Json::array()},
              {"chainComplete", false},
              {"identityComplete", false},
              {"decodedFrames", 0},
              {"samplesReturned", 0},
              {"drained", false},
              {"frames", Json::array()},
              {"reads", Json::array()},
              {"frameHashes", Json::array()},
              {"timestamps100ns", Json::array()},
              {"validationCopies", 0},
              {"validationLocks", 0},
              {"acceleration", nullptr},
              {"renderStatus", "NOT_TESTED"},
              {"powerStatus", "NOT_TESTED"}};
    try {
        if (argc != 5 || std::wstring_view(argv[4]) != L"16")
            throw std::runtime_error("See --help");
        const auto name = std::wstring_view(argv[2]);
        if (name != L"h264" && name != L"hevc")
            throw std::runtime_error("Unknown codec");
        const Format *fmt = nullptr;
        for (const auto &f : formats)
            if (std::wstring_view(argv[3]) == f.argument)
                fmt = &f;
        if (!fmt)
            throw std::runtime_error("Unknown output format");
        r["requestedFormat"] = fmt->name;
        check(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "CoInitializeEx");
        struct EndCom {
            ~EndCom() { CoUninitialize(); }
        } endCom;
        check(MFStartup(MF_VERSION), "MFStartup");
        struct EndMf {
            ~EndMf() { MFShutdown(); }
        } endMf;
        r["stage"] = "open";
        run(argv[1], name == L"h264" ? "h264" : "hevc", *fmt, r);
    } catch (const ApiError &e) {
        r["stage"] = e.stage;
        r["hresult"] = hex(e.hr);
        r["reason"] = e.stage;
    } catch (const std::exception &e) {
        r["reason"] = e.what();
    }
    std::cout << r.dump(2) << '\n';
    return r["status"] == "PASS" ? 0 : 2;
}
