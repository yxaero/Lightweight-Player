#include "direct_url.hpp"
#include "clipboard_address.hpp"
#include "direct_url_prefix.hpp"
#include "local_file.hpp"
#include "mp4_boxes.hpp"

#include <objbase.h>
#include <winhttp.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cwctype>
#include <limits>
#include <mutex>
#include <optional>
#include <thread>

namespace lp {
struct DirectUrlWriter {
    static std::shared_ptr<DirectUrlFile> create() {
        std::wstring dir(32768, L'\0');
        const DWORD length = GetTempPathW(static_cast<DWORD>(dir.size()), dir.data());
        if (!length || length >= dir.size())
            return {};
        dir.resize(length);
        if (!local::localDrivePath(dir))
            return {};
        for (size_t pos = 2; pos != dir.npos;) {
            pos = dir.find(L'\\', pos + 1);
            const auto attr = GetFileAttributesW(dir.substr(0, pos).c_str());
            if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY) ||
                (attr & mp4::unsuitable))
                return {};
        }
        GUID id{};
        wchar_t name[40]{};
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, name, 40))
            return {};
        auto path = std::filesystem::path(dir) / (std::wstring(L"LightweightPlayer-URL-") + name + L".mp4");
        auto lease = std::shared_ptr<DirectUrlFile>(new DirectUrlFile(path, INVALID_HANDLE_VALUE));
        lease->file_ = CreateFileW(
            path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        return lease->file_ == INVALID_HANDLE_VALUE ? nullptr : lease;
    }
    static HANDLE handle(const DirectUrlFile &file) { return file.file_; }
};
DirectUrlFile::~DirectUrlFile() {
    if (file_ != INVALID_HANDLE_VALUE)
        CloseHandle(file_);
}

namespace {
using namespace std::literals;
using Clock = std::chrono::steady_clock;
constexpr wchar_t invalid[] = L"Enter a direct HTTP or HTTPS MP4 address without credentials.";
constexpr wchar_t unsupported[] = L"This response is not a supported self-contained MP4 video.";
constexpr wchar_t failed[] = L"Could not download this MP4. Check the address and connection.";
constexpr wchar_t tlsFailure[] = L"Windows could not verify the server's secure connection.";
constexpr wchar_t timeout[] = L"The MP4 download timed out.";
constexpr wchar_t cancelled[] = L"Download canceled.";
constexpr wchar_t tooLarge[] = L"The MP4 exceeds the download size limit.";
constexpr wchar_t interrupted[] = L"The MP4 download was interrupted. Open the address to try again.";
constexpr wchar_t cannotResume[] = L"The server could not resume this MP4. Open the address to try again.";

struct Address {
    std::wstring host, resource;
    INTERNET_PORT port{};
    bool tls{};
};
bool equal(std::wstring_view a, std::wstring_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](wchar_t x, wchar_t y) {
               return (x >= L'A' && x <= L'Z' ? x - L'A' + L'a' : x) ==
                      (y >= L'A' && y <= L'Z' ? y - L'A' + L'a' : y);
           });
}
int hex(wchar_t ch) {
    if (ch >= L'0' && ch <= L'9')
        return ch - L'0';
    if (ch >= L'A' && ch <= L'F')
        return ch - L'A' + 10;
    if (ch >= L'a' && ch <= L'f')
        return ch - L'a' + 10;
    return -1;
}
bool validAuthority(std::wstring_view name) {
    std::wstring_view port;
    if (name.starts_with(L"[")) {
        const auto close = name.find(L']');
        if (close == name.npos || close > 46)
            return false;
        IN6_ADDR ip{};
        if (InetPtonW(AF_INET6, std::wstring(name.substr(1, close - 1)).c_str(), &ip) != 1)
            return false;
        if (close + 1 == name.size())
            return true;
        if (name[close + 1] != L':')
            return false;
        port = name.substr(close + 2);
    } else {
        const auto colon = name.find(L':');
        auto host = name.substr(0, colon);
        if (host.empty() || host.size() > 254)
            return false;
        if (host.back() == L'.')
            host.remove_suffix(1);
        if (host.empty() || host.back() == L'.')
            return false;
        while (!host.empty()) {
            const auto dot = host.find(L'.');
            const auto label = host.substr(0, dot);
            if (label.empty() || label.size() > 63 || label.front() == L'-' || label.back() == L'-' ||
                !std::all_of(label.begin(), label.end(), [](wchar_t c) {
                    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') ||
                           c == L'-';
                }))
                return false;
            if (dot == host.npos)
                break;
            host.remove_prefix(dot + 1);
        }
        if (colon == name.npos)
            return true;
        port = name.substr(colon + 1);
    }
    if (port.empty() || port.size() > 5)
        return false;
    unsigned number = 0;
    for (auto c : port) {
        if (c < L'0' || c > L'9')
            return false;
        number = number * 10 + static_cast<unsigned>(c - L'0');
    }
    return number && number <= 65535;
}
bool validUrlText(std::wstring_view url, size_t path, std::wstring *decodedPath) {
    const auto query = url.find(L'?');
    for (size_t i = 0; i < url.size(); ++i) {
        wchar_t c = url[i];
        // Invisible characters copied from web or chat text would reach the server as raw UTF-8.
        if (c <= 32 || (c >= 127 && c <= 159) || c == L'\u2028' || c == L'\u2029' || c == L'\\' ||
            c == L'#' || ui::invisibleAddressCharacter(c))
            return false;
        const auto here = i;
        if (c == L'%') {
            if (i + 2 >= url.size() || hex(url[i + 1]) < 0 || hex(url[i + 2]) < 0)
                return false;
            c = static_cast<wchar_t>(16 * hex(url[i + 1]) + hex(url[i + 2]));
            if (c < 32 || c == 127 || c == L'\\')
                return false;
            i += 2;
        }
        if (decodedPath && here >= path && here < query)
            decodedPath->push_back(c);
    }
    return true;
}
std::optional<Address> parse(std::wstring_view url) {
    if (url.empty() || url.size() > 8192)
        return {};
    const auto scheme = url.find(L"://");
    if (scheme == url.npos ||
        (!equal(url.substr(0, scheme), L"http") && !equal(url.substr(0, scheme), L"https")))
        return {};
    const auto start = scheme + 3;
    const auto path = url.find_first_of(L"/?", start);
    const auto authority = url.substr(start, path == url.npos ? url.npos : path - start);
    std::wstring decodedPath;
    if (!validAuthority(authority) || !validUrlText(url, path, &decodedPath))
        return {};
    const auto dot = decodedPath.find_last_of(L'.');
    if (dot != decodedPath.npos) {
        const auto ext = std::wstring_view(decodedPath).substr(dot);
        for (auto excluded : {L".html", L".htm", L".xhtml", L".m3u8", L".m3u", L".mpd", L".pls", L".xspf",
                              L".asx", L".ism", L".ismc", L".xml", L".json"})
            if (equal(ext, excluded))
                return {};
    }
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = parts.dwUserNameLength =
        parts.dwPasswordLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(url.data(), static_cast<DWORD>(url.size()), 0, &parts) || !parts.dwHostNameLength ||
        !parts.nPort || parts.dwUserNameLength || parts.dwPasswordLength ||
        (parts.nScheme != INTERNET_SCHEME_HTTP && parts.nScheme != INTERNET_SCHEME_HTTPS))
        return {};
    Address address{std::wstring(parts.lpszHostName, parts.dwHostNameLength), L"/", parts.nPort,
                    parts.nScheme == INTERNET_SCHEME_HTTPS};
    if (parts.dwUrlPathLength)
        address.resource.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
    if (parts.dwExtraInfoLength)
        address.resource.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    return address;
}

