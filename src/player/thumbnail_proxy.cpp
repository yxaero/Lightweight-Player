#include "thumbnail_proxy.hpp"
#include "mp4_boxes.hpp"
#include "thumbnail_metadata.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <shlwapi.h>
#include <span>
#include <string_view>
#include <utility>
#include <vector>
#include <windows.h>
#include <xmllite.h>

namespace lp {
namespace {
namespace fs = std::filesystem;
using namespace mp4;
struct UnsupportedColor {};
struct Pins {
    std::vector<File> handles;
    HANDLE open(const fs::path &path, bool directory) {
        // Exclude rename/delete on ancestors and writes to verified media until decoding finishes.
        const auto h = CreateFileW(
            path.c_str(), directory ? FILE_READ_ATTRIBUTES : GENERIC_READ,
            directory ? FILE_SHARE_READ | FILE_SHARE_WRITE : FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT | (directory ? FILE_FLAG_BACKUP_SEMANTICS : FILE_ATTRIBUTE_NORMAL),
            nullptr);
        handles.emplace_back(h);
        BY_HANDLE_FILE_INFORMATION info{};
        require(h != INVALID_HANDLE_VALUE && GetFileType(h) == FILE_TYPE_DISK &&
                GetFileInformationByHandle(h, &info) && !(info.dwFileAttributes & unsuitable) &&
                bool(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == directory);
        if (directory) {
            FILE_CASE_SENSITIVE_INFO sensitivity{};
            std::optional<bool> directorySensitive, volumeSensitive;
            if (GetFileInformationByHandleEx(h, FileCaseSensitiveInfo, &sensitivity, sizeof(sensitivity))) {
                directorySensitive = sensitivity.Flags != 0;
            } else {
                // FAT-style volumes may lack the per-directory query. Use the opened volume's capability.
                DWORD flags{};
                if (GetVolumeInformationByHandleW(h, nullptr, 0, nullptr, nullptr, &flags, nullptr, 0))
                    volumeSensitive = (flags & FILE_CASE_SENSITIVE_SEARCH) != 0;
            }
            require(thumbnailDirectoryIsUnambiguous(directorySensitive, volumeSensitive));
        }
        return h;
    }
};
bool component(const fs::path &p, const wchar_t *value) {
    return CompareStringOrdinal(p.c_str(), -1, value, -1, TRUE) == CSTR_EQUAL;
}
template <class T> struct Release {
    void operator()(T *p) const {
        if (p)
            p->Release();
    }
};
struct Material {
    std::wstring id;
    bool unsafeColor{};
};
Material material(Bytes text) {
    require(!text.empty() && text.size() <= 65536);
    std::unique_ptr<IStream, Release<IStream>> stream(
        SHCreateMemStream(text.data(), static_cast<UINT>(text.size())));
    IXmlReader *raw{};
    require(stream &&
            SUCCEEDED(CreateXmlReader(__uuidof(IXmlReader), reinterpret_cast<void **>(&raw), nullptr)));
    std::unique_ptr<IXmlReader, Release<IXmlReader>> xml(raw);
    require(SUCCEEDED(xml->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit)) &&
            SUCCEEDED(xml->SetProperty(XmlReaderProperty_XmlResolver, 0)) &&
            SUCCEEDED(xml->SetProperty(XmlReaderProperty_MaxElementDepth, 32)) &&
            SUCCEEDED(xml->SetInput(stream.get())));
    Material identity;
    auto &id = identity.id;
    bool root = false;
    unsigned nodes{};
    XmlNodeType node{};
    HRESULT status;
    while ((status = xml->Read(&node)) == S_OK) {
        require(++nodes <= 8192);
        if (node != XmlNodeType_Element)
            continue;
        const wchar_t *name{}, *ns{};
        UINT n{}, nsLen{}, depth{};
        require(SUCCEEDED(xml->GetDepth(&depth)) && SUCCEEDED(xml->GetLocalName(&name, &n)) &&
                SUCCEEDED(xml->GetNamespaceUri(&ns, &nsLen)));
        const std::wstring_view element(name, n);
        const bool sonyNs =
            std::wstring_view(ns, nsLen) == L"urn:schemas-professionalDisc:nonRealTimeMeta:ver.2.00";
        if (depth == 0) {
            require(!root && element == L"NonRealTimeMeta" && sonyNs);
            root = true;
        }
        if (depth == 1 && element == L"TargetMaterial" && sonyNs) {
            const wchar_t *value{};
            UINT length{};
            require(id.empty() && xml->MoveToAttributeByName(L"umidRef", nullptr) == S_OK &&
                    SUCCEEDED(xml->GetValue(&value, &length)) && length == 64);
            id.assign(value, length);
            for (auto &c : id) {
                if (c >= L'a' && c <= L'f')
                    c -= L'a' - L'A';
                require((c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'F'));
            }
            require(id.starts_with(L"060A2B34") &&
                    id.substr(32).find_first_not_of(L'0') != std::wstring::npos);
            require(xml->MoveToElement() == S_OK);
        }
        // A transfer declared by the camera can differ from a generic BT.709 container tag.
        if (element == L"Item" && xml->MoveToAttributeByName(L"name", nullptr) == S_OK) {
            const wchar_t *value{};
            UINT length{};
            require(SUCCEEDED(xml->GetValue(&value, &length)));
            const bool gamma = std::wstring_view(value, length) == L"CaptureGammaEquation";
            require(xml->MoveToElement() == S_OK);
            if (gamma) {
                require(xml->MoveToAttributeByName(L"value", nullptr) == S_OK &&
                        SUCCEEDED(xml->GetValue(&value, &length)));
                const std::wstring_view transfer(value, length);
                if (transfer != L"rec709" && transfer != L"REC709" && transfer != L"bt709")
                    identity.unsafeColor = true;
                require(xml->MoveToElement() == S_OK);
            }
        }
    }
    require(status == S_FALSE && root && !id.empty());
    return identity;
}
void readIdentity(Reader &reader, const Boxes &boxes, ThumbnailTimeline &info) {
    for (const auto &box : boxes) {
        if (box.type != tag("meta"))
            continue;
        require(integer(box.body, 0) == 0);
        const auto meta = reader.children(box.body, 4);
        const auto handler = one(meta, tag("hdlr"));
        if (integer(handler.body, 8) == tag("nrtm")) {
            auto xml = one(meta, tag("xml ")).body;
            require(info.umid.empty() && integer(xml, 0) == 0);
            auto nrtm = material(xml.subspan(4));
            if (nrtm.unsafeColor)
                throw UnsupportedColor{};
            info.umid = std::move(nrtm.id);
        }
    }
}
ThumbnailTimeline parse(Bytes movie, const std::function<bool()> &cancelled) {
    require(movie.size() <= maxMoov && !cancelled());
    Reader reader{cancelled};
    const auto moov = reader.children(movie);
    require(!one(moov, tag("mvex"), false).type);
    ThumbnailTimeline info;
    readIdentity(reader, moov, info);
    if (auto meco = one(moov, tag("meco"), false); meco.type)
        readIdentity(reader, reader.children(meco.body), info);
    const auto mvhd = one(moov, tag("mvhd")).body;
    require(!info.umid.empty() && integer(mvhd, 0) == 0);
    const auto movieScale = integer(mvhd, 12);
    require(movieScale > 0 && movieScale <= 1'000'000);
    for (const auto &box : moov) {
        if (box.type != tag("trak"))
            continue;
        const auto trak = reader.children(box.body);
        const auto mdia = reader.children(one(trak, tag("mdia")).body);
        const auto minf = reader.children(one(mdia, tag("minf")).body);
        const auto dinf = reader.children(one(minf, tag("dinf")).body);
        const auto dref = one(dinf, tag("dref")).body;
        require(integer(dref, 0) == 0 && integer(dref, 4) == 1);
        const auto references = reader.children(dref, 8);
        require(references.size() == 1 && references[0].type == tag("url ") &&
                references[0].body.size() == 4 && integer(references[0].body, 0) == 1);
        if (integer(one(mdia, tag("hdlr")).body, 8) != tag("vide"))
            continue;
        require(!info.frames);
        const auto tkhd = one(trak, tag("tkhd")).body;
        require(integer(tkhd, 0, 1) == 0 && (integer(tkhd, 0) & 1u));
        constexpr std::array<uint32_t, 9> identity{65536, 0, 0, 0, 65536, 0, 0, 0, 0x40000000};
        for (size_t i = 0; i < identity.size(); ++i)
            require(integer(tkhd, 40 + i * 4) == identity[i]);
        const auto mdhd = one(mdia, tag("mdhd")).body;
        require(integer(mdhd, 0) == 0);
        info.scale = integer(mdhd, 12);
        require(info.scale > 0 && info.scale <= 1'000'000);
        const auto mediaDuration = integer(mdhd, 16), movieDuration = integer(tkhd, 20);
        if (auto edts = one(trak, tag("edts"), false); edts.type) {
            const auto edit = one(reader.children(edts.body), tag("elst")).body;
            require(edit.size() == 20 && integer(edit, 0) == 0 && integer(edit, 4) == 1 &&
                    integer(edit, 8) == movieDuration && integer(edit, 12) == 0 &&
                    integer(edit, 16) == 0x10000);
        }
        const auto stbl = reader.children(one(minf, tag("stbl")).body);
        require(!one(stbl, tag("ctts"), false).type);
        const auto stts = one(stbl, tag("stts")).body;
        require(stts.size() == 16 && integer(stts, 0) == 0 && integer(stts, 4) == 1);
        info.frames = integer(stts, 8);
        info.step = integer(stts, 12);
        const auto sizes = one(stbl, tag("stsz")).body;
        require(info.frames > 0 && info.step > 0 && uint64_t(info.frames) * info.step == mediaDuration &&
                integer(sizes, 0) == 0 && integer(sizes, 8) == info.frames &&
                sizes.size() == 12 + (integer(sizes, 4) ? 0ull : 4ull * info.frames));
        const auto ticks = uint64_t(mediaDuration) * movieScale;
        require(movieDuration == ticks / info.scale ||
                movieDuration == (ticks + info.scale - 1) / info.scale);
        const auto stsd = one(stbl, tag("stsd")).body;
        require(integer(stsd, 0) == 0 && integer(stsd, 4) == 1);
        const auto entries = reader.children(stsd, 8);
        require(entries.size() == 1 &&
                (entries.front().type == tag("avc1") || entries.front().type == tag("hvc1") ||
                 entries.front().type == tag("hev1")));
        const auto visual = entries.front().body;
        require(integer(visual, 6, 2) == 1);
        info.width = integer(visual, 24, 2);
        info.height = integer(visual, 26, 2);
        require(info.width && info.height && info.width <= 8192 && info.height <= 8192 &&
                integer(tkhd, 76) == (info.width << 16) && integer(tkhd, 80) == (info.height << 16));
        const auto ext = reader.children(visual, 78);
        require(!one(ext, tag("clap"), false).type && !one(ext, tag("dvcC"), false).type &&
                !one(ext, tag("dvvC"), false).type && !one(ext, tag("mdcv"), false).type &&
                !one(ext, tag("clli"), false).type);
        if (auto pasp = one(ext, tag("pasp"), false); pasp.type)
            require(pasp.body.size() == 8 && integer(pasp.body, 0) > 0 &&
                    integer(pasp.body, 0) == integer(pasp.body, 4));
        const auto colr = one(ext, tag("colr")).body;
        require(colr.size() == 11 && integer(colr, 0) == tag("nclx") && integer(colr, 4, 2) == 1 &&
                integer(colr, 8, 2) == 1);
        const auto gamma = integer(colr, 6, 2);
        require(gamma == 1 || gamma == 13);
        info.gamma = gamma == 1 ? 2.4 : 0;
    }
    require(info.frames);
    return info;
}
} // namespace
std::optional<ThumbnailTimeline> thumbnailTimeline(Bytes movie, const std::function<bool()> &cancelled) {
    try {
        return parse(movie, cancelled);
    } catch (const Unsupported &) {
        return {};
    } catch (const UnsupportedColor &) {
        return {};
    }
}
ThumbnailProxyChoice findThumbnailProxy(const ThumbnailSource &original,
                                        const std::function<bool()> &cancelled) {
    using Route = ThumbnailPreviewRoute;
    const ThumbnailProxyChoice reject{Route::OriginalAfterProxyRejection, {}};
    try {
        const fs::path path(original.path);
        const auto clip = path.parent_path(), root = clip.parent_path();
        const auto stem = path.stem().native();
        if (stem.size() != 5 || (stem.front() != L'C' && stem.front() != L'c') ||
            !std::all_of(stem.begin() + 1, stem.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; }) ||
            !component(path.extension(), L".MP4") || !component(clip.filename(), L"CLIP") ||
            !component(root.filename(), L"M4ROOT") || !component(root.parent_path().filename(), L"PRIVATE"))
            return {};
        const auto &raw = original.path;
        require(raw.size() >= 3 && raw.size() < 32768 && raw[1] == L':' && raw[2] == L'\\' &&
                ((raw[0] >= L'A' && raw[0] <= L'Z') || (raw[0] >= L'a' && raw[0] <= L'z')) &&
                raw.find(L':', 2) == raw.npos && raw.find(L'\0') == raw.npos &&
                path == path.lexically_normal());
        const auto drive = path.root_path();
        const auto type = GetDriveTypeW(drive.c_str());
        require(type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_RAMDISK ||
                type == DRIVE_CDROM);
        auto hold = std::make_shared<Pins>();
        auto dir = drive;
        hold->open(dir, true);
        for (const auto &part : root.relative_path()) {
            require(!cancelled() && hold->handles.size() < 128 && !part.empty() && part != L".." &&
                    part != L".");
            dir /= part;
            hold->open(dir, true);
        }
        const auto sub = root / L"SUB";
        hold->open(clip, true);
        const auto orig = hold->open(path, false);
        std::optional<ThumbnailTimeline> sourceMeta;
        try {
            sourceMeta = parse(readMovie(orig, cancelled), cancelled);
        } catch (const UnsupportedColor &) {
            return {Route::UnsupportedSourceColor, {}};
        } catch (const Unsupported &) {
            // A camera sidecar can still positively identify Log when the video timeline is unsupported.
        }
        if (cancelled())
            return reject;
        std::optional<Material> sidecar;
        const auto xmlFile = clip / (stem + L"M01.XML");
        SetLastError(ERROR_SUCCESS);
        const auto attrs = GetFileAttributesW(xmlFile.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES) {
            const auto file = hold->open(xmlFile, false);
            LARGE_INTEGER size{};
            require(GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= 65536);
            std::vector<uint8_t> document(static_cast<size_t>(size.QuadPart));
            readAt(file, 0, document);
            sidecar = material(document);
        } else {
            require(GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND);
        }
        if (!sourceMeta)
            return sidecar && sidecar->unsafeColor ? ThumbnailProxyChoice{Route::UnsupportedSourceColor, {}}
                                                   : reject;
        const auto &a = *sourceMeta;
        if (sidecar) {
            require(a.umid == sidecar->id);
            if (sidecar->unsafeColor)
                return {Route::UnsupportedSourceColor, {}};
        }
        hold->open(sub, true);
        const auto candidate = sub / (stem + L"S03.MP4");
        const auto proxy = hold->open(candidate, false);
        const auto candidateMeta = thumbnailTimeline(readMovie(proxy, cancelled), cancelled);
        if (!candidateMeta)
            return reject;
        const auto &b = *candidateMeta;
        require(a.umid == b.umid && a.width == original.width && a.height == original.height &&
                a.gamma == original.gamma && a.gamma == b.gamma &&
                uint64_t(a.step) * b.scale == uint64_t(b.step) * a.scale && a.frames == b.frames &&
                b.width <= a.width && b.height <= a.height &&
                uint64_t(a.width) * b.height == uint64_t(b.width) * a.height);
        // Exactly one video track in the verified proxy; mpv assigns it video ID 1.
        return {Route::VerifiedProxy,
                ThumbnailProxy{{candidate.native(), 1, b.width, b.height, b.gamma}, std::move(hold)}};
    } catch (const Unsupported &) {
        return reject;
    } catch (const std::filesystem::filesystem_error &) {
        return reject;
    }
}
} // namespace lp
