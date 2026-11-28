#include "direct_url_test_loopback.hpp"
#include "player/direct_url.hpp"

#include <charconv>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <random>
#include <vector>

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Bytes = std::vector<unsigned char>;
namespace fs = std::filesystem;
constexpr size_t chunk = 65536;
constexpr char tag[] = "\"recovery-case-17\"";
constexpr char target[] = "/clip.mp4?key=generated-only";
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}

struct TestTemp {
    fs::path root;
    std::wstring previous;
    TestTemp() {
        std::array<wchar_t, 32768> value{};
        DWORD n = GetEnvironmentVariableW(L"TMP", value.data(), static_cast<DWORD>(value.size()));
        check(n < value.size(), "test TMP too long");
        previous.assign(value.data(), n);
        root = fs::temp_directory_path() / (L"lp-url-recovery-" + std::to_wstring(GetCurrentProcessId()) +
                                            L"-" + std::to_wstring(GetTickCount64()));
        check(fs::create_directory(root), "create private transfer directory");
        check(SetEnvironmentVariableW(L"TMP", root.c_str()), "set process-local TMP");
    }
    ~TestTemp() {
        SetEnvironmentVariableW(L"TMP", previous.empty() ? nullptr : previous.c_str());
        std::error_code ignored;
        fs::remove(root, ignored);
    }
};
struct File {
    HANDLE value;
    ~File() {
        if (value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
};
Bytes stagedBytes(const fs::path &path, size_t expected) {
    File f{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)};
    LARGE_INTEGER size{};
    check(f.value != INVALID_HANDLE_VALUE && GetFileSizeEx(f.value, &size) &&
              size.QuadPart == static_cast<LONGLONG>(expected),
          "completed staging handle length");
    Bytes result(expected);
    DWORD read{};
    check(ReadFile(f.value, result.data(), static_cast<DWORD>(result.size()), &read, nullptr) &&
              read == expected,
          "read complete staged fixture");
    return result;
}
struct Reply {
    std::string status{"200 OK"}, mime{"video/mp4"}, length, ranges, etag, contentRange, encoding, extra;
    size_t offset{}, count{};
    bool hold{}, chunkFraming{};
};
Reply initial(size_t total, size_t bytes) {
    Reply r;
    r.length = std::to_string(total);
    r.ranges = "bytes";
    r.etag = tag;
    r.count = bytes;
    return r;
}
std::string contentRange(size_t first, size_t last, size_t total) {
    return "bytes " + std::to_string(first) + "-" + std::to_string(last) + "/" + std::to_string(total);
}
Reply part(size_t total, size_t offset) {
    Reply r;
    r.status = "206 Partial Content";
    r.length = std::to_string(total - offset);
    r.etag = tag;
    r.contentRange = contentRange(offset, total - 1, total);
    r.offset = offset;
    r.count = total - offset;
    return r;
}
std::string asciiLower(std::string value) {
    for (auto &c : value)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return value;
}
struct Observation {
    bool sameTarget{}, privateHeadersAbsent{};
    std::vector<std::string> range, ifRange;
    Clock::time_point requestTime;
};
Observation observe(const std::string &request) {
    Observation o;
    o.requestTime = Clock::now();
    o.sameTarget = request.starts_with(std::string("GET ") + target + " HTTP/1.1\r\n");
    o.privateHeadersAbsent = true;
    size_t line = request.find("\r\n");
    while (line != request.npos) {
        line += 2;
        const auto end = request.find("\r\n", line);
        if (end == request.npos || end == line)
            break;
        const auto colon = request.find(':', line);
        if (colon < end) {
            auto field = asciiLower(request.substr(line, colon - line));
            auto start = request.find_first_not_of(" \t", colon + 1);
            auto value = start >= end ? std::string{} : request.substr(start, end - start);
            if (field == "range")
                o.range.push_back(std::move(value));
            if (field == "if-range")
                o.ifRange.push_back(std::move(value));
            if (field == "authorization" || field == "proxy-authorization" || field == "cookie" ||
                field == "referer")
                o.privateHeadersAbsent = false;
        }
        line = end;
    }
    return o;
}
struct Origin {
    const Bytes &movie;
    const std::vector<Reply> &replies;
    std::mutex mutex;
    std::vector<Observation> requests;
    std::vector<Clock::time_point> bodyEnds;
    std::atomic<unsigned> sent{};
    direct_url_test::Loopback server;
    Origin(const Bytes &bytes, const std::vector<Reply> &script)
        : movie(bytes), replies(script),
          server([this](SOCKET peer, const std::string &request, const std::atomic_bool &stopping) {
              serve(peer, request, stopping);
          }) {}
    std::wstring address() const { return server.url(L"/clip.mp4?key=generated-only"); }
    void serve(SOCKET peer, const std::string &request, const std::atomic_bool &stopping) {
        using direct_url_test::writable;
        size_t i;
        {
            std::lock_guard lock(mutex);
            i = requests.size();
            requests.push_back(observe(request));
        }
        if (i >= replies.size()) {
            constexpr std::string_view rejected =
                "HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
            writable(peer, rejected.data(), rejected.size());
            return;
        }
        const auto &r = replies[i];
        auto head = "HTTP/1.1 " + r.status + "\r\nConnection: close\r\n";
        auto field = [&](const char *name, const std::string &v) {
            if (!v.empty())
                head += std::string(name) + ": " + v + "\r\n";
        };
        field("Content-Type", r.mime);
        field("Content-Length", r.length);
        field("Accept-Ranges", r.ranges);
        field("ETag", r.etag);
        field("Content-Range", r.contentRange);
        field("Content-Encoding", r.encoding);
        head += r.extra + "\r\n";
        if (!writable(peer, head.data(), head.size()))
            return;
        if (r.chunkFraming) {
            std::array<char, 32> digits{};
            const auto length = std::to_chars(digits.data(), digits.data() + digits.size(), r.count, 16);
            if (length.ec != std::errc{} ||
                !writable(peer, digits.data(), static_cast<size_t>(length.ptr - digits.data())) ||
                !writable(peer, "\r\n", 2))
                return;
        }
        if (r.count && !writable(peer, reinterpret_cast<const char *>(movie.data() + r.offset), r.count))
            return;
        if (r.chunkFraming && !writable(peer, "\r\n0\r\n\r\n", 7))
            return;
        {
            std::lock_guard lock(mutex);
            bodyEnds.push_back(Clock::now());
        }
        ++sent;
        if (r.hold) {
            while (!stopping) {
                fd_set d;
                FD_ZERO(&d);
                FD_SET(peer, &d);
                timeval t{0, 20000};
                char ignored;
                if (select(0, &d, nullptr, nullptr, &t) > 0 && recv(peer, &ignored, 1, 0) <= 0)
                    break;
            }
        }
    }
    void verify(const std::vector<size_t> &offsets) {
        std::lock_guard lock(mutex);
        check(requests.size() == offsets.size(), "unexpected GET count");
        for (size_t i = 0; i < offsets.size(); ++i) {
            const auto &r = requests[i];
            check(r.sameTarget && r.privateHeadersAbsent, "request target, method or privacy changed");
            if (i == 0) {
                check(r.range.empty() && r.ifRange.empty(), "first request unexpectedly conditional");
            } else {
                check(r.range == std::vector<std::string>{"bytes=" + std::to_string(offsets[i]) + "-"} &&
                          r.ifRange == std::vector<std::string>{tag},
                      "incorrect continuation offset or validator");
                check(i <= bodyEnds.size() && r.requestTime - bodyEnds[i - 1] >= 150ms,
                      "continuation before positive backoff");
            }
        }
    }
};
struct Outcome {
    const Bytes &movie;
    const fs::path &dir;
    unsigned cases{};
    void run(const char *id, std::vector<Reply> replies, const std::vector<size_t> &offsets, bool playable,
             std::chrono::milliseconds time = 4s, bool cancel = false, bool deadline = false) {
        try {
            Origin origin(movie, replies);
            // The fixture contains a single admissible movie and an exact-sized trailing free box.
            // Its total equals the configured staging limit throughout every attempt.
            const auto start = Clock::now();
            lp::DirectUrlFetch fetch(origin.address(), {movie.size(), time});
            if (cancel) {
                check(fetch.recoveryEvent() &&
                          WaitForSingleObject(fetch.recoveryEvent(), 2000) == WAIT_OBJECT_0 &&
                          origin.sent == 1,
                      "initial recovery pause was not reached");
                fetch.cancel();
            }
            check(fetch.event() && WaitForSingleObject(fetch.event(), 6500) == WAIT_OBJECT_0,
                  "no terminal transfer");
            auto result = fetch.take();
            const auto elapsed = Clock::now() - start;
            if (deadline)
                check(elapsed >= time - 100ms && elapsed < time + 500ms &&
                          result.error.find(L"timed out") != result.error.npos,
                      "original operation deadline changed");
            check(bool(result.file) == playable,
                  playable ? "recovery did not produce the original file" : "invalid transfer was admitted");
            if (result.file) {
                check(result.error.empty() && result.file->path().parent_path() == dir &&
                          stagedBytes(result.file->path(), movie.size()) == movie,
                      "staged bytes differ from source");
                result.file.reset();
            } else {
                check(!result.error.empty() && result.error.find(L"generated-only") == result.error.npos &&
                          result.error.find(L"recovery-case") == result.error.npos,
                      "empty or sensitive transfer error");
            }
            origin.verify(offsets);
            check(fs::is_empty(dir), "temporary body survived release");
            ++cases;
        } catch (const std::exception &e) {
            throw std::runtime_error(std::string(id) + ": " + e.what());
        }
    }
};
} // namespace

