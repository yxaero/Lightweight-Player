// Independent Windows observer for HW-002a DL-03/04. Redirect raw JSON to a private directory.
#include <d3d11.h>
#include <d3d11sdklayers.h>
#include <dxgi1_3.h>
#include <dxgidebug.h>
#include <nlohmann/json.hpp>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using Json = nlohmann::json;
using Microsoft::WRL::ComPtr;
constexpr auto reportFlags = static_cast<DXGI_DEBUG_RLO_FLAGS>(
    DXGI_DEBUG_RLO_DETAIL | DXGI_DEBUG_RLO_SUMMARY | DXGI_DEBUG_RLO_IGNORE_INTERNAL);
constexpr char witnessName[] = "HW002aControl.WitnessBuffer";
constexpr char targetName[] = "HW002aControl.HeldBuffer";

std::string hex32(UINT n) {
    char out[9]{};
    std::snprintf(out, sizeof(out), "%08x", n);
    return out;
}
std::string luidText(LUID id) { return hex32(static_cast<UINT>(id.HighPart)) + ":" + hex32(id.LowPart); }
std::string guidText(const GUID &id) {
    wchar_t value[39]{};
    if (StringFromGUID2(id, value, 39) != 39)
        throw std::runtime_error("Could not record a message producer.");
    return std::string(value, value + 38);
}
void require(HRESULT value, const char *call) {
    if (FAILED(value))
        throw std::runtime_error(std::string(call) + " 0x" + hex32(static_cast<UINT>(value)));
}

struct Counters {
    UINT64 stored, visible, discarded, denied;
    bool operator==(const Counters &) const = default;
};
Counters position(ID3D11InfoQueue *q) {
    return {q->GetNumStoredMessages(), q->GetNumStoredMessagesAllowedByRetrievalFilter(),
            q->GetNumMessagesDiscardedByMessageCountLimit(), q->GetNumMessagesDeniedByStorageFilter()};
}
Counters position(IDXGIInfoQueue *q) {
    return {q->GetNumStoredMessages(DXGI_DEBUG_ALL),
            q->GetNumStoredMessagesAllowedByRetrievalFilters(DXGI_DEBUG_ALL),
            q->GetNumMessagesDiscardedByMessageCountLimit(DXGI_DEBUG_ALL),
            q->GetNumMessagesDeniedByStorageFilter(DXGI_DEBUG_ALL)};
}
HRESULT fetch(ID3D11InfoQueue *q, UINT64 i, D3D11_MESSAGE *m, SIZE_T *n) { return q->GetMessage(i, m, n); }
HRESULT fetch(IDXGIInfoQueue *q, UINT64 i, DXGI_INFO_QUEUE_MESSAGE *m, SIZE_T *n) {
    return q->GetMessage(DXGI_DEBUG_ALL, i, m, n);
}
std::string producer(const D3D11_MESSAGE &) { return guidText(DXGI_DEBUG_D3D11); }
std::string producer(const DXGI_INFO_QUEUE_MESSAGE &m) { return guidText(m.Producer); }
Json totals(const Counters &c) {
    return {{"stored", c.stored}, {"visible", c.visible}, {"discarded", c.discarded}, {"denied", c.denied}};
}
template <class Message, class Queue> Json collect(Queue *queue, Counters before) {
    const auto end = position(queue);
    constexpr UINT64 limit = 512;
    alignas(Message) std::array<std::byte, 8192> bytes{};
    bool complete = end.stored >= before.stored && end.visible >= before.visible &&
                    end.visible - before.visible == end.stored - before.stored &&
                    end.discarded == before.discarded && end.denied == before.denied;
    const auto count = end.visible >= before.visible ? end.visible - before.visible : 0;
    Json rows = Json::array(), unavailable = Json::array();
    for (UINT64 offset = 0; offset < std::min(limit, count); ++offset) {
        const auto index = before.visible + offset;
        SIZE_T n = 0;
        auto hr = fetch(queue, index, static_cast<Message *>(nullptr), &n);
        const auto wanted = n;
        if (SUCCEEDED(hr) && n >= sizeof(Message) && n <= bytes.size()) {
            auto *msg = reinterpret_cast<Message *>(bytes.data());
            hr = fetch(queue, index, msg, &n);
            if (SUCCEEDED(hr) && n >= sizeof(Message) && n <= wanted) {
                const auto base = reinterpret_cast<std::uintptr_t>(bytes.data());
                const auto p = reinterpret_cast<std::uintptr_t>(msg->pDescription);
                if (p >= base + sizeof(Message) && p - base <= n &&
                    msg->DescriptionByteLength <= n - (p - base)) {
                    std::string description(msg->pDescription, msg->DescriptionByteLength);
                    if (!description.empty() && description.back() == '\0')
                        description.pop_back();
                    rows.push_back({{"producer", producer(*msg)},
                                    {"id", static_cast<int>(msg->ID)},
                                    {"category", static_cast<int>(msg->Category)},
                                    {"severity", static_cast<int>(msg->Severity)},
                                    {"description", std::move(description)}});
                    continue;
                }
            }
        }
        unavailable.push_back({{"index", index}, {"hresult", "0x" + hex32(hr)}, {"bytes", n}});
    }
    complete = complete && count <= limit && unavailable.empty() && position(queue) == end;
    return {{"complete", complete},
            {"before", totals(before)},
            {"end", totals(end)},
            {"messages", std::move(rows)},
            {"unreadable", std::move(unavailable)}};
}

