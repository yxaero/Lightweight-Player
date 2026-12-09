#include "direct_url_test_loopback.hpp"
#include "player/direct_url.hpp"
#include "player/direct_url_prefix.hpp"
#include "player/local_file.hpp"
#include <winsock2.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>
#include <vector>

void checkDirectUrlRecovery(const std::vector<unsigned char> &base);
void varyDirectUrlRecoveryFields(unsigned seconds);

namespace {
using namespace std::chrono_literals;
using Bytes = std::vector<unsigned char>;
void require(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
void put(Bytes &b, size_t index, unsigned value) {
    for (size_t i = 0; i < 4; ++i)
        b.at(index + i) = static_cast<unsigned char>(value >> (24 - i * 8));
}
Bytes atoms(std::initializer_list<Bytes> boxes) {
    Bytes bytes;
    for (const auto &box : boxes)
        bytes.insert(bytes.end(), box.begin(), box.end());
    return bytes;
}
Bytes box(const char (&name)[5], Bytes payload) {
    Bytes out(8);
    put(out, 0, static_cast<unsigned>(payload.size() + 8));
    std::copy_n(name, 4, out.begin() + 4);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}
Bytes words(std::initializer_list<unsigned> values) {
    Bytes out(values.size() * 4);
    size_t pos = 0;
    for (auto n : values) {
        put(out, pos, n);
        pos += 4;
    }
    return out;
}
Bytes fixture(bool contained = true) {
    const auto ftyp = box("ftyp", {'i', 's', 'o', 'm', 0, 0, 0, 1, 'i', 's', 'o', 'm'});
    const unsigned offset = static_cast<unsigned>(ftyp.size()) + 8;
    auto dref = box("dref", atoms({words({0, 1}), box("url ", words({contained ? 1u : 0u}))}));
    Bytes entry(78);
    entry[7] = 1;
    const auto stsd = box("stsd", atoms({words({0, 1}), box("avc1", entry)}));
    const auto stbl =
        box("stbl", atoms({stsd, box("stts", words({0, 1, 1, 1})), box("stsz", words({0, 4, 1})),
                           box("stsc", words({0, 1, 1, 1, 1})), box("stco", words({0, 1, offset}))}));
    Bytes handler(24);
    std::copy_n("vide", 4, handler.begin() + 8);
    const auto mdia = box("mdia", atoms({box("mdhd", Bytes(24)), box("hdlr", handler),
                                         box("minf", atoms({box("dinf", dref), stbl}))}));
    return atoms(
        {ftyp, box("mdat", {0, 1, 2, 3}),
         box("moov", atoms({box("mvhd", Bytes(100)), box("trak", atoms({box("tkhd", Bytes(84)), mdia}))}))});
}
size_t field(const Bytes &b, const char (&tag)[5]) {
    auto at = std::search(b.begin(), b.end(), tag, tag + 4);
    require(at != b.end(), "missing generated atom");
    return static_cast<size_t>(at - b.begin()) + 4;
}
Bytes progressiveFixture() {
    Bytes mvhd(100), tkhd(84), mdhd(24), hdlr(24), avc(78);
    put(mvhd, 12, 1000);
    put(mvhd, 16, 8000);
    put(tkhd, 0, 3);
    put(tkhd, 20, 8000);
    put(mdhd, 12, 1000);
    put(mdhd, 16, 8000);
    std::copy_n("vide", 4, hdlr.begin() + 8);
    avc[7] = 1;
    const auto dref = box("dref", atoms({words({0, 1}), box("url ", words({1}))}));
    const auto stsd = box(
        "stsd", atoms({words({0, 1}), box("avc1", atoms({avc, box("avcC", {1, 77, 0, 20, 255, 225, 0})}))}));
    const auto stbl =
        box("stbl", atoms({stsd, box("stts", words({0, 1, 80, 100})), box("stss", words({0, 3, 1, 21, 55})),
                           box("stsc", words({0, 1, 1, 40, 1})), box("stsz", words({0, 2048, 80})),
                           box("stco", words({0, 2, 0, 0}))}));
    const auto minf = box("minf", atoms({box("vmhd", Bytes(12)), box("dinf", dref), stbl}));
    const auto media = box("mdia", atoms({box("mdhd", mdhd), box("hdlr", hdlr), minf}));
    Bytes data(80 * 2048);
    for (size_t i = 0; i < data.size(); ++i)
        data[i] = static_cast<uint8_t>(i / 2048 + i % 19);
    auto movie =
        atoms({box("ftyp", words({0x69736f6d, 0})),
               box("moov", atoms({box("mvhd", mvhd), box("trak", atoms({box("tkhd", tkhd), media}))})),
               box("mdat", data)});
    const auto offsets = field(movie, "stco"), payload = field(movie, "mdat");
    put(movie, offsets + 8, static_cast<unsigned>(payload));
    put(movie, offsets + 12, static_cast<unsigned>(payload + 40 * 2048));
    return movie;
}
Bytes staged(const lp::DirectUrlFile &file) {
    lp::local::Handle reader(CreateFileW(file.path().c_str(), GENERIC_READ,
                                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                         OPEN_EXISTING, 0, nullptr));
    LARGE_INTEGER size{};
    require(reader && GetFileSizeEx(reader.get(), &size) && size.QuadPart > 0 &&
                size.QuadPart <= 64 * 1024 * 1024,
            "staged size");
    Bytes data(static_cast<size_t>(size.QuadPart));
    DWORD count{};
    require(ReadFile(reader.get(), data.data(), static_cast<DWORD>(data.size()), &count, nullptr) &&
                count == data.size(),
            "staged read");
    return data;
}
void prefixGate(const Bytes &movie, size_t cut, bool knownLength, bool enabled, bool preview, bool complete) {
    std::atomic_bool held{}, release{};
    direct_url_test::Loopback server([&](SOCKET peer, const std::string &, const std::atomic_bool &stopping) {
        std::string header = "HTTP/1.1 200 OK\r\nContent-Type: video/mp4\r\nConnection: close\r\n";
        if (knownLength)
            header += "Content-Length: " + std::to_string(movie.size()) + "\r\n";
        header += "\r\n";
        const auto *data = reinterpret_cast<const char *>(movie.data());
        if (!direct_url_test::writable(peer, header.data(), header.size()) ||
            !direct_url_test::writable(peer, data, cut))
            return;
        held = true;
        while (!release && !stopping)
            std::this_thread::sleep_for(2ms);
        if (!stopping)
            direct_url_test::writable(peer, data + cut, movie.size() - cut);
    });
    lp::DirectUrlFetch fetch(server.url(L"/prefix.mp4"), {}, enabled);
    for (int i = 0; !held && i < 1000; ++i)
        std::this_thread::sleep_for(2ms);
    require(held, "loopback never gated");
    if (enabled) {
        const auto event = WaitForSingleObject(fetch.previewEvent(), preview ? 2500 : 125);
        require(event == (preview ? WAIT_OBJECT_0 : WAIT_TIMEOUT), "wrong admission at held frontier");
    }
    auto result = fetch.takePreview();
    require(bool(result.file) == preview && WaitForSingleObject(fetch.event(), 0) == WAIT_TIMEOUT,
            "held result");
    if (preview) {
        require(result.lastFrame > 0 && result.lastFrame < result.duration && result.duration >= 3 &&
                    result.duration < result.totalDuration,
                "preview time boundaries");
        const auto data = staged(*result.file);
        const auto start = field(data, "mdat"), original = field(movie, "mdat");
        require(start < data.size() && data.size() - start <= cut - original &&
                    std::equal(data.begin() + start, data.end(), movie.begin() + original),
                "preview media mismatch");
    }
    release = true;
    require(WaitForSingleObject(fetch.event(), 4000) == WAIT_OBJECT_0, "gated completion");
    const auto full = fetch.take();
    require(bool(full.file) == complete && (!full.file || staged(*full.file) == movie),
            "final bytes or admission changed");
}
void checkPrefixBoundaries() {
    auto movie = progressiveFixture();
    const size_t payload = field(movie, "mdat"), needed = payload + 30 * 2048;
    prefixGate(movie, payload - 12, true, true, false, true);
    prefixGate(movie, needed - 1, true, true, false, true);
    prefixGate(movie, needed, true, true, true, true);
    prefixGate(movie, needed, false, true, false, true);
    prefixGate(movie, needed, true, false, false, true);
    auto trailing = movie;
    const auto extra = box("free", {0});
    trailing.insert(trailing.end(), extra.begin(), extra.end());
    prefixGate(trailing, needed, true, true, false, true);
    auto outOfBounds = movie;
    put(outOfBounds, field(movie, "stco") + 12, static_cast<unsigned>(movie.size()));
    prefixGate(outOfBounds, needed, true, true, false, false);
    put(movie, field(movie, "url "), 0);
    prefixGate(movie, needed, true, true, false, false);
}
bool admitPrefixCandidate(const Bytes &movie, uint64_t payload, uint64_t total, bool cancel) {
    try {
        const auto candidate = lp::direct_prefix::prepare(movie, payload, total, [&] { return cancel; });
        require(candidate.offset == payload && candidate.bytes && candidate.bytes <= total - payload &&
                    candidate.lastFrame < candidate.duration &&
                    candidate.duration < candidate.totalDuration &&
                    candidate.header.size() < lp::mp4::maxMoov + 4096,
                "prefix plan bounds");
        return true;
    } catch (const lp::mp4::Unsupported &) {
        return false;
    }
}
void varyPrefix(unsigned seconds) {
    auto source = progressiveFixture();
    const auto payload = field(source, "mdat"), start = field(source, "moov");
    const Bytes base(source.begin() + start, source.begin() + payload - 8);
    const auto mvhd = field(base, "mvhd"), tkhd = field(base, "tkhd"), mdhd = field(base, "mdhd");
    const auto stts = field(base, "stts"), stss = field(base, "stss"), stco = field(base, "stco");
    const auto avc1 = field(base, "avc1");
    std::mt19937 random(84127);
    uint64_t tries = 0, admitted = 0;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    do {
        auto movie = base;
        auto total = source.size();
        const auto variant = tries % 11;
        if (variant == 1) {
            const auto step = 70u + random() % 100;
            put(movie, mvhd + 16, step * 80);
            put(movie, tkhd + 20, step * 80);
            put(movie, mdhd + 16, step * 80);
            put(movie, stts + 12, step);
        } else if (variant == 2)
            movie.resize(random() % movie.size());
        else if (variant == 3)
            put(movie, stts + 8, 81u + random() % 1000000);
        else if (variant == 4)
            put(movie, stss + 12, random() % 2);
        else if (variant == 5)
            put(movie, stco + 12, static_cast<uint32_t>(payload + 1u + random() % 4096));
        else if (variant == 6)
            std::copy_n("hvc1", 4, movie.begin() + avc1 - 4);
        else if (variant == 7)
            movie[random() % movie.size()] ^= static_cast<uint8_t>(1u << (random() % 8));
        else if (variant == 8)
            total -= 1u + random() % 4096;
        else if (variant == 9)
            std::copy_n("sdtp", 4, movie.begin() + stss - 4);
        const bool valid = admitPrefixCandidate(movie, payload, total, variant == 10);
        if (variant != 7)
            require(valid == (variant == 0 || variant == 1), "prefix mutation disposition");
        admitted += valid;
        ++tries;
    } while (tries < 110 || std::chrono::steady_clock::now() < until);
    std::cout << "Prefix metadata mutations " << tries << ", accepted " << admitted << ", rejected "
              << (tries - admitted) << ", seed 84127\n";
}
struct Server {
    std::atomic_bool receivedAuth{};
    std::atomic<unsigned> redirected{}, stalls{}, disconnects{};
    Bytes movie;
    direct_url_test::Loopback origin;
    explicit Server(Bytes bytes)
        : movie(std::move(bytes)),
          origin([this](SOCKET peer, const std::string &req, const std::atomic_bool &stopping) {
              serve(peer, req, stopping);
          }) {}
    std::wstring url(std::wstring_view route) const { return origin.url(route); }
    void serve(SOCKET peer, const std::string &req, const std::atomic_bool &stopping) {
        using direct_url_test::writable;
        std::array<char, 1> buf{};
        if (req.find("Authorization:") != req.npos || req.find("Cookie:") != req.npos)
            receivedAuth = true;
        auto match = [&](std::string_view key) {
            return req.starts_with(std::string("GET /") + std::string(key));
        };
        std::string status = "200 OK", headers = "Content-Type: video/mp4\r\n";
        Bytes body = movie;
        if (match("redirect-target"))
            ++redirected;
        if (match("redirect.mp4")) {
            status = "302 Found";
            headers +=
                "Location: http://127.0.0.1:" + std::to_string(origin.port) + "/redirect-target.mp4\r\n";
        } else if (match("forbidden"))
            status = "403 Forbidden";
        else if (match("missing"))
            status = "404 Not Found";
        else if (match("html"))
            headers = "Content-Type: text/html\r\n";
        else if (match("empty"))
            body.clear();
        else if (match("external"))
            body = fixture(false);
        else if (match("short"))
            body.resize(20);
        if (match("declared"))
            headers += "Content-Length: 99999999\r\n";
        else if (!match("unsized") && !match("stall"))
            headers += "Content-Length: " + std::to_string(body.size()) + "\r\n";
        const auto head = "HTTP/1.1 " + status + "\r\nConnection: close\r\n" + headers + "\r\n";
        if (!writable(peer, head.data(), head.size()))
            return;
        if (match("stall")) {
            ++stalls;
            while (!stopping) {
                fd_set d;
                FD_ZERO(&d);
                FD_SET(peer, &d);
                timeval t{0, 20000};
                if (select(0, &d, nullptr, nullptr, &t) > 0 && recv(peer, buf.data(), 1, 0) <= 0)
                    break;
            }
            ++disconnects;
        } else
            writable(peer, reinterpret_cast<const char *>(body.data()), body.size());
    }
};
lp::DirectUrlResult get(const std::wstring &url, lp::DirectUrlLimits limits = {}) {
    lp::DirectUrlFetch job(url, limits);
    require(job.event() && WaitForSingleObject(job.event(), 8000) == WAIT_OBJECT_0, "completion deadline");
    return job.take();
}
void checkUntrustedLoopback(std::string_view portText) {
    unsigned port{};
    const auto [end, error] = std::from_chars(portText.data(), portText.data() + portText.size(), port);
    require(error == std::errc{} && end == portText.data() + portText.size() && port && port <= 65535,
            "invalid test port");
    const auto result = get(L"https://127.0.0.1:" + std::to_wstring(port) + L"/test.mp4", {4096, 5000ms});
    require(!result.file && result.error == L"Windows could not verify the server's secure connection.",
            "expected a verified WinHTTP secure-connection error");
    std::cout << "WinHTTP reported a secure-connection failure before a response or staged media.\n";
}
void smoke(Bytes movie) {
    for (const auto *url :
         {L"rtmp://studio.local/live/camera", L"RTMP://[::1]:1935/solo",
          L"rtmps://localhost/live/mp4:source?key=example%2Btoken", L"rtmp://host/live/a%20b"})
        require(lp::validRtmpUrl(url) && !lp::validDirectUrl(url), "live stream classification");
    for (const auto *url :
         {L"rtmp://", L"rtmp://host", L"rtmp://host/?q=key", L"rtmp://user@host/live/t",
          L"rtmp://host:0/live/t", L"rtmps://host:65536/live/t", L"rtmp://host/a%0ab", L"rtmp://host/a%5cb",
          L"rtmp://host/a b", L"rtmp://host/a\nrtmp://other/b", L"rtmp://host/a#x", L"rtmp://host/a?key=%",
          L"rtmpt://host/a", L"file:///video", L"rtmp://[bad]/a", L"https://host/movie.mp4",
          L"rtmp://host/a\u2028b", L"rtmp://host/a\u2029b",
          // Invisible characters copied with web or chat text.
          L"rtmp://host/live/key\u00a0", L"rtmp://host/live/k\u200bey", L"rtmp://host/live?t=a\u202eb",
          L"rtmp://host/live/key\ufeff", L"rtmp://host/live/key\u3000"})
        require(!lp::validRtmpUrl(url), "invalid live stream address admitted");
    // The whole UTF-8 address plus a 6-byte ":65535" port must fit FFmpeg's 1024-byte tcUrl and playpath
    // buffers: at most 1017 bytes. "rtmp://host/" is 12 bytes.
    require(lp::validRtmpUrl(L"rtmp://host/" + std::wstring(1005, L'a')) &&
                !lp::validRtmpUrl(L"rtmp://host/" + std::wstring(1006, L'a')) &&
                lp::validRtmpUrl(L"rtmp://host/" + std::wstring(335, L'\u4e00')) &&
                !lp::validRtmpUrl(L"rtmp://host/" + std::wstring(336, L'\u4e00')) &&
                !lp::validRtmpUrl(L"rtmp://host/" + std::wstring(1, static_cast<wchar_t>(0xd800u))),
            "runtime UTF-8 address capacity");
    // A signed token in the app segment lands in tcUrl, not only the playpath. A long host plus such a token
    // fits the old path-only bound but would be cut short in tcUrl.
    const std::wstring longHost =
        std::wstring(60, L'h') + L"." + std::wstring(60, L'h') + L"." + std::wstring(60, L'h'); // 182 chars
    require(
        lp::validRtmpUrl(L"rtmp://" + longHost + L"/app?token=" + std::wstring(100, L'x') + L"/stream") &&
            !lp::validRtmpUrl(L"rtmp://" + longHost + L"/app?token=" + std::wstring(900, L'x') + L"/stream"),
        "token in tcUrl bounded");
    for (const auto *url : {L"http://127.0.0.1:8000/clip.mp4?q=token", L"https://localhost/movie",
                            L"HTTPS://[::1]:440/a%20b.mp4"})
        require(lp::validDirectUrl(url), "valid address rejected");
    for (const auto *url :
         {L"", L"file:///C:/clip.mp4", L"http://user:pass@localhost/a", L"http://localhost:90000/a",
          L"http://localhost/m.%6d3u8", L"https://localhost/x.MPD?key=t", L"https://localhost/a.html",
          L"http://localhost/%0A", L"x:\\a.mp4", L"http://[broken]/a"})
        require(!lp::validDirectUrl(url), "invalid address admitted");
    require(!lp::validDirectUrl(L"http://localhost/" + std::wstring(8192, L'x')),
            "overlong address admitted");
    Server server(std::move(movie));
    auto good = get(server.url(L"/movie.mp4?token=synthetic"));
    if (!good.file)
        std::wcerr << good.error << L'\n';
    require(good.file && good.error.empty(), "ordinary generated loopback body");
    const auto path = good.file->path();
    require(path.filename().native().starts_with(L"LightweightPlayer-URL-") &&
                path.native().find(L"synthetic") == std::wstring::npos && std::filesystem::exists(path),
            "staged lifetime or privacy");
    good.file.reset();
    require(!std::filesystem::exists(path), "completed temporary file survived release");
    for (const auto *route : {L"/redirect.mp4", L"/forbidden.mp4", L"/missing.mp4", L"/html.mp4",
                              L"/empty.mp4", L"/external.mp4", L"/short.mp4", L"/declared.mp4"}) {
        auto bad = get(server.url(route));
        require(!bad.file && !bad.error.empty(), "unsupported response admitted");
    }
    require(!server.redirected && !server.receivedAuth, "redirect or implicit credentials");
    auto cap = get(server.url(L"/unsized.mp4"), {16, 2000ms});
    require(!cap.file && cap.error.find(L"size limit") != std::wstring::npos, "unknown-length cap");
    const auto start = std::chrono::steady_clock::now();
    auto slow = get(server.url(L"/stall.mp4"), {4096, 250ms});
    require(!slow.file && !slow.error.empty() && std::chrono::steady_clock::now() - start < 2250ms,
            "whole deadline");
    lp::DirectUrlFetch pending(server.url(L"/stall.mp4"));
    for (int i = 0; i < 200 && server.stalls < 2; ++i)
        std::this_thread::sleep_for(5ms);
    require(server.stalls == 2, "second pending request never reached the loopback listener");
    pending.cancel();
    require(WaitForSingleObject(pending.event(), 2000) == WAIT_OBJECT_0 && !pending.take().file,
            "cancel deadline");
    for (int i = 0; i < 200 && server.disconnects < 2; ++i)
        std::this_thread::sleep_for(5ms);
    require(server.disconnects == 2, "deadline or cancel left its loopback connection open");
}
void vary(unsigned seconds) {
    wchar_t temp[MAX_PATH]{}, file[MAX_PATH]{};
    require(GetTempPathW(MAX_PATH, temp) > 0 && GetTempFileNameW(temp, L"lpf", 0, file), "fixture temp");
    HANDLE h = CreateFileW(file, GENERIC_READ | GENERIC_WRITE, 0, nullptr, TRUNCATE_EXISTING,
                           FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    require(h != INVALID_HANDLE_VALUE, "fixture open");
    struct Close {
        HANDLE h;
        ~Close() { CloseHandle(h); }
    } close{h};
    const auto base = fixture();
    std::mt19937 random(4167);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    unsigned iterations = 0, accepted = 0;
    do {
        auto sample = base;
        const auto variant = iterations % 8;
        if (variant == 1)
            sample.resize(random() % sample.size());
        if (variant == 2)
            sample[random() % sample.size()] = static_cast<unsigned char>(random() % 255);
        if (variant == 3)
            sample = fixture(false);
        if (variant >= 4) {
            std::copy_n(variant == 4 || variant == 6 ? "qt  " : "zzzz", 4, sample.begin() + 8);
            std::copy_n(variant == 4 ? "qt  " : variant == 5 ? "zzzz" : "mp42", 4, sample.begin() + 16);
        }
        LARGE_INTEGER zero{};
        DWORD written{};
        require(SetFilePointerEx(h, zero, nullptr, FILE_BEGIN) && SetEndOfFile(h) &&
                    WriteFile(h, sample.data(), static_cast<DWORD>(sample.size()), &written, nullptr) &&
                    written == sample.size(),
                "fixture write");
        bool valid = lp::selfContainedDirectMp4(h, [] { return false; });
        if (!iterations)
            require(valid, "baseline metadata");
        if (variant == 3)
            require(!valid, "external sample origin admitted");
        if (variant == 4 || variant == 5)
            require(!valid, "QuickTime-only or unknown-only brand admitted");
        if (variant == 6 || variant == 7)
            require(valid, "recognized compatible MP4 brand rejected");
        accepted += valid;
        auto url = L"http://localhost/file" + std::to_wstring(random()) + L".mp4?sample=" +
                   std::to_wstring(random());
        require(lp::validDirectUrl(url) && !lp::validDirectUrl(url + L"#fragment"), "URL variants");
        const auto live = L"rtmp://localhost/live/" + std::to_wstring(random());
        require(lp::validRtmpUrl(live) && !lp::validRtmpUrl(live + L"%0d") &&
                    !lp::validRtmpUrl(L"rtmp://host:" + std::to_wstring(65536u + random() % 10000) + L"/a"),
                "live URL variations");
        auto mutated = live;
        mutated[random() % mutated.size()] = static_cast<wchar_t>(random() % 65536);
        (void)lp::validRtmpUrl(mutated);
        ++iterations;
    } while (iterations < 40 || std::chrono::steady_clock::now() < until);
    std::cout << "Generated input variations " << iterations << ", accepted " << accepted << '\n';
}
} // namespace
int main(int argc, char **argv) {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa))
        return 1;
    try {
        if (argc == 3 && std::string_view(argv[1]) == "--prefix-fixture") {
            std::ifstream in(argv[2], std::ios::binary);
            require(in.good(), "open generated fast-start fixture");
            Bytes movie{std::istreambuf_iterator<char>(in), {}};
            prefixGate(movie, movie.size() * 65 / 100, true, true, true, true);
            std::cout << "Generated fast-start source passed held-tail admission and byte continuity.\n";
        } else if (argc == 2 && std::string_view(argv[1]) == "--prefix-only")
            checkPrefixBoundaries();
        else if (argc == 3 && std::string_view(argv[1]) == "--fuzz-prefix-seconds")
            varyPrefix(std::min(600u, static_cast<unsigned>(std::stoul(argv[2]))));
        else if (argc == 3 && std::string_view(argv[1]) == "--expect-tls-rejection")
            checkUntrustedLoopback(argv[2]);
        else if (argc == 3 && std::string_view(argv[1]) == "--fuzz-seconds")
            vary(std::min(600u, static_cast<unsigned>(std::stoul(argv[2]))));
        else if (argc == 3 && std::string_view(argv[1]) == "--fuzz-recovery-seconds")
            varyDirectUrlRecoveryFields(std::min(600u, static_cast<unsigned>(std::stoul(argv[2]))));
        else if (argc == 2 && std::string_view(argv[1]) == "--recovery-only")
            checkDirectUrlRecovery(fixture());
        else {
            auto movie = fixture();
            if (argc == 3 && std::string_view(argv[1]) == "--fixture") {
                std::ifstream in(argv[2], std::ios::binary);
                require(in.good(), "open generated movie");
                movie.assign(std::istreambuf_iterator<char>(in), {});
            }
            smoke(std::move(movie));
            checkDirectUrlRecovery(fixture());
            checkPrefixBoundaries();
            varyPrefix(0);
            vary(0);
            varyDirectUrlRecoveryFields(0);
        }
        WSACleanup();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        WSACleanup();
        return 1;
    }
}