void checkMetadata(mp4::Reader &reader, mp4::Bytes body) {
    using namespace mp4;
    for (auto udta : reader.children(body)) {
        require(udta.type == tag("meta") && integer(udta.body, 0) == 0);
        for (auto meta : reader.children(udta.body, 4)) {
            if (meta.type == tag("hdlr"))
                continue;
            require(meta.type == tag("ilst"));
            for (auto item : reader.children(meta.body))
                for (auto field : reader.children(item.body))
                    require(field.type == tag("data") || field.type == tag("name") ||
                            field.type == tag("mean"));
        }
    }
}
bool mp4Brand(uint32_t brand) {
    using mp4::tag;
    constexpr std::array brands{tag("isom"), tag("iso2"), tag("iso3"), tag("iso4"), tag("iso5"), tag("iso6"),
                                tag("iso7"), tag("iso8"), tag("iso9"), tag("mp41"), tag("mp42"), tag("avc1"),
                                tag("hvc1"), tag("hev1"), tag("av01"), tag("M4V "), tag("MSNV")};
    return std::find(brands.begin(), brands.end(), brand) != brands.end();
}
bool selfContained(HANDLE file, const std::function<bool()> &stop, uint64_t declared = 0,
                   std::vector<uint8_t> *admittedMovie = nullptr) {
    using namespace mp4;
    try {
        LARGE_INTEGER size{};
        require(GetFileSizeEx(file, &size) && size.QuadPart >= 24);
        const auto stored = static_cast<uint64_t>(size.QuadPart);
        const auto total = declared ? declared : stored;
        require(stored <= total);
        std::vector<uint8_t> movie;
        std::vector<std::pair<uint64_t, uint64_t>> payloads;
        uint64_t payloadBytes = 0;
        bool ftyp = false;
        unsigned count = 0;
        for (uint64_t at = 0; at < total;) {
            require(++count <= 128 && !stop() && at <= stored && stored - at >= 8);
            std::array<uint8_t, 8> h{};
            readAt(file, at, h);
            const auto type = integer(h, 4);
            uint64_t length = integer(h, 0), header = 8;
            if (length == 1) {
                require(stored - at >= 16);
                readAt(file, at + 8, h);
                header = 16;
                length = (uint64_t(integer(h, 0)) << 32) | integer(h, 4);
            } else if (length == 0) {
                length = total - at;
            }
            require(length >= header && length <= total - at);
            require(length <= stored - at || (declared && type == tag("mdat") && at + length == total));
            if (type == tag("ftyp")) {
                require(!ftyp && !at && length >= header + 8 && length <= 4096);
                const size_t bytes = static_cast<size_t>(length - header);
                require(bytes % 4 == 0);
                std::array<uint8_t, 4096> brands{};
                readAt(file, header, std::span(brands).first(bytes));
                ftyp = mp4Brand(integer(brands, 0));
                // The second word is the minor version. Remaining words are compatible brands.
                for (size_t i = 8; !ftyp && i < bytes; i += 4)
                    ftyp = mp4Brand(integer(brands, i));
                require(ftyp);
            } else if (type == tag("mdat")) {
                require(length > header);
                if (declared)
                    require(!movie.empty() && payloads.empty() && at + length == total);
                payloads.emplace_back(at + header, at + length);
                payloadBytes += length - header;
            } else if (type == tag("moov")) {
                require(movie.empty() && length > header && length - header <= maxMoov);
                movie.resize(static_cast<size_t>(length - header));
                readAt(file, at + header, movie);
            } else
                require(type == tag("free") || type == tag("wide") || type == tag("skip"));
            at += length;
        }
        require(ftyp && payloadBytes && !movie.empty());
        Reader reader{stop};
        const auto moov = reader.children(movie);
        require(one(moov, tag("mvhd")).body.size() >= 100);
        bool video = false;
        uint64_t sampleBytes = 0;
        for (const auto &box : moov) {
            if (box.type != tag("trak")) {
                require(box.type == tag("mvhd") || box.type == tag("udta") || box.type == tag("free"));
                if (box.type == tag("udta"))
                    checkMetadata(reader, box.body);
                continue;
            }
            auto trak = reader.children(box.body);
            require(one(trak, tag("tkhd")).body.size() >= 84);
            for (auto child : trak) {
                require(child.type == tag("tkhd") || child.type == tag("mdia") || child.type == tag("edts") ||
                        child.type == tag("udta"));
                if (child.type == tag("udta"))
                    checkMetadata(reader, child.body);
                if (child.type == tag("edts"))
                    for (auto edit : reader.children(child.body))
                        require(edit.type == tag("elst"));
            }
            auto mdia = reader.children(one(trak, tag("mdia")).body);
            require(one(mdia, tag("mdhd")).body.size() >= 24);
            for (auto child : mdia)
                require(child.type == tag("mdhd") || child.type == tag("hdlr") || child.type == tag("minf") ||
                        child.type == tag("elng"));
            const auto handler = integer(one(mdia, tag("hdlr")).body, 8);
            require(handler == tag("vide") || handler == tag("soun") || handler == tag("subt") ||
                    handler == tag("sbtl") || handler == tag("text"));
            video |= handler == tag("vide");
            const auto minf = reader.children(one(mdia, tag("minf")).body);
            for (auto child : minf)
                require(child.type == tag("dinf") || child.type == tag("stbl") || child.type == tag("vmhd") ||
                        child.type == tag("smhd") || child.type == tag("nmhd") || child.type == tag("hdlr"));
            const auto dinf = reader.children(one(minf, tag("dinf")).body);
            require(dinf.size() == 1);
            auto refs = one(dinf, tag("dref")).body;
            require(integer(refs, 0) == 0 && integer(refs, 4) == 1);
            const auto ref = reader.children(refs, 8);
            require(ref.size() == 1 && ref[0].type == tag("url ") && ref[0].body.size() == 4 &&
                    integer(ref[0].body, 0) == 1);
            const auto stbl = reader.children(one(minf, tag("stbl")).body);
            for (auto child : stbl)
                require(child.type == tag("stsd") || child.type == tag("stts") || child.type == tag("stsc") ||
                        child.type == tag("stco") || child.type == tag("co64") || child.type == tag("stsz") ||
                        child.type == tag("stss") || child.type == tag("ctts") || child.type == tag("sdtp") ||
                        child.type == tag("sgpd") || child.type == tag("sbgp") || child.type == tag("cslg"));
            auto stsd = one(stbl, tag("stsd")).body;
            const auto entries = reader.children(stsd, 8);
            require(!entries.empty() && entries.size() <= 16 && integer(stsd, 4) == entries.size());
            for (auto entry : entries)
                require(integer(entry.body, 6, 2) == 1 && entry.type != tag("encv") &&
                        entry.type != tag("enca"));
            auto sizes = one(stbl, tag("stsz")).body;
            const auto fixed = integer(sizes, 4), samples = integer(sizes, 8);
            require(samples && samples <= 1000000 &&
                    sizes.size() == 12 + (fixed ? 0 : uint64_t(samples) * 4));
            if (fixed) {
                sampleBytes += uint64_t(fixed) * samples;
            } else {
                for (unsigned i = 0; i < samples; ++i) {
                    if (i % 4096 == 0)
                        require(!stop());
                    sampleBytes += integer(sizes, 12 + size_t(i) * 4);
                }
            }
            require(sampleBytes <= payloadBytes);
            auto offsets = one(stbl, tag("stco"), false);
            const auto wide = one(stbl, tag("co64"), false);
            require(bool(offsets.type) != bool(wide.type));
            if (wide.type)
                offsets = wide;
            const size_t stride = wide.type ? 8 : 4;
            const auto chunks = integer(offsets.body, 4);
            require(chunks && offsets.body.size() == 8 + uint64_t(chunks) * stride);
            auto mapping = one(stbl, tag("stsc")).body;
            const auto rows = integer(mapping, 4);
            require(rows > 0 && rows <= chunks && mapping.size() == 8 + uint64_t(rows) * 12 &&
                    integer(mapping, 8) == 1 && one(stbl, tag("stts")).body.size() >= 16);
            unsigned row = 0, sample = 0;
            for (unsigned i = 0; i < chunks; ++i) {
                if (i % 4096 == 0)
                    require(!stop());
                auto at = 8 + size_t(i) * stride;
                if (wide.type)
                    require(integer(offsets.body, at) == 0);
                const auto offset = integer(offsets.body, at + stride - 4);
                const uint64_t first = i + 1;
                if (row + 1 < rows && integer(mapping, 8 + size_t(row + 1) * 12) == first)
                    ++row;
                const auto count = integer(mapping, 12 + size_t(row) * 12);
                const auto description = integer(mapping, 16 + size_t(row) * 12);
                require(count && count <= samples - sample && description && description <= entries.size());
                uint64_t bytes = uint64_t(fixed) * count;
                if (!fixed)
                    for (unsigned j = 0; j < count; ++j) {
                        if (j % 4096 == 0)
                            require(!stop());
                        bytes += integer(sizes, 12 + size_t(sample + j) * 4);
                    }
                sample += count;
                require(std::any_of(payloads.begin(), payloads.end(), [&](const auto &range) {
                    return range.first <= offset && offset < range.second && bytes <= range.second - offset;
                }));
            }
            require(sample == samples && row + 1 == rows);
        }
        require(video && sampleBytes != 0 && !stop());
        if (admittedMovie)
            *admittedMovie = std::move(movie);
        return true;
    } catch (const Unsupported &) {
        return false;
    }
}

