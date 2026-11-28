#include "probe_report.hpp"
#include "sdr_presenter.hpp"
#include "vpl_pixels.hpp"
#include <chrono>
#include <cstring>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <vpl/mfxdispatcher.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
using probe::Json;
namespace {
using Clock = std::chrono::steady_clock;
struct Context {
    mfxLoader loader = MFXLoad();
    mfxSession session{};
    bool initialized = false;
    ~Context() {
        if (initialized)
            MFXVideoDECODE_Close(session);
        if (session)
            MFXClose(session);
        if (loader)
            MFXUnload(loader);
    }
};
struct Description {
    Context &ctx;
    mfxHDL handle{};
    ~Description() {
        if (handle)
            MFXDispReleaseImplDescription(ctx.loader, handle);
    }
};
struct Frame {
    mfxFrameSurface1 *surface{};
    ~Frame() {
        if (surface && surface->FrameInterface)
            surface->FrameInterface->Release(surface);
    }
};
std::string luid(LUID id) {
    return probe::hex32(static_cast<UINT>(id.HighPart)) + ":" + probe::hex32(id.LowPart);
}
void win(HRESULT hr, const char *op) {
    if (FAILED(hr))
        throw std::runtime_error(std::string(op) + " 0x" + probe::hex32(static_cast<UINT>(hr)));
}
std::string resource_luid(ID3D11Device *device) {
    ComPtr<IDXGIDevice> d;
    win(device->QueryInterface(IID_PPV_ARGS(d.GetAddressOf())), "IDXGIDevice");
    ComPtr<IDXGIAdapter> a;
    win(d->GetAdapter(&a), "GetAdapter");
    DXGI_ADAPTER_DESC desc{};
    win(a->GetDesc(&desc), "GetDesc");
    return luid(desc.AdapterLuid);
}
void require_status(Json &r, const char *stage, mfxStatus status) {
    r["stages"][stage] = static_cast<int>(status);
    if (status != MFX_ERR_NONE)
        throw std::runtime_error(std::string(stage) + " returned " + std::to_string(status));
}
std::string fourcc(mfxU32 value) {
    std::string s(4, ' ');
    for (int i = 0; i < 4; ++i)
        s[i] = static_cast<char>((value >> (8 * i)) & 255);
    return s;
}
Json frame_info(const mfxFrameInfo &f) {
    return {{"fourcc", fourcc(f.FourCC)},
            {"width", f.Width},
            {"height", f.Height},
            {"crop", {f.CropX, f.CropY, f.CropW, f.CropH}},
            {"chroma", f.ChromaFormat},
            {"lumaDepth", f.BitDepthLuma},
            {"chromaDepth", f.BitDepthChroma},
            {"shift", f.Shift}};
}
void open_session(Context &c, Json &r, const std::string &target) {
    if (!c.loader)
        throw std::runtime_error("MFXLoad failed");
    ComPtr<IDXGIFactory1> factory;
    win(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())), "CreateDXGIFactory1");
    bool foundHardware = false;
    for (UINT i = 0; i < 256; ++i) {
        ComPtr<IDXGIAdapter1> adapter;
        const auto hr = factory->EnumAdapters1(i, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND)
            break;
        win(hr, "EnumAdapters1");
        DXGI_ADAPTER_DESC1 d{};
        win(adapter->GetDesc1(&d), "GetDesc1");
        if (luid(d.AdapterLuid) != target)
            continue;
        if (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
            throw std::runtime_error("Software adapter rejected");
        foundHardware = true;
        break;
    }
    if (!foundHardware)
        throw std::runtime_error("Requested D3D11 hardware adapter unavailable");
    // The dispatcher creates the D3D11 session device for this implementation.
    // Verify its real LUID here and the texture owner's LUID on every output.
    auto filter = [&](const char *name, mfxU32 value) {
        auto cfg = MFXCreateConfig(c.loader);
        if (!cfg)
            throw std::runtime_error("MFXCreateConfig failed");
        mfxVariant v{};
        v.Version.Version = MFX_VARIANT_VERSION;
        v.Type = MFX_VARIANT_TYPE_U32;
        v.Data.U32 = value;
        require_status(r, name, MFXSetConfigFilterProperty(cfg, reinterpret_cast<const mfxU8 *>(name), v));
    };
    filter("mfxImplDescription.Impl", MFX_IMPL_TYPE_HARDWARE);
    filter("mfxImplDescription.AccelerationMode", MFX_ACCEL_MODE_VIA_D3D11);
    for (mfxU32 i = 0; i < 128; ++i) {
        Description impl{c}, ext{c};
        const auto status = MFXEnumImplementations(c.loader, i, MFX_IMPLCAPS_IMPLDESCSTRUCTURE, &impl.handle);
        if (status == MFX_ERR_NOT_FOUND)
            break;
        require_status(r, "enumerateImplementation", status);
        const auto &d = *static_cast<const mfxImplDescription *>(impl.handle);
        if (d.Impl != MFX_IMPL_TYPE_HARDWARE || d.AccelerationMode != MFX_ACCEL_MODE_VIA_D3D11 ||
            d.ApiVersion.Major < 2)
            continue;
        const auto extStatus =
            MFXEnumImplementations(c.loader, i, MFX_IMPLCAPS_DEVICE_ID_EXTENDED, &ext.handle);
        r["extendedIdStatus"] = static_cast<int>(extStatus);
        if (extStatus != MFX_ERR_NONE || !ext.handle)
            continue;
        const auto &id = *static_cast<const mfxExtendedDeviceId *>(ext.handle);
        LUID adapterId{};
        std::memcpy(&adapterId, id.DeviceLUID, sizeof adapterId);
        if (!id.LUIDValid || luid(adapterId) != target)
            continue;
        r["implementation"] = {{"index", i},
                               {"name", d.ImplName},
                               {"type", static_cast<unsigned>(d.Impl)},
                               {"accelerationMode", static_cast<unsigned>(d.AccelerationMode)},
                               {"vendor", d.VendorID},
                               {"luid", luid(adapterId)}};
        require_status(r, "createSession", MFXCreateSession(c.loader, i, &c.session));
        mfxVersion version{};
        require_status(r, "queryVersion", MFXQueryVersion(c.session, &version));
        r["implementation"]["apiVersion"] =
            std::to_string(version.Major) + "." + std::to_string(version.Minor);
        mfxHDL actual{};
        const auto deviceStatus = MFXVideoCORE_GetHandle(c.session, MFX_HANDLE_D3D11_DEVICE, &actual);
        r["stages"]["getSessionDeviceBeforeDecoder"] = static_cast<int>(deviceStatus);
        if (deviceStatus == MFX_ERR_NONE) {
            ComPtr<ID3D11Device> sessionDevice;
            sessionDevice.Attach(static_cast<ID3D11Device *>(actual));
            if (!sessionDevice || resource_luid(sessionDevice.Get()) != target)
                throw std::runtime_error("Session device LUID mismatch");
        } else if (deviceStatus != MFX_ERR_NOT_FOUND)
            require_status(r, "sessionDevice", deviceStatus);
        r["binding"] = "Implementation selected by verified device LUID; owning device verified on each "
                       "synchronized native texture";
        return;
    }
    throw std::runtime_error("No D3D11 hardware implementation with verified matching LUID");
}