void varyDirectUrlRecoveryFields(unsigned seconds) {
    using namespace std::literals;
    constexpr std::wstring_view etagChars =
        L"!#$%&'()*+,-./"
        L"0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_\140abcdefghijklmnopqrstuvwxyz{|}~";
    std::mt19937_64 random(6053);
    const auto until = Clock::now() + std::chrono::seconds(seconds);
    uint64_t iterations{};
    do {
        const auto mode = iterations % 8;
        const uint64_t total = mode == 0 ? UINT64_MAX : mode == 1 ? 1 : (random() | 1);
        const uint64_t offset = mode == 2 ? total - 1 : random() % total;
        const auto first = std::to_wstring(offset), last = std::to_wstring(total - 1),
                   size = std::to_wstring(total);
        const auto unit = mode % 2 ? L"bYtEs "s : L"bytes "s;
        const auto range = unit + first + L"-" + last + L"/" + size;
        check(lp::matchesDirectUrlRange(range, offset, total), "valid generated range");
        check(!lp::matchesDirectUrlRange(range, total, total), "empty generated remainder");
        check(!lp::matchesDirectUrlRange(range + L", " + range, offset, total), "multiple ranges");
        check(!lp::matchesDirectUrlRange(unit + std::to_wstring(offset + 1) + L"-" + last + L"/" + size,
                                         offset, total),
              "wrong generated range start");
        check(
            !lp::matchesDirectUrlRange(unit + first + L"-" + last + L"/18446744073709551616", offset, total),
            "overflowing range total");
        auto broken = range;
        broken[6 + (random() % (range.size() - 6))] = L'/';
        if (broken == range)
            broken.back() = L'*';
        check(!lp::matchesDirectUrlRange(broken, offset, total), "invalid range character");
        std::wstring validator = L"\"";
        size_t len = mode == 0 ? 0 : mode == 1 ? 252 : random() % 80;
        for (size_t i = 0; i < len; ++i)
            validator.push_back(etagChars[random() % etagChars.size()]);
        validator.push_back(L'"');
        check(lp::strongDirectUrlEtag(validator), "valid generated strong validator");
        check(!lp::strongDirectUrlEtag(L"W/" + validator) &&
                  !lp::strongDirectUrlEtag(validator + L", " + validator),
              "weak or ambiguous validator");
        auto invalid = validator;
        invalid.insert(1, 1, mode % 2 ? L'\n' : L' ');
        check(!lp::strongDirectUrlEtag(invalid), "invalid strong validator character");
        if (len == 252) {
            validator.insert(1, 1, L'a');
            check(!lp::strongDirectUrlEtag(validator), "overlong strong validator");
        }
        ++iterations;
    } while (iterations < 80 || Clock::now() < until);
    std::cout << "Generated recovery header variations " << iterations
              << " (both range and validator per iteration).\n";
}

