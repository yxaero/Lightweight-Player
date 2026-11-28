#pragma once
#include "probe_report.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <d3d11.h>
#include <d3d11sdklayers.h>
#include <dxgi1_3.h>
#include <dxgidebug.h>
#include <stdexcept>
#include <string>
#include <wrl/client.h>

namespace probe::graphics_debug {
using Microsoft::WRL::ComPtr;

inline std::string hresult(HRESULT value) { return "0x" + hex32(static_cast<UINT>(value)); }

struct Counts {
    UINT64 stored{}, visible{}, denied{}, discarded{};
    bool operator==(const Counts &) const = default;
};
inline Counts counts(ID3D11InfoQueue *q) {
    return {q->GetNumStoredMessages(), q->GetNumStoredMessagesAllowedByRetrievalFilter(),
            q->GetNumMessagesDeniedByStorageFilter(), q->GetNumMessagesDiscardedByMessageCountLimit()};
}
inline Counts counts(IDXGIInfoQueue *q) {
    return {q->GetNumStoredMessages(DXGI_DEBUG_ALL),
            q->GetNumStoredMessagesAllowedByRetrievalFilters(DXGI_DEBUG_ALL),
            q->GetNumMessagesDeniedByStorageFilter(DXGI_DEBUG_ALL),
            q->GetNumMessagesDiscardedByMessageCountLimit(DXGI_DEBUG_ALL)};
}
inline HRESULT read(ID3D11InfoQueue *q, UINT64 index, D3D11_MESSAGE *message, SIZE_T *size) {
    return q->GetMessage(index, message, size);
}
inline HRESULT read(IDXGIInfoQueue *q, UINT64 index, DXGI_INFO_QUEUE_MESSAGE *message, SIZE_T *size) {
    return q->GetMessage(DXGI_DEBUG_ALL, index, message, size);
}
inline std::string producer(const D3D11_MESSAGE &) { return "D3D11"; }
inline std::string guidText(const GUID &guid) {
    wchar_t text[40]{};
    const auto size = StringFromGUID2(guid, text, 40);
    if (!size)
        throw std::runtime_error("DXGI message producer GUID formatting failed");
    return std::string(text, text + size - 1);
}
inline std::string producer(const DXGI_INFO_QUEUE_MESSAGE &message) { return guidText(message.Producer); }

// Read actual records from the beginning of the process or the last completed interval.
// Count limits, filters, malformed records, concurrent queue changes and local bounds are observable losses.
template <typename Message, typename Queue> Json drain(Queue *queue, Counts &cursor) {
    constexpr UINT64 maxRecords = 512;
    alignas(Message) std::array<std::byte, 4096> buffer{};
    constexpr std::array names{"corruption", "error", "warning", "info", "message"};
    const Counts end = counts(queue);
    const Counts start = cursor;
    const bool monotonic = end.visible >= start.visible && end.stored >= start.stored &&
                           end.denied >= start.denied && end.discarded >= start.discarded;
    const UINT64 available = monotonic ? end.visible - start.visible : 0;
    const UINT64 stored = monotonic ? end.stored - start.stored : 0;
    const UINT64 limit = std::min(available, maxRecords);
    Json report = {
        {"messages", Json::array()},
        {"severity", Json::object()},
        {"storedAtEnd", end.stored},
        {"visibleAtEnd", end.visible},
        {"storageDeniedAtEnd", end.denied},
        {"discardedAtEnd", end.discarded},
        {"skippedByBound", available - limit},
        {"unreadable", Json::array()},
        {"retrievalFiltered", monotonic && stored >= available ? Json(stored - available) : Json(nullptr)}};
    for (auto name : names)
        report["severity"][name] = 0u;
    bool complete = monotonic && stored == available && end.denied == start.denied &&
                    end.discarded == start.discarded && limit == available;
    bool clean = true;
    for (UINT64 i = 0; i < limit; ++i) {
        SIZE_T size = 0;
        const UINT64 index = start.visible + i;
        HRESULT hr = read(queue, index, static_cast<Message *>(nullptr), &size);
        const SIZE_T capacity = size;
        if (SUCCEEDED(hr) && size >= sizeof(Message) && size <= buffer.size()) {
            auto *msg = reinterpret_cast<Message *>(buffer.data());
            hr = read(queue, index, msg, &size);
            if (SUCCEEDED(hr) && size >= sizeof(Message) && size <= capacity) {
                const auto base = reinterpret_cast<std::uintptr_t>(buffer.data());
                const auto desc = reinterpret_cast<std::uintptr_t>(msg->pDescription);
                const auto sev = static_cast<unsigned>(msg->Severity);
                if (desc >= base && desc - base <= size &&
                    msg->DescriptionByteLength <= size - (desc - base) && sev < names.size()) {
                    std::string description(msg->pDescription, msg->DescriptionByteLength);
                    if (!description.empty() && description.back() == '\0')
                        description.pop_back();
                    auto &counter = report["severity"][names[sev]].get_ref<Json::number_unsigned_t &>();
                    ++counter;
                    clean = clean && sev > D3D11_MESSAGE_SEVERITY_WARNING;
                    report["messages"].push_back({{"producer", producer(*msg)},
                                                  {"category", static_cast<int>(msg->Category)},
                                                  {"id", static_cast<int>(msg->ID)},
                                                  {"severity", names[sev]},
                                                  {"description", std::move(description)}});
                    continue;
                }
            }
        }
        complete = false;
        report["unreadable"].push_back({{"index", index}, {"hresult", hresult(hr)}, {"bytes", size}});
    }
    // New or discarded messages at the boundary make the division between phases ambiguous.
    complete = complete && counts(queue) == end;
    cursor = end;
    report["complete"] = complete;
    report["status"] = !clean ? "FAIL" : complete ? "PASS" : "BLOCKED";
    return report;
}

inline std::string reportText(const Json &m) {
    auto text = m.at("description").get<std::string>();
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto first = text.find_first_not_of(" \t\r\n");
    return first == std::string::npos ? std::string{}
                                      : text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}
enum class LiveRecord { Unknown, Heading, BaselineEvidence, ExternalReference };

inline LiveRecord liveRecord(const Json &m) {
    static const std::array producers{guidText(DXGI_DEBUG_DXGI), guidText(DXGI_DEBUG_DX),
                                      guidText(DXGI_DEBUG_D3D11)};
    const auto &source = m.at("producer").get_ref<const std::string &>();
    if (std::find(producers.begin(), producers.end(), source) == producers.end())
        return LiveRecord::Unknown;
    const auto text = reportText(m);
    if (text == "no live objects" || text == "no live objects.")
        return LiveRecord::BaselineEvidence;
    if (text.starts_with("reporting live objects"))
        return LiveRecord::Heading;
    if (!text.starts_with("live "))
        return LiveRecord::Unknown;
    const auto at = text.find(" at 0x");
    if (at == std::string::npos) {
        // Summaries are supplemental. They cannot prove that a detailed report reached the queue.
        return text.find(" :") == std::string::npos ? LiveRecord::Unknown : LiveRecord::Heading;
    }
    std::uintptr_t address = 0;
    const auto end = text.data() + text.size();
    const auto ptr = std::from_chars(text.data() + at + 6, end, address, 16);
    if (ptr.ec != std::errc{} || !address || ptr.ptr == end || *ptr.ptr != ',')
        return LiveRecord::Unknown;
    const auto ref = text.find("refcount:", ptr.ptr - text.data());
    if (ref == std::string::npos)
        return LiveRecord::Unknown;
    const auto n = text.find_first_not_of(" \t", ref + 9);
    unsigned count = 0;
    if (n == std::string::npos)
        return LiveRecord::Unknown;
    const auto number = std::from_chars(text.data() + n, end, count);
    if (number.ec != std::errc{} || (number.ptr != end && *number.ptr != '.' && *number.ptr != ','))
        return LiveRecord::Unknown;
    if (text.starts_with("live producer at ") || count == 0)
        return LiveRecord::BaselineEvidence;
    return LiveRecord::ExternalReference;
}
inline bool unexpectedReportMessage(const Json &m) {
    const auto &severity = m.at("severity");
    return severity == "corruption" || severity == "error" ||
           (severity == "warning" && liveRecord(m) == LiveRecord::Unknown);
}
inline bool attributableReport(const Json &messages) {
    bool substantive = false;
    for (const auto &m : messages) {
        const auto kind = liveRecord(m);
        if (kind == LiveRecord::Unknown)
            return false;
        substantive =
            substantive || kind == LiveRecord::BaselineEvidence || kind == LiveRecord::ExternalReference;
    }
    return substantive;
}
inline const char *compareLiveOutput(const Json &baseline, const Json &held, const Json &final) {
    if (!attributableReport(baseline) || !attributableReport(held) || !attributableReport(final))
        return "BLOCKED";
    const auto extra = [&](const Json &m) {
        return liveRecord(m) == LiveRecord::ExternalReference &&
               std::find(baseline.begin(), baseline.end(), m) == baseline.end();
    };
    if (std::any_of(final.begin(), final.end(), extra))
        return "FAIL";
    const bool calibrated = std::any_of(held.begin(), held.end(), [&](const Json &m) {
        return extra(m) && std::any_of(baseline.begin(), baseline.end(), [&](const Json &origin) {
                   const auto kind = liveRecord(origin);
                   return m.at("producer") == origin.at("producer") &&
                          (kind == LiveRecord::BaselineEvidence || kind == LiveRecord::ExternalReference);
               });
    });
    return calibrated && baseline == final ? "PASS" : "BLOCKED";
}

class Session {
  public:
    Json data = {{"deviceCreation", {{"status", "NOT_TESTED"}}},
                 {"deviceQueue", {{"status", "NOT_TESTED"}}},
                 {"processQueue", {{"status", "NOT_TESTED"}}},
                 {"liveObjects", {{"status", "NOT_TESTED"}}},
                 {"runtime",
                  {{"setup", {{"status", "NOT_TESTED"}}},
                   {"factoryCreation", {{"status", "NOT_TESTED"}}},
                   {"deviceThroughQuery", {{"status", "NOT_TESTED"}}},
                   {"queryAndCleanup", {{"status", "NOT_TESTED"}}}}},
                 {"liveReports", Json::object()}};