struct Http {
    HINTERNET value{};
    explicit Http(HINTERNET handle) : value(handle) {}
    ~Http() {
        if (value)
            WinHttpCloseHandle(value);
    }
    Http(const Http &) = delete;
    Http &operator=(const Http &) = delete;
};
struct Io {
    local::Handle event{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    std::array<unsigned char, 65536> buffer{};
    std::atomic<DWORD> status{}, count{}, error{};
};
void CALLBACK completed(HINTERNET, DWORD_PTR opaque, DWORD status, LPVOID info, DWORD size) {
    if (!opaque)
        return;
    auto *holder = reinterpret_cast<std::shared_ptr<Io> *>(opaque);
    if (status == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) {
        delete holder;
        return;
    }
    const auto io = *holder;
    if (status == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR && info && size == sizeof(WINHTTP_ASYNC_RESULT))
        io->error.store(static_cast<const WINHTTP_ASYNC_RESULT *>(info)->dwError);
    io->count.store(size);
    io->status.store(status);
    SetEvent(io->event.get());
}
bool setOption(HINTERNET h, DWORD option, DWORD value) {
    return WinHttpSetOption(h, option, &value, sizeof(value)) != FALSE;
}
// A missing header is an empty string. Ambiguous, oversized or unreadable fields have no value.
std::optional<std::wstring> singleHeader(HINTERNET request, DWORD type) {
    std::array<wchar_t, 256> value{};
    DWORD bytes = sizeof(value), index = 0;
    if (!WinHttpQueryHeaders(request, type, WINHTTP_HEADER_NAME_BY_INDEX, value.data(), &bytes, &index)) {
        if (GetLastError() == ERROR_WINHTTP_HEADER_NOT_FOUND)
            return std::wstring{};
        return std::nullopt;
    }
    wchar_t other{};
    DWORD nextSize = sizeof(other);
    if (WinHttpQueryHeaders(request, type, WINHTTP_HEADER_NAME_BY_INDEX, &other, &nextSize, &index) ||
        GetLastError() != ERROR_WINHTTP_HEADER_NOT_FOUND)
        return std::nullopt;
    return std::wstring(value.data(), bytes / sizeof(wchar_t));
}
std::wstring header(HINTERNET request, DWORD type) {
    auto value = singleHeader(request, type);
    if (!value)
        throw unsupported;
    return std::move(*value);
}
std::optional<uint64_t> decimal(std::wstring_view text) {
    if (text.empty())
        return std::nullopt;
    uint64_t value = 0;
    for (const wchar_t c : text) {
        if (c < L'0' || c > L'9')
            return std::nullopt;
        const auto digit = static_cast<unsigned>(c - L'0');
        if (value > (std::numeric_limits<uint64_t>::max() - digit) / 10)
            return std::nullopt;
        value = 10 * value + digit;
    }
    return value;
}
struct Deadline {
    Clock::time_point end;
    HANDLE abort;
    DWORD remaining() const {
        if (WaitForSingleObject(abort, 0) == WAIT_OBJECT_0)
            throw cancelled;
        const auto time = std::chrono::ceil<std::chrono::milliseconds>(end - Clock::now()).count();
        if (time <= 0)
            throw timeout;
        return static_cast<DWORD>(time);
    }
    void backoff(DWORD delay) const {
        const auto status = WaitForSingleObject(abort, std::min(delay, remaining()));
        remaining();
        if (status != WAIT_TIMEOUT)
            throw failed;
    }
};
struct HttpError {
    DWORD code;
};
struct Request {
    const Deadline &deadline;
    std::shared_ptr<Io> io = std::make_shared<Io>();
    Http handle;
    Request(HINTERNET connection, const Address &address, const Deadline &limit)
        : deadline(limit), handle(open(connection, address)) {
        const auto h = handle.value;
        if (!h ||
            !setOption(h, WINHTTP_OPTION_DISABLE_FEATURE,
                       WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION | WINHTTP_DISABLE_REDIRECTS |
                           WINHTTP_DISABLE_KEEP_ALIVE) ||
            !setOption(h, WINHTTP_OPTION_AUTOLOGON_POLICY, WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH) ||
            !setOption(h, WINHTTP_OPTION_REDIRECT_POLICY, WINHTTP_OPTION_REDIRECT_POLICY_NEVER) ||
            !setOption(h, WINHTTP_OPTION_MAX_RESPONSE_HEADER_SIZE, 32768))
            throw failed;
        auto token = std::make_unique<std::shared_ptr<Io>>(io);
        context = reinterpret_cast<DWORD_PTR>(token.get());
        constexpr DWORD events =
            WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE | WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE |
            WINHTTP_CALLBACK_STATUS_READ_COMPLETE | WINHTTP_CALLBACK_STATUS_REQUEST_ERROR |
            WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING;
        if (!io->event || !WinHttpSetOption(h, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof(context)) ||
            WinHttpSetStatusCallback(h, completed, events, 0) == WINHTTP_INVALID_STATUS_CALLBACK)
            throw failed;
        token.release(); // HANDLE_CLOSING releases this request's context and any pending read buffer.
    }
    DWORD get(const std::wstring &headers) const {
        deadline.remaining();
        wait(WinHttpSendRequest(handle.value, headers.c_str(), static_cast<DWORD>(headers.size()),
                                WINHTTP_NO_REQUEST_DATA, 0, 0, context),
             WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE);
        wait(WinHttpReceiveResponse(handle.value, nullptr), WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE);
        DWORD status{}, bytes = sizeof(status);
        if (!WinHttpQueryHeaders(handle.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &bytes, WINHTTP_NO_HEADER_INDEX))
            throw failed;
        return status;
    }
    DWORD read(DWORD size) const {
        wait(WinHttpReadData(handle.value, io->buffer.data(), size, nullptr),
             WINHTTP_CALLBACK_STATUS_READ_COMPLETE);
        return io->count.load();
    }