Json snapshot(IDXGIDebug *debug, IDXGIInfoQueue *process, ID3D11InfoQueue *device) {
    const auto dxgiStart = position(process);
    const auto d3dStart = device ? position(device) : Counters{};
    const auto hr = debug->ReportLiveObjects(DXGI_DEBUG_ALL, reportFlags);
    Json data = {{"callHresult", "0x" + hex32(hr)},
                 {"dxgi", collect<DXGI_INFO_QUEUE_MESSAGE>(process, dxgiStart)}};
    if (device)
        data["d3d11"] = collect<D3D11_MESSAGE>(device, d3dStart);
    data["complete"] =
        SUCCEEDED(hr) && data["dxgi"]["complete"] == true && (!device || data["d3d11"]["complete"] == true);
    return data;
}
ComPtr<ID3D11Buffer> buffer(ID3D11Device *device, const char *name, UINT nameLength) {
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = 64;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    ComPtr<ID3D11Buffer> result;
    require(device->CreateBuffer(&desc, nullptr, &result), "CreateBuffer");
    require(result->SetPrivateData(WKPDID_D3DDebugObjectName, nameLength, name), "Name buffer");
    return result;
}
// Compare a D3D11 runtime live-buffer message with the particular interface retained by the test.
// The friendly name can be absent, depending on the installed runtime. Record and match its address too.
bool sees(const Json &phase, std::string_view name, std::uintptr_t address) {
    for (auto key : {"dxgi", "d3d11"}) {
        if (!phase.contains(key))
            continue;
        for (const auto &row : phase.at(key).at("messages")) {
            if (row.at("producer") != guidText(DXGI_DEBUG_D3D11) ||
                (row.at("id") != D3D11_MESSAGE_ID_LIVE_BUFFER &&
                 row.at("id") != D3D11_MESSAGE_ID_LIVE_BUFFER_WIN7))
                continue;
            const auto &text = row.at("description").get_ref<const std::string &>();
            auto ref = text.find("Refcount:");
            if (ref == text.npos)
                continue;
            ref = text.find_first_not_of(" \t", ref + 9);
            unsigned refs = 0;
            if (ref == text.npos ||
                std::from_chars(text.data() + ref, text.data() + text.size(), refs).ec != std::errc{} ||
                !refs)
                continue;
            if (text.find(name) != text.npos)
                return true;
            const auto at = text.find(" at 0x");
            std::uintptr_t listed{};
            if (at != text.npos &&
                std::from_chars(text.data() + at + 6, text.data() + text.size(), listed, 16).ec ==
                    std::errc{} &&
                address == listed)
                return true;
        }
    }
    return false;
}

