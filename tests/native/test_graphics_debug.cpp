#include "graphics_debug.hpp"

#include <cstring>
#include <iostream>

namespace model {
using probe::graphics_debug::Counts;

struct Queue {
    Counts totals{1, 1, 0, 0};
    D3D11_MESSAGE_SEVERITY severity = D3D11_MESSAGE_SEVERITY_INFO;
    HRESULT getResult = S_OK;
    SIZE_T length = sizeof(D3D11_MESSAGE) + 5;
    bool invalidDescription = false;
    bool advanceDuringRead = false;
};

Counts counts(Queue *queue) { return queue->totals; }

HRESULT read(Queue *queue, UINT64 index, D3D11_MESSAGE *message, SIZE_T *size) {
    if (!message) {
        *size = queue->length;
        return S_FALSE;
    }
    if (FAILED(queue->getResult))
        return queue->getResult;
    if (index >= queue->totals.visible || *size != sizeof(*message) + 5)
        return E_INVALIDARG;
    auto *description = reinterpret_cast<char *>(message + 1);
    std::memcpy(description, "test", 5);
    *message = {D3D11_MESSAGE_CATEGORY_EXECUTION, queue->severity, D3D11_MESSAGE_ID_UNKNOWN, description,
                queue->invalidDescription ? 6u : 5u};
    if (queue->advanceDuringRead)
        ++queue->totals.stored;
    return S_OK;
}
} // namespace model

int main() {
    using namespace probe::graphics_debug;
    int failures = 0;
    const auto check = [&](bool pass, const char *name) {
        if (!pass) {
            std::cerr << name << '\n';
            ++failures;
        }
    };
    const auto observe = [](model::Queue input) {
        Counts start;
        return drain<D3D11_MESSAGE>(&input, start);
    };
    model::Queue q;
    auto clean = observe(q);
    check(clean["status"] == "PASS" && clean["complete"] == true && clean["severity"]["info"] == 1 &&
              clean["messages"][0]["description"] == "test",
          "complete informational record is attributable");
    for (auto severity :
         {D3D11_MESSAGE_SEVERITY_CORRUPTION, D3D11_MESSAGE_SEVERITY_ERROR, D3D11_MESSAGE_SEVERITY_WARNING}) {
        q.severity = severity;
        check(observe(q)["status"] == "FAIL", "each actionable severity fails the interval");
    }
    q = {};
    q.totals.stored = 2;
    auto filtered = observe(q);
    check(filtered["status"] == "BLOCKED" && filtered["retrievalFiltered"] == 1, "retrieval filter loss");
    q = {};
    q.totals.denied = 1;
    check(observe(q)["status"] == "BLOCKED", "storage filter loss");
    q = {};
    q.totals.discarded = 1;
    check(observe(q)["status"] == "BLOCKED", "queue discard");
    q = {};
    q.getResult = E_FAIL;
    auto unreadable = observe(q);
    check(unreadable["status"] == "BLOCKED" && unreadable["unreadable"][0]["hresult"] == "0x80004005",
          "message read failure is preserved");
    q = {};
    q.length = 4097;
    check(observe(q)["unreadable"].size() == 1, "oversized record");
    q = {};
    q.invalidDescription = true;
    check(observe(q)["status"] == "BLOCKED", "truncated description");
    q = {};
    q.advanceDuringRead = true;
    check(observe(q)["status"] == "BLOCKED", "queue mutation during read");
    q = {};
    q.totals = {513, 513, 0, 0};
    auto bounded = observe(q);
    check(bounded["status"] == "BLOCKED" && bounded["skippedByBound"] == 1 &&
              bounded["messages"].size() == 512,
          "record limit stays observable");
    q = {};
    Counts cursor;
    auto first = drain<D3D11_MESSAGE>(&q, cursor);
    q.totals = {2, 2, 0, 0};
    auto second = drain<D3D11_MESSAGE>(&q, cursor);
    check(first["messages"].size() == 1 && second["messages"].size() == 1 && second["status"] == "PASS",
          "each interval reads only newly visible records");
    q.totals = {};
    check(drain<D3D11_MESSAGE>(&q, cursor)["status"] == "BLOCKED", "queue reset between intervals");
    probe::Json row = {{"producer", guidText(DXGI_DEBUG_DXGI)},
                       {"severity", "warning"},
                       {"description", " Live Object at 0x123, Refcount: 1."}};
    const auto heldDetail = row;
    check(liveRecord(row) == LiveRecord::ExternalReference && !unexpectedReportMessage(row),
          "recognizable external detail");
    row["description"] = "Live Object at 0x123, Refcount: 0.";
    check(liveRecord(row) != LiveRecord::ExternalReference,
          "zero external reference cannot calibrate a positive control");
    row["description"] = "Live Producer at 0x123, Refcount: 2.";
    const auto baseline = probe::Json::array({row});
    const auto held = probe::Json::array({row, heldDetail});
    check(liveRecord(row) != LiveRecord::ExternalReference,
          "producer bookkeeping cannot calibrate a positive control");
    row["description"] = "Diagnostic warning unrelated to lifetime";
    check(unexpectedReportMessage(row), "other warnings during reporting fail");
    row["producer"] = guidText(DXGI_DEBUG_APP);
    row["description"] = "Live Object at 0x123, Refcount: 1.";
    check(liveRecord(row) == LiveRecord::Unknown && unexpectedReportMessage(row),
          "application text cannot simulate a runtime detail");
    const auto status = [](const auto &before, const auto &during, const auto &after) {
        return std::string_view(compareLiveOutput(before, during, after));
    };
    check(status(baseline, held, baseline) == "PASS",
          "a calibrated, attributable report returns to baseline");
    check(status(baseline, held, held) == "FAIL", "an extra external reference remains at shutdown");
    check(status(baseline, baseline, baseline) == "BLOCKED", "an unchanged report needs a positive control");
    row = {{"producer", guidText(DXGI_DEBUG_DXGI)},
           {"severity", "info"},
           {"description", "Unrelated information"}};
    const auto incidental = probe::Json::array({row});
    check(status(incidental, held, incidental) == "BLOCKED",
          "matching incidental information cannot prove shutdown");
    auto mixed = baseline;
    mixed.push_back(row);
    check(status(mixed, held, mixed) == "BLOCKED", "interleaved unattributed messages need review");
    row["description"] = "Reporting live objects";
    const auto header = probe::Json::array({row});
    check(status(header, held, header) == "BLOCKED",
          "a header alone does not establish detailed report output");
    row["description"] = "No live objects.";
    row["producer"] = guidText(DXGI_DEBUG_D3D11);
    const auto otherProducer = probe::Json::array({row});
    check(status(otherProducer, held, otherProducer) == "BLOCKED",
          "positive control and baseline require the same producer");
    row["producer"] = guidText(DXGI_DEBUG_APP);
    const auto app = probe::Json::array({row});
    check(status(app, held, app) == "BLOCKED", "application-generated zero is not a runtime report");
    return failures != 0;
}
