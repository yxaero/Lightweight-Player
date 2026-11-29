#include "screen_brightness.hpp"

#include <objbase.h>
#include <oleauto.h>
#include <wbemidl.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace lp {
namespace {

template <class T> struct Com {
    T *p{};
    Com() = default;
    Com(const Com &) = delete;
    Com &operator=(const Com &) = delete;
    ~Com() { reset(); }
    void reset() {
        if (p)
            p->Release();
        p = nullptr;
    }
    T **out() {
        reset();
        return &p;
    }
    T *operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

struct Bstr {
    BSTR value;
    explicit Bstr(const wchar_t *text) : value(SysAllocString(text)) {}
    Bstr(const Bstr &) = delete;
    Bstr &operator=(const Bstr &) = delete;
    ~Bstr() { SysFreeString(value); }
};

struct Variant {
    VARIANT value;
    Variant() { VariantInit(&value); }
    Variant(const Variant &) = delete;
    Variant &operator=(const Variant &) = delete;
    ~Variant() { VariantClear(&value); }
};

// WMI calls normally return within milliseconds. A bounded enumeration wait keeps a stuck provider
// from holding the worker indefinitely.
constexpr long enumerationTimeoutMs = 5000;

enum class Outcome { Done, NoPanel, Error };

class Wmi {
  public:
    bool connect() {
        if (services_)
            return true;
        Com<IWbemLocator> locator;
        if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator,
                                    reinterpret_cast<void **>(locator.out()))))
            return false;
        Bstr space(L"ROOT\\WMI");
        if (FAILED(locator->ConnectServer(space.value, nullptr, nullptr, nullptr, 0, nullptr, nullptr,
                                          services_.out())))
            return false;
        // WMI rejects the process default identification level. Only this proxy is affected.
        if (FAILED(CoSetProxyBlanket(services_.p, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                                     RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr,
                                     EOAC_NONE))) {
            reset();
            return false;
        }
        return true;
    }

    // A failed call may mean the WMI service restarted. Reconnect on the next request.
    void reset() {
        signature_.reset();
        services_.reset();
        paths_.clear();
    }

    Outcome current(int &level) {
        Com<IEnumWbemClassObject> rows;
        if (!query(L"SELECT CurrentBrightness FROM WmiMonitorBrightness WHERE Active=TRUE", rows))
            return failed();
        Com<IWbemClassObject> row;
        ULONG count = 0;
        const HRESULT next = rows->Next(enumerationTimeoutMs, 1, row.out(), &count);
        if (next == WBEM_S_FALSE && !count)
            return Outcome::NoPanel;
        if (next != WBEM_S_NO_ERROR || !count)
            return failed();
        Variant value;
        if (FAILED(row->Get(L"CurrentBrightness", 0, &value.value, nullptr, nullptr)) ||
            FAILED(VariantChangeType(&value.value, &value.value, 0, VT_I4)))
            return failed();
        level = std::clamp(static_cast<int>(value.value.lVal), 0, 100);
        return Outcome::Done;
    }

    // Sets every active built-in panel. Laptops have one; the method is per panel instance.
    Outcome set(int level) {
        if (paths_.empty()) {
            const auto found = findPaths();
            if (found != Outcome::Done)
                return found;
        }
        if (!signature_) {
            Com<IWbemClassObject> methods;
            Bstr name(L"WmiMonitorBrightnessMethods");
            if (FAILED(services_->GetObject(name.value, 0, nullptr, methods.out(), nullptr)) ||
                FAILED(methods->GetMethod(L"WmiSetBrightness", 0, signature_.out(), nullptr)) || !signature_)
                return failed();
        }
        Bstr method(L"WmiSetBrightness");
        bool any = false;
        for (const auto &path : paths_) {
            Com<IWbemClassObject> input;
            if (FAILED(signature_->SpawnInstance(0, input.out())))
                return failed();
            Variant timeout, brightness;
            timeout.value.vt = VT_I4;
            timeout.value.lVal = 0;
            brightness.value.vt = VT_UI1;
            brightness.value.bVal = static_cast<BYTE>(std::clamp(level, 0, 100));
            if (FAILED(input->Put(L"Timeout", 0, &timeout.value, 0)) ||
                FAILED(input->Put(L"Brightness", 0, &brightness.value, 0)))
                return failed();
            Bstr object(path.c_str());
            if (SUCCEEDED(
                    services_->ExecMethod(object.value, method.value, 0, nullptr, input.p, nullptr, nullptr)))
                any = true;
        }
        return any ? Outcome::Done : failed();
    }

  private:
    Outcome failed() {
        reset();
        return Outcome::Error;
    }
    bool query(const wchar_t *text, Com<IEnumWbemClassObject> &rows) {
        Bstr language(L"WQL"), statement(text);
        return SUCCEEDED(services_->ExecQuery(language.value, statement.value,
                                              WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr,
                                              rows.out()));
    }
    Outcome findPaths() {
        Com<IEnumWbemClassObject> rows;
        if (!query(L"SELECT __PATH FROM WmiMonitorBrightnessMethods WHERE Active=TRUE", rows))
            return failed();
        for (int i = 0; i < 8; ++i) {
            Com<IWbemClassObject> row;
            ULONG count = 0;
            const HRESULT next = rows->Next(enumerationTimeoutMs, 1, row.out(), &count);
            if (next == WBEM_S_FALSE && !count)
                break;
            if (next != WBEM_S_NO_ERROR || !count)
                return failed();
            Variant path;
            if (SUCCEEDED(row->Get(L"__PATH", 0, &path.value, nullptr, nullptr)) &&
                path.value.vt == VT_BSTR && path.value.bstrVal)
                paths_.emplace_back(path.value.bstrVal);
        }
        return paths_.empty() ? Outcome::NoPanel : Outcome::Done;
    }

    Com<IWbemServices> services_;
    Com<IWbemClassObject> signature_;
    std::vector<std::wstring> paths_;
};

} // namespace