void observe(ID3D11Device *device, ID3D11InfoQueue *messages, IDXGIInfoQueue *process, IDXGIDebug *live,
             Json &data) {
    const auto begin = position(messages);
    constexpr std::array levels{D3D11_MESSAGE_SEVERITY_INFO, D3D11_MESSAGE_SEVERITY_WARNING,
                                D3D11_MESSAGE_SEVERITY_ERROR};
    constexpr std::array labels{"HW002aControl.info", "HW002aControl.warning", "HW002aControl.error"};
    for (size_t i = 0; i < levels.size(); ++i)
        require(messages->AddApplicationMessage(levels[i], labels[i]), "AddApplicationMessage");
    auto receipt = collect<D3D11_MESSAGE>(messages, begin);
    bool matched = true;
    for (size_t i = 0; i < levels.size(); ++i) {
        const auto &rows = receipt.at("messages");
        matched &= std::count_if(rows.begin(), rows.end(), [&](const Json &r) {
                       return r.at("severity") == levels[i] &&
                              r.at("id") == D3D11_MESSAGE_ID_STRING_FROM_APPLICATION &&
                              r.at("description") == labels[i];
                   }) == 1;
    }
    data["severityControl"] = !receipt.at("complete").get<bool>() ? "BLOCKED" : matched ? "PASS" : "FAIL";
    data["injectedMessages"] = std::move(receipt);
    if (!process || !live) {
        data["heldReleaseControl"] = "BLOCKED";
        return;
    }
    auto &reports = data["reports"];
    const auto witness = buffer(device, witnessName, sizeof(witnessName) - 1);
    const auto w = reinterpret_cast<std::uintptr_t>(witness.Get());
    reports["beforeTarget"] = snapshot(live, process, messages);
    auto target = buffer(device, targetName, sizeof(targetName) - 1);
    const auto t = reinterpret_cast<std::uintptr_t>(target.Get());
    data["bufferAddresses"] = {{"witness", w}, {"target", t}};
    reports["withTarget"] = snapshot(live, process, messages);
    target.Reset();
    reports["afterTargetRelease"] = snapshot(live, process, messages);
    for (auto phase : {"beforeTarget", "withTarget", "afterTargetRelease"}) {
        auto &record = reports[phase];
        record["witnessObserved"] = sees(record, witnessName, w);
        record["targetObserved"] = sees(record, targetName, t);
    }
    const auto &before = reports["beforeTarget"];
    const auto &held = reports["withTarget"];
    const auto &after = reports["afterTargetRelease"];
    const bool observed = before["complete"] == true && held["complete"] == true &&
                          after["complete"] == true && before["witnessObserved"] == true &&
                          held["witnessObserved"] == true && after["witnessObserved"] == true;
    if (!observed || held["targetObserved"] != true)
        data["heldReleaseControl"] = "BLOCKED";
    else
        data["heldReleaseControl"] =
            before["targetObserved"] == false && after["targetObserved"] == false ? "PASS" : "FAIL";
}