    void start() {
        // DXGI is already an ordinary import. Resolve the optional diagnostic entry point from System32.
        HMODULE library = LoadLibraryExW(L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto get = library ? reinterpret_cast<decltype(&DXGIGetDebugInterface1)>(
                                 GetProcAddress(library, "DXGIGetDebugInterface1"))
                           : nullptr;
        const HRESULT unavailable = get ? S_OK : HRESULT_FROM_WIN32(GetLastError());
        const HRESULT qhr = get ? get(0, IID_PPV_ARGS(processQueue.GetAddressOf())) : unavailable;
        const HRESULT lhr = get ? get(0, IID_PPV_ARGS(live.GetAddressOf())) : unavailable;
        if (library)
            FreeLibrary(library); // The executable's DXGI import remains loaded for the process lifetime.
        data["processQueue"] = {{"hresult", hresult(qhr)}, {"status", SUCCEEDED(qhr) ? "PASS" : "BLOCKED"}};
        data["liveObjects"]["interfaceHresult"] = hresult(lhr);
        data["liveObjects"]["flags"] = static_cast<unsigned>(flags);
        data["liveObjects"]["producer"] = "DXGI_DEBUG_ALL";
        runtime("setup");
        snapshot("beforeFactory");
    }

    HRESULT createFactory(IDXGIFactory1 **factory) {
        // When the DXGI layer is available, explicitly enable it on the enumeration factory.
        // A missing process queue still permits selection and an independent D3D11 debug-device attempt.
        const HRESULT hr = processQueue ? CreateDXGIFactory2(DXGI_CREATE_FACTORY_DEBUG, IID_PPV_ARGS(factory))
                                        : CreateDXGIFactory1(IID_PPV_ARGS(factory));
        data["factory"] = {{"hresult", hresult(hr)}, {"requestedDebugFlag", bool(processQueue)}};
        runtime("factoryCreation");
        if (SUCCEEDED(hr))
            snapshot("withFactory");
        return hr;
    }

    void created(HRESULT hr, UINT flagsRequested, ID3D11Device *device) {
        Json &creation = data["deviceCreation"];
        creation["hresult"] = hresult(hr);
        creation["requestedFlags"] = flagsRequested;
        if (FAILED(hr) || !device) {
            creation["status"] = hr == DXGI_ERROR_SDK_COMPONENT_MISSING ? "BLOCKED" : "FAIL";
            if (hr == DXGI_ERROR_SDK_COMPONENT_MISSING)
                creation["dependency"] = "D3D11 debug layer (Windows Graphics Tools)";
            return;
        }
        const UINT active = device->GetCreationFlags();
        creation["actualFlags"] = active;
        creation["debugFlagActive"] = (active & D3D11_CREATE_DEVICE_DEBUG) != 0;
        creation["status"] = (active & D3D11_CREATE_DEVICE_DEBUG) ? "PASS" : "FAIL";
        const HRESULT qhr = device->QueryInterface(IID_PPV_ARGS(deviceQueue.GetAddressOf()));
        data["deviceQueue"] = {{"hresult", hresult(qhr)}, {"status", SUCCEEDED(qhr) ? "PASS" : "BLOCKED"}};
    }

    std::string finish() {
        if (deviceQueue) {
            Counts fromCreation;
            data["runtime"]["deviceThroughQuery"] = drain<D3D11_MESSAGE>(deviceQueue.Get(), fromCreation);
            deviceQueue.Reset();
        }
        runtime("queryAndCleanup");
        snapshot("afterRelease");
        classifyLiveReport();
        bool complete = true, failed = false;
        const auto include = [&](const Json &stage) {
            failed = failed || stage.at("status") == "FAIL";
            complete = complete && stage.at("status") == "PASS";
        };
        for (auto name : {"deviceCreation", "deviceQueue", "processQueue", "liveObjects"})
            include(data[name]);
        for (const auto &interval : data["runtime"])
            include(interval);
        return failed ? "FAIL" : complete ? "PASS" : "BLOCKED";
    }

  private:
    static constexpr auto flags = static_cast<DXGI_DEBUG_RLO_FLAGS>(
        DXGI_DEBUG_RLO_SUMMARY | DXGI_DEBUG_RLO_DETAIL | DXGI_DEBUG_RLO_IGNORE_INTERNAL);
    ComPtr<IDXGIInfoQueue> processQueue;
    ComPtr<IDXGIDebug> live;
    ComPtr<ID3D11InfoQueue> deviceQueue;
    Counts processCursor;

    void runtime(const char *phase) {
        if (processQueue)
            data["runtime"][phase] = drain<DXGI_INFO_QUEUE_MESSAGE>(processQueue.Get(), processCursor);
    }
    void snapshot(const char *phase) {
        auto &out = data["liveReports"][phase];
        out = {{"status", "NOT_TESTED"}};
        if (!live)
            return;
        const HRESULT hr = live->ReportLiveObjects(DXGI_DEBUG_ALL, flags);
        out["hresult"] = hresult(hr);
        if (processQueue)
            out["output"] = drain<DXGI_INFO_QUEUE_MESSAGE>(processQueue.Get(), processCursor);
        out["status"] = FAILED(hr) ? "FAIL"
                        : !processQueue || !out["output"]["complete"].get<bool>() ||
                                !attributableReport(out["output"]["messages"])
                            ? "BLOCKED"
                            : "PASS";
        if (processQueue) {
            const auto &messages = out["output"]["messages"];
            if (std::any_of(messages.begin(), messages.end(), unexpectedReportMessage)) {
                out["status"] = "FAIL";
                out["reason"] = "Unexpected warning, error or corruption during live reporting";
            }
        }
    }
    void classifyLiveReport() {
        auto &verdict = data["liveObjects"];
        verdict["status"] = "BLOCKED";
        auto &reports = data["liveReports"];
        for (const auto &phase : reports) {
            if (phase.at("status") == "FAIL") {
                verdict["status"] = "FAIL";
                verdict["reason"] = "Live report call or messages failed validation";
                return;
            }
        }
        for (auto phase : {"beforeFactory", "withFactory", "afterRelease"}) {
            if (!reports.contains(phase) || reports[phase]["status"] != "PASS") {
                verdict["reason"] = "A complete attributable live report is unavailable; see phase output or "
                                    "obtain a debugger receipt";
                return;
            }
        }
        const auto &baseline = reports["beforeFactory"]["output"]["messages"];
        const auto &held = reports["withFactory"]["output"]["messages"];
        const auto &final = reports["afterRelease"]["output"]["messages"];
        verdict["status"] = compareLiveOutput(baseline, held, final);
        if (verdict["status"] == "FAIL") {
            verdict["reason"] = "External live-object detail remains beyond the pre-query baseline";
        } else if (verdict["status"] == "PASS") {
            verdict["reason"] = "The identifiable external detail disappeared and complete output returned "
                                "to the pre-query baseline";
        } else {
            verdict["reason"] = "A matching attributable baseline and shutdown report with an observable "
                                "external reference from the same producer is required";
        }
    }
};
} // namespace probe::graphics_debug