  private:
    DWORD_PTR context{};
    static HINTERNET open(HINTERNET connection, const Address &address) {
        const wchar_t *types[]{L"video/mp4", L"application/mp4", L"application/octet-stream", nullptr};
        return WinHttpOpenRequest(connection, L"GET", address.resource.c_str(), nullptr, WINHTTP_NO_REFERER,
                                  types, WINHTTP_FLAG_REFRESH | (address.tls ? WINHTTP_FLAG_SECURE : 0));
    }
    void wait(BOOL started, DWORD expected) const {
        if (!started)
            throw HttpError{GetLastError()};
        HANDLE handles[]{deadline.abort, io->event.get()};
        // The kernel wait and the monotonic deadline can land on opposite sides of a clock tick.
        // Recheck the absolute deadline before classifying a wait timeout as a transport error.
        DWORD signaled;
        do {
            signaled = WaitForMultipleObjects(2, handles, FALSE, deadline.remaining());
        } while (signaled == WAIT_TIMEOUT);
        deadline.remaining();
        if (signaled == WAIT_OBJECT_0 + 1 && io->status.load() == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR)
            throw HttpError{io->error.load()};
        if (signaled != WAIT_OBJECT_0 + 1 || io->status.load() != expected)
            throw failed;
    }
};
void checkStatus(DWORD status, bool resumed) {
    if (status >= 300 && status < 400)
        throw L"Redirects are not followed. Enter the final direct MP4 address.";
    if (status == 403 || status == 401 || status == 407)
        throw L"The server denied this request. Choose a directly accessible MP4.";
    if (status == 404)
        throw L"The server could not find this MP4.";
    if (resumed && status != 206)
        throw cannotResume;
    if (!resumed && status != 200)
        throw failed;
}
std::optional<uint64_t> contentLength(HINTERNET request, uint64_t limit) {
    auto mime = header(request, WINHTTP_QUERY_CONTENT_TYPE);
    mime.resize(mime.find(L';') == mime.npos ? mime.size() : mime.find(L';'));
    if (!mime.empty() && !equal(mime, L"video/mp4") && !equal(mime, L"video/x-m4v") &&
        !equal(mime, L"application/mp4") && !equal(mime, L"application/octet-stream") &&
        !equal(mime, L"binary/octet-stream"))
        throw unsupported;
    const auto encoding = header(request, WINHTTP_QUERY_CONTENT_ENCODING);
    if (!encoding.empty() && !equal(encoding, L"identity"))
        throw unsupported;
    const auto raw = header(request, WINHTTP_QUERY_CONTENT_LENGTH);
    const auto transferEncoding = header(request, WINHTTP_QUERY_TRANSFER_ENCODING);
    if (!transferEncoding.empty() && (!raw.empty() || !equal(transferEncoding, L"chunked")))
        throw unsupported;
    if (raw.empty())
        return std::nullopt;
    const auto length = decimal(raw);
    if (!length || !*length)
        throw unsupported;
    if (*length > limit)
        throw tooLarge;
    return length;
}
bool supportsByteRanges(std::wstring_view units) {
    bool bytes = false;
    for (;;) {
        const auto comma = units.find(L',');
        auto unit = units.substr(0, comma);
        const auto first = unit.find_first_not_of(L" \t");
        if (first == unit.npos)
            return false;
        unit = unit.substr(first, unit.find_last_not_of(L" \t") - first + 1);
        if (equal(unit, L"none") || !std::all_of(unit.begin(), unit.end(), [](wchar_t c) {
                constexpr std::wstring_view punctuation = L"!#$%&'*+-.^_`|~";
                return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
                       punctuation.find(c) != punctuation.npos;
            }))
            return false;
        bytes |= equal(unit, L"bytes");
        if (comma == units.npos)
            return bytes;
        units.remove_prefix(comma + 1);
    }
}
struct EarlyPlayback {
    std::function<void(DirectUrlPreview)> publish;
    uint64_t next{8};
    std::optional<direct_prefix::Plan> plan;