bool builtInDisplay(HMONITOR monitor) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!monitor || !GetMonitorInfoW(monitor, &info))
        return false;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    LONG status = ERROR_INSUFFICIENT_BUFFER;
    for (int attempt = 0; attempt < 3 && status == ERROR_INSUFFICIENT_BUFFER; ++attempt) {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
            return false;
        paths.resize(pathCount);
        modes.resize(modeCount);
        status = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(),
                                    nullptr);
        paths.resize(pathCount);
    }
    if (status != ERROR_SUCCESS)
        return false;
    for (const auto &path : paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof(source);
        source.header.adapterId = path.sourceInfo.adapterId;
        source.header.id = path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS ||
            _wcsicmp(source.viewGdiDeviceName, info.szDevice) != 0)
            continue;
        switch (path.targetInfo.outputTechnology) {
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL:
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED:
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_UDI_EMBEDDED:
        case DISPLAYCONFIG_OUTPUT_TECHNOLOGY_LVDS:
            return true;
        default:
            break;
        }
    }
    return false;
}

// Shared with the worker so a worker stuck inside a WMI call can be left behind at exit without
// touching freed memory.
struct ScreenBrightness::Shared {
    HWND window{};
    UINT message{};
    std::mutex mutex;
    std::condition_variable wake;
    HMONITOR monitor{};
    bool refresh{}, stop{}, started{}, finished{};
    std::optional<int> level;
    unsigned tag{};

    void post(WPARAM result, int value, unsigned forTag) const {
        PostMessageW(window, message, result,
                     static_cast<LPARAM>((static_cast<ULONG_PTR>(forTag) << 8) |
                                         static_cast<ULONG_PTR>(value & 0xff)));
    }

    static WPARAM result(Outcome outcome) {
        return outcome == Outcome::Done ? Level : outcome == Outcome::NoPanel ? Unavailable : Failed;
    }

    static void run(std::shared_ptr<Shared> self) {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        {
            Wmi wmi;
            for (;;) {
                HMONITOR monitor{};
                std::optional<int> level;
                bool refresh = false;
                unsigned tag = 0;
                {
                    std::unique_lock lock(self->mutex);
                    self->wake.wait(lock, [&] { return self->stop || self->refresh || self->level; });
                    if (self->stop)
                        break;
                    monitor = self->monitor;
                    level = std::exchange(self->level, std::nullopt);
                    refresh = std::exchange(self->refresh, false);
                    tag = self->tag;
                }
                if (!builtInDisplay(monitor)) {
                    self->post(Unavailable, 0, tag);
                    continue;
                }
                if (!wmi.connect()) {
                    self->post(Failed, 0, tag);
                    continue;
                }
                if (level) {
                    const auto outcome = wmi.set(*level);
                    self->post(result(outcome), outcome == Outcome::Done ? *level : 0, tag);
                } else if (refresh) {
                    int value = 0;
                    const auto outcome = wmi.current(value);
                    self->post(result(outcome), value, tag);
                }
            }
        }
        if (SUCCEEDED(com))
            CoUninitialize();
        std::lock_guard lock(self->mutex);
        self->finished = true;
        self->wake.notify_all();
    }
};

ScreenBrightness::ScreenBrightness(HWND window, UINT message) : shared_(std::make_shared<Shared>()) {
    shared_->window = window;
    shared_->message = message;
}

ScreenBrightness::~ScreenBrightness() {
    std::unique_lock lock(shared_->mutex);
    shared_->stop = true;
    shared_->wake.notify_all();
    if (!shared_->started)
        return;
    // A WMI call has no timeout of its own. Do not hold up closing the player for one: a worker still
    // inside a call keeps its own reference to the shared state and ends when the call returns.
    shared_->wake.wait_for(lock, std::chrono::milliseconds(300), [this] { return shared_->finished; });
}

void ScreenBrightness::refresh(HMONITOR monitor, unsigned tag) { request(monitor, -1, tag); }
void ScreenBrightness::set(HMONITOR monitor, int level, unsigned tag) {
    request(monitor, std::clamp(level, 0, 100), tag);
}

void ScreenBrightness::request(HMONITOR monitor, int level, unsigned tag) {
    std::lock_guard lock(shared_->mutex);
    if (shared_->stop)
        return;
    shared_->monitor = monitor;
    shared_->tag = tag;
    if (level >= 0)
        shared_->level = level;
    else
        shared_->refresh = true;
    if (!shared_->started) {
        try {
            std::thread(Shared::run, shared_).detach();
            shared_->started = true;
        } catch (...) {
            shared_->post(Failed, 0, tag);
            return;
        }
    }
    shared_->wake.notify_one();
}

} // namespace lp