void checkDirectUrlRecovery(const std::vector<unsigned char> &base) {
    TestTemp temp;
    Bytes movie = base;
    constexpr uint32_t freeSize = 4 * chunk;
    movie.insert(movie.end(),
                 {static_cast<unsigned char>(freeSize >> 24), static_cast<unsigned char>(freeSize >> 16),
                  static_cast<unsigned char>(freeSize >> 8), static_cast<unsigned char>(freeSize), 'f', 'r',
                  'e', 'e'});
    for (size_t i = 8; i < freeSize; ++i)
        movie.push_back(static_cast<unsigned char>((i * 17 + i / 257) % 251));
    const auto total = movie.size();
    Outcome test{movie, temp.root};
    auto a = initial(total, chunk), b = part(total, chunk), c = part(total, 2 * chunk);
    test.run("ordinary", {initial(total, total)}, {0}, true);
    test.run("single continuation", {a, b}, {0, chunk}, true);
    auto interrupted = b;
    interrupted.count = chunk;
    test.run("two continuations", {a, interrupted, c}, {0, chunk, 2 * chunk}, true);
    auto exhausted = c;
    exhausted.count = chunk;
    test.run("exhausted", {a, interrupted, exhausted}, {0, chunk, 2 * chunk}, false);
    auto withoutPartLength = b;
    withoutPartLength.length.clear();
    test.run("undeclared exact remainder", {a, withoutPartLength}, {0, chunk}, true);
    auto chunked = withoutPartLength;
    chunked.chunkFraming = true;
    chunked.extra = "Transfer-Encoding: chunked\r\n";
    test.run("chunked exact remainder", {a, chunked}, {0, chunk}, true);
    auto limit = withoutPartLength;
    // An extra body byte must never extend the declared original range or the staging limit.
    limit.offset--;
    limit.count++;
    test.run("oversized undeclared remainder", {a, limit}, {0, chunk}, false);
    auto rejectInitial = [&](const char *label, auto edit) {
        auto request = a;
        edit(request);
        test.run(label, {request}, {0}, false);
    };
    rejectInitial("empty prefix", [](Reply &r) { r.count = 0; });
    rejectInitial("missing range support", [](Reply &r) { r.ranges.clear(); });
    rejectInitial("wrong range support", [](Reply &r) { r.ranges = "none"; });
    rejectInitial("malformed range units", [](Reply &r) { r.ranges = "bytes, not a token"; });
    rejectInitial("conflicting length and transfer encoding",
                  [](Reply &r) { r.extra = "Transfer-Encoding: chunked\r\n"; });
    rejectInitial("weak original validator", [](Reply &r) { r.etag = "W/\"recovery-case-17\""; });
    rejectInitial("missing original validator", [](Reply &r) { r.etag.clear(); });
    rejectInitial("multiple original validators", [](Reply &r) { r.extra = "ETag: \"second\"\r\n"; });
    rejectInitial("unquoted original validator", [](Reply &r) { r.etag = "unquoted"; });
    rejectInitial("unknown original length", [](Reply &r) { r.length.clear(); });
    rejectInitial("oversized original", [=](Reply &r) { r.length = std::to_string(total + 1); });
    rejectInitial("initial HTTP error", [](Reply &r) { r.status = "503 Service Unavailable"; });
    auto rejectPart = [&](const char *label, auto edit) {
        auto r = b;
        edit(r);
        test.run(label, {a, r}, {0, chunk}, false);
    };
    rejectPart("changed validator", [](Reply &r) { r.etag = "\"changed\""; });
    rejectPart("weak second validator", [](Reply &r) { r.etag = "W/\"recovery-case-17\""; });
    rejectPart("missing second validator", [](Reply &r) { r.etag.clear(); });
    rejectPart("multiple second validators", [](Reply &r) { r.extra = "ETag: \"second\"\r\n"; });
    rejectPart("no progress in continuation", [](Reply &r) { r.count = 0; });
    rejectPart("mismatched start",
               [=](Reply &r) { r.contentRange = contentRange(chunk + 1, total - 1, total); });
    rejectPart("mismatched end", [=](Reply &r) { r.contentRange = contentRange(chunk, total - 2, total); });
    rejectPart("mismatched total",
               [=](Reply &r) { r.contentRange = contentRange(chunk, total - 1, total + 1); });
    rejectPart("malformed range", [](Reply &r) { r.contentRange = "bytes broken"; });
    rejectPart("duplicate range", [](Reply &r) { r.extra = "Content-Range: " + r.contentRange + "\r\n"; });
    rejectPart("wrong part length", [](Reply &r) { r.length = "10"; });
    rejectPart("ignored range", [](Reply &r) { r.status = "200 OK"; });
    rejectPart("unsatisfiable", [](Reply &r) { r.status = "416 Range Not Satisfiable"; });
    rejectPart("redirect", [](Reply &r) {
        r.status = "302 Found";
        r.extra = "Location: /other.mp4\r\n";
    });
    rejectPart("unexpected encoding", [](Reply &r) { r.encoding = "gzip"; });
    rejectPart("unsupported transfer coding", [](Reply &r) {
        r.length.clear();
        r.extra = "Transfer-Encoding: gzip\r\n";
    });
    rejectPart("HTML remainder", [](Reply &r) { r.mime = "text/html"; });
    auto stalled = b;
    stalled.hold = true;
    stalled.count = 2000;
    test.run("shared deadline", {a, stalled}, {0, chunk}, false, 900ms, false, true);
    test.run("cancel before reconnect", {a}, {0}, false, 4s, true);
    std::cout << "Range recovery socket cases " << test.cases << ", generated bytes " << total
              << ", tested offsets " << chunk << " and " << 2 * chunk << ".\n";
}