    void consider(HANDLE source, uint64_t received, uint64_t total, const std::function<bool()> &stop) {
        if (!publish || received < next || received >= total)
            return;
        try {
            if (!plan) {
                const auto bounds = direct_prefix::locate(source, received, total, stop);
                next = bounds.next;
                if (bounds.payload) {
                    std::vector<uint8_t> movie;
                    mp4::require(selfContained(source, stop, total, &movie));
                    plan = direct_prefix::prepare(movie, bounds.payload, total, stop);
                    next = plan->offset + plan->bytes;
                }
            }
            if (plan && received >= next) {
                auto prefix = DirectUrlWriter::create();
                mp4::require(bool(prefix));
                const HANDLE dest = DirectUrlWriter::handle(*prefix);
                direct_prefix::write(*plan, source, dest, stop);
                mp4::require(selfContained(dest, stop));
                publish({std::move(prefix), plan->duration, plan->lastFrame, plan->totalDuration});
                publish = {};
                plan.reset();
            }
        } catch (const mp4::Unsupported &) {
            publish = {};
            plan.reset();
        } catch (const std::bad_alloc &) {
            publish = {};
            plan.reset();
        }
        // Admission, header reads and prefix copies seek this worker's staging handle.
        // Restore the exact committed boundary before any subsequent network write or resume.
        LARGE_INTEGER end{};
        end.QuadPart = static_cast<int64_t>(received);
        if (!SetFilePointerEx(source, end, nullptr, FILE_BEGIN))
            throw L"Could not store the temporary MP4.";
    }
};
DirectUrlResult download(const std::wstring &url, DirectUrlLimits limits, HANDLE abort, HANDLE recovering,
                         EarlyPlayback &early) {
    limits.bytes = std::clamp<uint64_t>(limits.bytes, 1, DirectUrlLimits{}.bytes);
    limits.time = std::clamp(limits.time, 1ms, DirectUrlLimits{}.time);
    const Deadline deadline{Clock::now() + limits.time, abort};
    const auto address = parse(url);
    if (!address)
        throw invalid;
    deadline.remaining();
    Http session(WinHttpOpen(L"Lightweight Player", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                             WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC));
    if (!session.value)
        throw failed;
    const int milliseconds = static_cast<int>(limits.time.count());
    if (!WinHttpSetTimeouts(session.value, milliseconds, milliseconds, milliseconds, milliseconds))
        throw failed;
    Http connection(WinHttpConnect(session.value, address->host.c_str(), address->port, 0));
    if (!connection.value)
        throw failed;
    constexpr std::array<DWORD, 2> backoffMs{350, 700};
    std::shared_ptr<DirectUrlFile> file;
    std::optional<uint64_t> length;
    std::wstring validator;
    uint64_t accepted = 0;
    for (size_t attempt = 0;; ++attempt) {
        std::wstring headers =
            L"Cache-Control: no-store\r\nPragma: no-cache\r\nAccept-Encoding: identity\r\n";
        const auto offset = accepted;
        if (attempt) {
            if (attempt == 1 && recovering)
                SetEvent(recovering);
            deadline.backoff(backoffMs[attempt - 1]);
            headers += L"Range: bytes=" + std::to_wstring(offset) + L"-\r\nIf-Range: " + validator + L"\r\n";
        }
        Request request(connection.value, *address, deadline);
        const auto h = request.handle.value;
        checkStatus(request.get(headers), attempt != 0);
        const auto declared = contentLength(h, limits.bytes);
        const auto tag = singleHeader(h, WINHTTP_QUERY_ETAG);
        if (!attempt) {
            length = declared;
            const auto ranges = singleHeader(h, WINHTTP_QUERY_ACCEPT_RANGES);
            if (length && ranges && supportsByteRanges(*ranges) && tag && strongDirectUrlEtag(*tag))
                validator = *tag;
            file = DirectUrlWriter::create();
            if (!file)
                throw L"Could not create a local temporary download.";
        } else if (!tag || *tag != validator ||
                   !matchesDirectUrlRange(header(h, WINHTTP_QUERY_CONTENT_RANGE), offset, *length) ||
                   (declared && *declared != *length - offset)) {
            throw cannotResume;
        }
        const auto bound = length.value_or(limits.bytes);
        bool disconnected = false;
        for (;;) {
            uint64_t wanted = std::min<uint64_t>(request.io->buffer.size(), bound - accepted + 1);
            // WinHTTP can wait to fill a read while the origin holds the tail. Ask only for the
            // bytes still needed for the next header or for the final sample in the playable prefix.
            if (length && early.publish && early.next > accepted)
                wanted = std::min(wanted, early.next - accepted);
            const DWORD size = static_cast<DWORD>(wanted);
            DWORD bytes{};
            try {
                bytes = request.read(size);
            } catch (HttpError error) {
                if (error.code != ERROR_WINHTTP_CONNECTION_ERROR && error.code != ERROR_HANDLE_EOF)
                    throw;
                disconnected = true;
                break;
            }
            if (!bytes)
                break;
            if (bytes > size || bytes > bound - accepted)
                throw(bound == limits.bytes ? tooLarge : unsupported);
            DWORD written{};
            if (!WriteFile(DirectUrlWriter::handle(*file), request.io->buffer.data(), bytes, &written,
                           nullptr) ||
                written != bytes)
                throw L"Could not store the temporary MP4.";
            accepted += written;
            if (length && early.publish)
                early.consider(DirectUrlWriter::handle(*file), accepted, *length, [&] {
                    deadline.remaining();
                    return false;
                });
        }
        deadline.remaining();
        if (!disconnected && (!length || accepted == *length))
            break;
        if (!length || accepted >= *length || accepted == offset || validator.empty() ||
            attempt == backoffMs.size())
            throw interrupted;
        // Only bytes already written to this file are retained. Closing this request discards its
        // callback context and unread transport bytes before a validated suffix can be appended.
    }
    if (!accepted || !selfContainedDirectMp4(DirectUrlWriter::handle(*file), [&] {
            deadline.remaining();
            return false;
        }))
        throw unsupported;
    deadline.remaining();
    return {std::move(file), {}};
}
} // namespace