void run(const std::string &wanted, Json &data) {
    ComPtr<IDXGIInfoQueue> process;
    ComPtr<IDXGIDebug> live;
    auto hr = DXGIGetDebugInterface1(0, IID_PPV_ARGS(&process));
    data["processQueueHresult"] = "0x" + hex32(hr);
    hr = DXGIGetDebugInterface1(0, IID_PPV_ARGS(&live));
    data["liveInterfaceHresult"] = "0x" + hex32(hr);
    if (process && live)
        data["reports"]["beforeWorkload"] = snapshot(live.Get(), process.Get(), nullptr);
    try {
        ComPtr<IDXGIFactory1> factory;
        require(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");
        ComPtr<IDXGIAdapter1> adapter;
        for (UINT i = 0; i < 256; ++i) {
            const auto next = factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf());
            if (next == DXGI_ERROR_NOT_FOUND)
                break;
            require(next, "EnumAdapters1");
            DXGI_ADAPTER_DESC1 desc{};
            require(adapter->GetDesc1(&desc), "GetDesc1");
            if (luidText(desc.AdapterLuid) == wanted) {
                if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) {
                    data["status"] = "SKIPPED";
                    data["reason"] = "Selected adapter is software";
                    return;
                }
                break;
            }
            adapter.Reset();
        }
        if (!adapter)
            throw std::runtime_error("Requested adapter was not enumerated.");
        ComPtr<ID3D11Device> device;
        const auto created = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                                               D3D11_CREATE_DEVICE_DEBUG | D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
                                               nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, nullptr);
        data["deviceCreationHresult"] = "0x" + hex32(created);
        if (created == DXGI_ERROR_SDK_COMPONENT_MISSING) {
            data["status"] = "BLOCKED";
            data["reason"] = "Windows Graphics Tools debug layer unavailable";
        } else {
            require(created, "D3D11CreateDevice");
            data["debugFlagActive"] = (device->GetCreationFlags() & D3D11_CREATE_DEVICE_DEBUG) != 0;
            if (data["debugFlagActive"] != true)
                throw std::runtime_error("Debug flag absent on the created device.");
            ComPtr<ID3D11InfoQueue> queue;
            hr = device.As(&queue);
            data["deviceQueueHresult"] = "0x" + hex32(hr);
            if (SUCCEEDED(hr))
                observe(device.Get(), queue.Get(), process.Get(), live.Get(), data);
            if (data["severityControl"] == "FAIL" || data["heldReleaseControl"] == "FAIL")
                data["status"] = "FAIL";
            else if (data["severityControl"] == "PASS" && data["heldReleaseControl"] == "PASS")
                data["status"] = "PASS";
        }
    } catch (const std::exception &error) {
        data["status"] = "FAIL";
        data["reason"] = error.what();
    }
    // Preserve genuine output after all workload COM references have gone. An independent human review
    // of the full shutdown report is separate from the calibrated, named-buffer assertion above.
    if (process && live) {
        data["reports"]["afterWorkloadRelease"] = snapshot(live.Get(), process.Get(), nullptr);
        if (data["status"] == "PASS" && data["reports"]["afterWorkloadRelease"]["complete"] != true)
            data["status"] = "BLOCKED";
    }
}
} // namespace

int main(int argc, char **argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout
            << "hw002a_debug_control --adapter hhhhhhhh:llllllll\nPrivate generated-control JSON on stdout. "
               "Exit 0 passing controls, 2 failed/incomplete, 3 software adapter.\n";
        return 0;
    }
    Json data = {{"control", "HW-002a DL-03/04"},
                 {"status", "BLOCKED"},
                 {"severityControl", "NOT_TESTED"},
                 {"heldReleaseControl", "NOT_TESTED"},
                 {"fullProcessLeakStatus", "NOT_TESTED"},
                 {"flags", static_cast<unsigned>(reportFlags)},
                 {"reports", Json::object()}};
    try {
        if (argc != 3 || std::string_view(argv[1]) != "--adapter")
            throw std::runtime_error("Expected --adapter hhhhhhhh:llllllll.");
        std::string id = argv[2];
        if (id.size() != 17 || id[8] != ':' || id.find_first_not_of("0123456789abcdefABCDEF:") != id.npos ||
            id.rfind(':') != 8 || id.find(':') != 8)
            throw std::runtime_error("Invalid adapter LUID.");
        std::transform(id.begin(), id.end(), id.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        data["adapter"] = id;
        run(id, data);
    } catch (const std::exception &error) {
        data["status"] = "FAIL";
        data["reason"] = error.what();
    }
    std::cout << data.dump(2, ' ', false, Json::error_handler_t::replace) << '\n';
    return data["status"] == "PASS" ? 0 : data["status"] == "SKIPPED" ? 3 : 2;
}