struct Input {
    std::ifstream file;
    struct Packet {
        unsigned size;
        std::int64_t pts;
        std::int64_t dts;
    };
    std::vector<Packet> packets;
    size_t next = 0;
    std::vector<mfxU8> bytes = std::vector<mfxU8>(8 * 1024 * 1024);
    mfxBitstream bs{};
    Input(const std::filesystem::path &path, const std::filesystem::path &packetFile, mfxU32 codec)
        : file(path, std::ios::binary) {
        if (!file)
            throw std::runtime_error("Cannot open elementary stream");
        std::ifstream index(packetFile);
        if (!index)
            throw std::runtime_error("Cannot open access-unit sizes");
        std::uint64_t sum = 0;
        Packet packet{};
        while (index >> packet.size) {
            if (!(index >> packet.pts >> packet.dts) || !packet.size || packet.size > bytes.size() ||
                packets.size() >= 10000)
                throw std::runtime_error("Access-unit bound exceeded");
            packets.push_back(packet);
            sum += packet.size;
        }
        if (!index.eof() || packets.empty() || sum != std::filesystem::file_size(path))
            throw std::runtime_error("Access-unit lengths do not cover elementary stream");
        bs.Data = bytes.data();
        bs.MaxLength = static_cast<mfxU32>(bytes.size());
        bs.CodecId = codec;
        bs.TimeStamp = static_cast<mfxU64>(MFX_TIMESTAMP_UNKNOWN);
    }
    bool fill() {
        if (bs.DataLength)
            throw std::runtime_error("Incomplete consumption of a complete access unit");
        if (next == packets.size())
            return false;
        const auto packet = packets[next++];
        const auto n = packet.size;
        if (!file.read(reinterpret_cast<char *>(bs.Data), n))
            throw std::runtime_error("Truncated elementary stream");
        bs.DataOffset = 0;
        bs.DataLength = n;
        bs.DataFlag = MFX_BITSTREAM_COMPLETE_FRAME;
        bs.TimeStamp = static_cast<mfxU64>(packet.pts);
        bs.DecodeTimeStamp = packet.dts;
        return true;
    }
    void rewind() {
        file.clear();
        file.seekg(0);
        if (!file)
            throw std::runtime_error("Cannot replay stream headers");
        next = 0;
        bs.DataOffset = 0;
        bs.DataLength = 0;
    }
};
void see_frame(mfxFrameSurface1 *s, Json &r, const std::string &target, bool validate,
               SdrPresenter *presenter, bool capture, const Json *interval) {
    if (!s || !s->FrameInterface)
        throw std::runtime_error("Missing frame interface");
    mfxHDL resource{};
    mfxResourceType type{};
    require_status(r, "getNativeHandle", s->FrameInterface->GetNativeHandle(s, &resource, &type));
    if (type != MFX_RESOURCE_DX11_TEXTURE || !resource)
        throw std::runtime_error("Output is not a D3D11 texture");
    auto *texture = static_cast<ID3D11Texture2D *>(resource);
    D3D11_TEXTURE2D_DESC td{};
    texture->GetDesc(&td);
    ComPtr<ID3D11Device> device;
    texture->GetDevice(&device);
    const std::string actual = resource_luid(device.Get());
    const auto layout = frame_info(s->Info);
    Json observation = {{"vpl", layout},
                        {"resourceType", static_cast<unsigned>(type)},
                        {"adapterLuid", actual},
                        {"dxgiFormat", static_cast<UINT>(td.Format)},
                        {"textureWidth", td.Width},
                        {"textureHeight", td.Height},
                        {"arraySize", td.ArraySize},
                        {"usage", static_cast<UINT>(td.Usage)},
                        {"cpuAccess", td.CPUAccessFlags}};
    if (actual != target || td.Usage == D3D11_USAGE_STAGING)
        throw std::runtime_error("Unexpected surface ownership or staging output");
    if (r.contains("surface") && r["surface"] != observation)
        throw std::runtime_error("Surface format or dimensions changed");
    r["surface"] = observation;
    r["timestamps90k"].push_back(static_cast<std::int64_t>(s->Data.TimeStamp));
    if (s->Data.Corrupted) {
        r["flaggedFrames"].push_back({{"index", r["decodedFrames"]}, {"flags", s->Data.Corrupted}});
    }
    const unsigned index = r.at("decodedFrames").get<unsigned>();
    unsigned prefix = 0;
    if (interval) {
        prefix = interval->at("prefix").get<unsigned>();
        const auto &row = interval->at("frames").at(index);
        if (interval->at("surface") != observation ||
            row.at(0).get<std::int64_t>() != static_cast<std::int64_t>(s->Data.TimeStamp) ||
            row.at(1).get<unsigned>() != s->Data.Corrupted || (index >= prefix && s->Data.Corrupted))
            throw std::runtime_error("Frame differs from frozen interval PTS, flags or resource layout");
        if (index < prefix)
            r["interval"]["skippedPreroll"] = index + 1;
    }
    if (presenter && index >= prefix) {
        const auto &info = s->Info;
        if (s->Data.Corrupted || info.PicStruct != MFX_PICSTRUCT_PROGRESSIVE || !info.FrameRateExtN ||
            !info.FrameRateExtD || s->Data.TimeStamp == static_cast<mfxU64>(MFX_TIMESTAMP_UNKNOWN))
            throw std::runtime_error("Cannot present corrupted, untimed or non-progressive frame");
        RECT crop{info.CropX, info.CropY, info.CropX + info.CropW, info.CropY + info.CropH};
        presenter->show(texture, crop, {info.FrameRateExtN, info.FrameRateExtD}, target, index - prefix,
                        static_cast<std::int64_t>(s->Data.TimeStamp), capture, r);
    }
    if (validate) {
        require_status(r, "map", s->FrameInterface->Map(s, MFX_MAP_READ));
        r["applicationReadMaps"] = r["applicationReadMaps"].get<unsigned>() + 1;
        std::string hash;
        try {
            hash = planar_sha256(*s);
        } catch (...) {
            s->FrameInterface->Unmap(s);
            throw;
        }
        require_status(r, "unmap", s->FrameInterface->Unmap(s));
        r["frameHashes"].push_back(hash);
    }
}
void run(Context &c, Input &input, Json &r, const std::string &target, unsigned expected, bool validate,
         SdrPresenter *presenter, bool capture, const Json *interval) {
    open_session(c, r, target);
    mfxVideoParam p{};
    p.mfx.CodecId = input.bs.CodecId;
    p.IOPattern = MFX_IOPATTERN_OUT_VIDEO_MEMORY;
    p.AsyncDepth = 1;
    mfxExtVideoSignalInfo signal{};
    signal.Header.BufferId = MFX_EXTBUFF_VIDEO_SIGNAL_INFO;
    signal.Header.BufferSz = sizeof(signal);
    mfxExtBuffer *ext = &signal.Header;
    if (presenter) {
        p.ExtParam = &ext;
        p.NumExtParam = 1;
    }
    mfxStatus hs = MFX_ERR_MORE_DATA;
    while (hs == MFX_ERR_MORE_DATA && input.fill())
        hs = MFXVideoDECODE_DecodeHeader(c.session, &input.bs, &p);
    require_status(r, "header", hs);
    if (presenter) {
        r["videoSignal"] = {{"descriptionPresent", signal.ColourDescriptionPresent},
                            {"primaries", signal.ColourPrimaries},
                            {"transfer", signal.TransferCharacteristics},
                            {"matrix", signal.MatrixCoefficients},
                            {"fullRange", signal.VideoFullRange}};
        if (!signal.ColourDescriptionPresent || signal.ColourPrimaries != 1 ||
            signal.TransferCharacteristics != 1 || signal.MatrixCoefficients != 1 || signal.VideoFullRange)
            throw std::runtime_error(
                "SDR presentation requires explicit limited-range BT.709 bitstream signaling");
        p.NumExtParam = 0;
        p.ExtParam = nullptr;
    }
    r["header"] = frame_info(p.mfx.FrameInfo);
    r["headerConsumedBytes"] = input.bs.DataOffset;
    input.rewind();
    mfxVideoParam queried = p;
    const auto query = MFXVideoDECODE_Query(c.session, &p, &queried);
    r["queried"] = frame_info(queried.mfx.FrameInfo);
    require_status(r, "query", query);
    mfxFrameAllocRequest allocation{};
    require_status(r, "queryIOSurf", MFXVideoDECODE_QueryIOSurf(c.session, &queried, &allocation));
    r["allocation"] = {{"minimum", allocation.NumFrameMin},
                       {"suggested", allocation.NumFrameSuggested},
                       {"memoryType", allocation.Type}};
    const auto &f = queried.mfx.FrameInfo;
    const std::uint64_t estimate = static_cast<std::uint64_t>(f.Width) * f.Height * 8 *
                                   std::max(allocation.NumFrameMin, allocation.NumFrameSuggested);
    r["allocation"]["conservativePlaneBytes"] = estimate;
    if (!f.Width || !f.Height || !f.CropW || !f.CropH || f.Width > 8192 || f.Height > 8192 ||
        static_cast<unsigned>(f.CropX) + f.CropW > f.Width ||
        static_cast<unsigned>(f.CropY) + f.CropH > f.Height || allocation.NumFrameMin > 96 ||
        allocation.NumFrameSuggested > 96 || estimate > 2ull * 1024 * 1024 * 1024)
        throw std::runtime_error(
            "Decoder resource limit: geometry, crop, pool count or estimated plane bytes");
    require_status(r, "init", MFXVideoDECODE_Init(c.session, &queried));
    c.initialized = true;
    mfxVideoParam selected{};
    require_status(r, "negotiated", MFXVideoDECODE_GetVideoParam(c.session, &selected));
    r["negotiated"] = frame_info(selected.mfx.FrameInfo);
    bool drain = !input.fill();
    unsigned count = 0, stalled = 0;
    const auto deadline = Clock::now() + std::chrono::seconds(100);
    for (;;) {
        if (Clock::now() > deadline || stalled > 500)
            throw std::runtime_error("Decode exceeded time or progress limit");
        const auto previous = input.bs.DataLength;
        Frame f;
        mfxSyncPoint sync{};
        const auto st = MFXVideoDECODE_DecodeFrameAsync(c.session, drain ? nullptr : &input.bs, nullptr,
                                                        &f.surface, &sync);
        r["lastDecodeStatus"] = static_cast<int>(st);
        if (st == MFX_ERR_MORE_DATA) {
            if (drain)
                break;
            if (!input.fill())
                drain = true;
            stalled = 0;
            continue;
        }
        if (st == MFX_WRN_DEVICE_BUSY || st == MFX_ERR_MORE_SURFACE) {
            ++stalled;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            continue;
        }
        if (st == MFX_WRN_VIDEO_PARAM_CHANGED) {
            mfxVideoParam refreshed{};
            mfxExtVideoSignalInfo updated{};
            updated.Header = signal.Header;
            mfxExtBuffer *updatedPtr = &updated.Header;
            if (presenter) {
                refreshed.ExtParam = &updatedPtr;
                refreshed.NumExtParam = 1;
            }
            require_status(r, "getChangedParams", MFXVideoDECODE_GetVideoParam(c.session, &refreshed));
            if (presenter && (!updated.ColourDescriptionPresent || updated.VideoFullRange ||
                              updated.ColourPrimaries != 1 || updated.TransferCharacteristics != 1 ||
                              updated.MatrixCoefficients != 1))
                throw std::runtime_error("Refreshed decoder no longer reports limited-range BT.709");
            r["parameterChangeWarnings"] = r.value("parameterChangeWarnings", 0u) + 1;
            r["lastChangedLayout"] = frame_info(refreshed.mfx.FrameInfo);
            if (r["lastChangedLayout"] != r["negotiated"])
                throw std::runtime_error("Decoder output layout changed midstream");
        } else
            require_status(r, "submit", st);
        if (!sync || !f.surface) {
            stalled = previous == input.bs.DataLength ? stalled + 1 : 0;
            continue;
        }
        require_status(r, "sync", MFXVideoCORE_SyncOperation(c.session, sync, 5000));
        if (!f.surface->FrameInterface || !f.surface->FrameInterface->Synchronize)
            throw std::runtime_error("Surface synchronization interface unavailable");
        require_status(r, "synchronizeSurface", f.surface->FrameInterface->Synchronize(f.surface, 5000));
        if (count >= expected)
            throw std::runtime_error("More frames than expected");
        see_frame(f.surface, r, target, validate, presenter, capture, interval);
        r["decodedFrames"] = ++count;
        stalled = 0;
    }
    r["drained"] = true;
    if (!count || count != expected)
        throw std::runtime_error("Decoded frame count differs from independent expectation");
    if (interval) {
        const unsigned prefix = interval->at("prefix").get<unsigned>();
        if (r.at("interval").at("skippedPreroll") != prefix ||
            r.at("presentation").at("acceptedPresents") != count - prefix ||
            r.at("presentation").at("blits") != count - prefix)
            throw std::runtime_error("Interval submission count mismatch");
        r["interval"]["status"] = "PASS";
    }
    if (r.contains("flaggedFrames")) {
        r["completedWithCorruptionFlags"] = true;
        throw std::runtime_error("Driver flagged one or more synchronized frames as corrupted");
    }
}
} // namespace
int wmain(int argc, wchar_t **argv) {
    if (argc == 2 && std::wstring_view(argv[1]) == L"--help") {
        std::cout << "vpl_probe <adapter LUID> <avc|hevc> <local Annex B file> <access-unit sizes file> "
                     "<expected frames 1..10000> "
                     "<observe|hash|present|present-check|present-interval|present-vrr|present-vrr-check> "
                     "[frozen interval manifest for present-interval]\n"
                     "Overlay modes: overlay-frame-hidden, overlay-frame-shown, overlay-visual-hidden, "
                     "overlay-visual-shown. Append -check for generated RGB validation.\n";
        return 0;
    }
    Json r = {{"status", "FAIL"},
              {"strictHardware", true},
              {"decodedFrames", 0},
              {"applicationReadMaps", 0},
              {"applicationUploads", 0},
              {"applicationCopies", 0},
              {"driverInternalTransfers", nullptr},
              {"sourcePtsStatus", "NOT_TESTED"},
              {"renderStatus", "NOT_TESTED"},
              {"powerStatus", "NOT_TESTED"},
              {"drained", false}};
    try {
        if (argc != 7 && argc != 8)
            throw std::runtime_error("See --help for strict decode arguments");
        const std::wstring wideId = argv[1];
        const std::string target(wideId.begin(), wideId.end());
        const std::wstring codec = argv[2], mode = argv[6];
        const bool bounded = mode == L"present-interval";
        if (bounded != (argc == 8))
            throw std::runtime_error("Interval mode requires its frozen manifest");
        const bool requestTearing = mode == L"present-vrr" || mode == L"present-vrr-check";
        const bool capture = mode.ends_with(L"-check");
        std::wstring_view overlayName(mode);
        if (capture)
            overlayName.remove_suffix(6);
        OverlayMode overlay = OverlayMode::Off;
        if (overlayName == L"overlay-frame-hidden")
            overlay = OverlayMode::InFrameHidden;
        else if (overlayName == L"overlay-frame-shown")
            overlay = OverlayMode::InFrameShown;
        else if (overlayName == L"overlay-visual-hidden")
            overlay = OverlayMode::VisualHidden;
        else if (overlayName == L"overlay-visual-shown")
            overlay = OverlayMode::VisualShown;
        const bool present = mode == L"present" || mode == L"present-check" || bounded || requestTearing ||
                             overlay != OverlayMode::Off;
        if ((codec != L"avc" && codec != L"hevc") || (!present && mode != L"observe" && mode != L"hash"))
            throw std::runtime_error("Invalid codec or validation mode");
        const std::wstring number = argv[5];
        const auto count = probe::dimension(std::string(number.begin(), number.end()));
        if (!count || *count > 10000)
            throw std::runtime_error("Expected frame count must be 1 through 10000");
        r["requestedLuid"] = target;
        r["expectedFrames"] = *count;
        r["validationReadback"] = mode == L"hash";
        if (mode == L"hash")
            r["frameHashes"] = Json::array();
        Input input(argv[3], argv[4], codec == L"avc" ? MFX_CODEC_AVC : MFX_CODEC_HEVC);
        Json interval;
        if (bounded) {
            const std::filesystem::path file(argv[7]);
            if (std::filesystem::file_size(file) > 1024 * 1024)
                throw std::runtime_error("Interval manifest too large");
            std::ifstream in(file);
            in >> interval;
            if (!interval.at("prefix").is_number_unsigned() ||
                interval.at("prefix").get<std::uint64_t>() >= *count || !interval.at("frames").is_array() ||
                interval.at("frames").size() != *count || !interval.at("surface").is_object())
                throw std::runtime_error("Invalid interval manifest");
            r["interval"] = {
                {"status", "FAIL"}, {"skippedPreroll", 0}, {"firstFrameIndex", interval.at("prefix")}};
        }
        Context c;
        SdrPresenter presenter(requestTearing, overlay);
        if (present && !bounded)
            r["renderStatus"] = "FAIL";
        run(c, input, r, target, *count, mode == L"hash", present ? &presenter : nullptr, capture,
            bounded ? &interval : nullptr);
        if (present && !bounded)
            r["renderStatus"] = "PASS";
        r["status"] = "PASS";
    } catch (const std::exception &e) {
        r["reason"] = e.what();
    }
    std::cout << r.dump(2) << '\n';
    return r["status"] == "PASS" ? 0 : 2;
}