bool validDirectUrl(std::wstring_view url) { return parse(url).has_value(); }
bool validRtmpUrl(std::wstring_view url) {
    if (url.size() > 8192)
        return false;
    const auto scheme = url.find(L"://");
    if (scheme == url.npos ||
        (!equal(url.substr(0, scheme), L"rtmp") && !equal(url.substr(0, scheme), L"rtmps")))
        return false;
    const auto start = scheme + 3;
    const auto path = url.find_first_of(L"/?", start);
    if (path == url.npos || url[path] != L'/' || path + 1 == url.size() || url[path + 1] == L'?' ||
        !validAuthority(url.substr(start, path - start)) || !validUrlText(url, path, nullptr))
        return false;
    // The pinned FFmpeg RTMP handler keeps the playpath and the connect tcUrl
    // (scheme://host:port/app, where app may carry a signed query) in 1024-byte buffers that include
    // the terminator. Bound the whole address plus an explicit ":65535" port it may add, so neither
    // can be truncated and a token is never sent cut short.
    constexpr int addedPort = 6;
    const int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, url.data(),
                                          static_cast<int>(url.size()), nullptr, 0, nullptr, nullptr);
    return bytes > 0 && bytes + addedPort < 1024;
}
bool strongDirectUrlEtag(std::wstring_view value) {
    if (value.size() < 2 || value.size() > 254 || value.front() != L'"' || value.back() != L'"')
        return false;
    return std::all_of(value.begin() + 1, value.end() - 1,
                       [](wchar_t c) { return c == L'!' || (c >= L'#' && c <= L'~'); });
}
bool matchesDirectUrlRange(std::wstring_view value, uint64_t offset, uint64_t total) {
    if (offset >= total || !equal(value.substr(0, 6), L"bytes "))
        return false;
    value.remove_prefix(6);
    const auto dash = value.find(L'-'), slash = value.find(L'/');
    if (dash == value.npos || slash == value.npos || slash <= dash)
        return false;
    return decimal(value.substr(0, dash)) == offset &&
           decimal(value.substr(dash + 1, slash - dash - 1)) == total - 1 &&
           decimal(value.substr(slash + 1)) == total;
}
bool selfContainedDirectMp4(HANDLE file, const std::function<bool()> &cancelled) {
    return selfContained(file, cancelled);
}

struct DirectUrlFetch::Impl {
    local::Handle abort{CreateEventW(nullptr, TRUE, FALSE, nullptr)},
        done{CreateEventW(nullptr, TRUE, FALSE, nullptr)},
        recovering{CreateEventW(nullptr, FALSE, FALSE, nullptr)}, previewReady;
    std::mutex mutex;
    DirectUrlResult result;
    DirectUrlPreview preview;
    std::thread worker;
};
DirectUrlFetch::DirectUrlFetch(std::wstring url, DirectUrlLimits limits, bool earlyPlayback)
    : impl_(std::make_unique<Impl>()) {
    auto *p = impl_.get();
    if (earlyPlayback)
        p->previewReady = local::Handle(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    if (!p->abort || !p->done) {
        p->result.error = failed;
        if (p->done)
            SetEvent(p->done.get());
        return;
    }
    try {
        p->worker = std::thread([p, address = std::move(url), limits] {
            DirectUrlResult outcome;
            try {
                EarlyPlayback early;
                if (p->previewReady)
                    early.publish = [p](DirectUrlPreview preview) {
                        std::lock_guard lock(p->mutex);
                        p->preview = std::move(preview);
                        SetEvent(p->previewReady.get());
                    };
                outcome = download(address, limits, p->abort.get(), p->recovering.get(), early);
            } catch (HttpError error) {
                outcome.error = error.code == ERROR_WINHTTP_SECURE_FAILURE ? tlsFailure
                                : error.code == ERROR_WINHTTP_TIMEOUT      ? timeout
                                                                           : failed;
            } catch (const wchar_t *reason) {
                outcome.error = reason;
            } catch (...) {
                outcome.error = failed;
            }
            {
                std::lock_guard lock(p->mutex);
                p->result = std::move(outcome);
            }
            SetEvent(p->done.get());
        });
    } catch (...) {
        p->result.error = failed;
        SetEvent(p->done.get());
    }
}
DirectUrlFetch::~DirectUrlFetch() {
    cancel();
    if (impl_->worker.joinable())
        impl_->worker.join();
}
HANDLE DirectUrlFetch::event() const { return impl_->done.get(); }
HANDLE DirectUrlFetch::recoveryEvent() const { return impl_->recovering.get(); }
HANDLE DirectUrlFetch::previewEvent() const { return impl_->previewReady.get(); }
DirectUrlPreview DirectUrlFetch::takePreview() {
    std::lock_guard lock(impl_->mutex);
    return std::exchange(impl_->preview, {});
}
void DirectUrlFetch::cancel() noexcept { SetEvent(impl_->abort.get()); }
DirectUrlResult DirectUrlFetch::take() {
    if (impl_->done && WaitForSingleObject(impl_->done.get(), 0) != WAIT_OBJECT_0)
        return {};
    std::lock_guard lock(impl_->mutex);
    return std::move(impl_->result);
}
} // namespace lp
