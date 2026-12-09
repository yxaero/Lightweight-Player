#include "screen_brightness.hpp"
#include "mouse_brightness_policy.hpp"

#include <objbase.h>
#include <oleauto.h>
#include <powerbase.h>
#include <setupapi.h>
#include <wbemidl.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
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
        instance_.clear();
        methodPath_.clear();
    }

    Outcome select(const std::wstring &device, int &level) {
        instance_.clear();
        methodPath_.clear();
        std::wstring name;
        Com<IWbemClassObject> reading, method;
        auto found =
            find(L"SELECT InstanceName, CurrentBrightness FROM WmiMonitorBrightness WHERE Active=TRUE",
                 device, true, reading, name);
        if (found != Outcome::Done)
            return found;
        std::wstring exact;
        found =
            find(L"SELECT * FROM WmiMonitorBrightnessMethods WHERE Active=TRUE", name, false, method, exact);
        if (found != Outcome::Done)
            return found;
        Variant path;
        if (!getString(method.p, L"__PATH", path))
            return failed();
        instance_ = std::move(name);
        methodPath_ = path.value.bstrVal;
        return readLevel(reading.p, level);
    }

    Outcome set(int requested, int &actual) {
        if (methodPath_.empty())
            return Outcome::NoPanel;
        if (!signature_) {
            Com<IWbemClassObject> methods;
            Bstr name(L"WmiMonitorBrightnessMethods");
            if (FAILED(services_->GetObject(name.value, 0, nullptr, methods.out(), nullptr)) ||
                FAILED(methods->GetMethod(L"WmiSetBrightness", 0, signature_.out(), nullptr)) || !signature_)
                return failed();
        }
        Com<IWbemClassObject> input, output;
        if (FAILED(signature_->SpawnInstance(0, input.out())))
            return failed();
        Variant timeout, brightness;
        timeout.value.vt = VT_I4;
        timeout.value.lVal = 0;
        brightness.value.vt = VT_UI1;
        brightness.value.bVal = static_cast<BYTE>(requested);
        if (FAILED(input->Put(L"Timeout", 0, &timeout.value, 0)) ||
            FAILED(input->Put(L"Brightness", 0, &brightness.value, 0)))
            return failed();
        Bstr object(methodPath_.c_str()), method(L"WmiSetBrightness");
        if (FAILED(services_->ExecMethod(object.value, method.value, 0, nullptr, input.p, output.out(),
                                         nullptr)))
            return failed();
        // Some Windows providers declare no output parameters. Always read the actual panel back.
        if (output) {
            Variant code;
            const auto hr = output->Get(L"ReturnValue", 0, &code.value, nullptr, nullptr);
            if (hr != static_cast<HRESULT>(WBEM_E_NOT_FOUND)) {
                if (FAILED(hr))
                    return failed();
                if (code.value.vt == VT_BOOL) {
                    if (code.value.boolVal == VARIANT_FALSE)
                        return failed();
                } else if (FAILED(VariantChangeType(&code.value, &code.value, 0, VT_UI4)) ||
                           code.value.ulVal != 0)
                    return failed();
            }
        }
        Com<IWbemClassObject> reading;
        std::wstring name;
        const auto found =
            find(L"SELECT InstanceName, CurrentBrightness FROM WmiMonitorBrightness WHERE Active=TRUE",
                 instance_, false, reading, name);
        return found == Outcome::Done ? readLevel(reading.p, actual) : found;
    }

  private:
    Outcome failed() {
        reset();
        return Outcome::Error;
    }
    static bool getString(IWbemClassObject *row, const wchar_t *key, Variant &value) {
        return SUCCEEDED(row->Get(key, 0, &value.value, nullptr, nullptr)) && value.value.vt == VT_BSTR &&
               value.value.bstrVal && *value.value.bstrVal;
    }
    Outcome readLevel(IWbemClassObject *row, int &level) {
        Variant value;
        if (FAILED(row->Get(L"CurrentBrightness", 0, &value.value, nullptr, nullptr)) ||
            FAILED(VariantChangeType(&value.value, &value.value, 0, VT_I4)) || value.value.lVal < 0 ||
            value.value.lVal > 100)
            return failed();
        level = static_cast<int>(value.value.lVal);
        return Outcome::Done;
    }
    // Select only a unique instance. WMI appends a numeric instance suffix to the PnP device ID.
    Outcome find(const wchar_t *sql, const std::wstring &id, bool allowSuffix, Com<IWbemClassObject> &match,
                 std::wstring &name) {
        Com<IEnumWbemClassObject> rows;
        Bstr language(L"WQL"), statement(sql);
        if (FAILED(services_->ExecQuery(language.value, statement.value,
                                        WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr,
                                        rows.out())))
            return failed();
        for (int i = 0; i < 64; ++i) {
            Com<IWbemClassObject> row;
            ULONG count{};
            const auto hr = rows->Next(enumerationTimeoutMs, 1, row.out(), &count);
            if (hr == WBEM_S_FALSE && !count)
                return match ? Outcome::Done : Outcome::NoPanel;
            if (hr != WBEM_S_NO_ERROR || !count)
                return failed();
            Variant identity;
            if (!getString(row.p, L"InstanceName", identity))
                return failed();
            const std::wstring_view candidate(identity.value.bstrVal);
            if (candidate.size() < id.size() || _wcsnicmp(candidate.data(), id.c_str(), id.size()) != 0)
                continue;
            const auto suffix = candidate.substr(id.size());
            if (!suffix.empty() && (!allowSuffix || suffix.front() != L'_' || suffix.size() == 1 ||
                                    suffix.find_first_not_of(L"0123456789", 1) != std::wstring_view::npos))
                continue;
            if (match)
                return Outcome::NoPanel;
            match.p = std::exchange(row.p, nullptr);
            name = candidate;
        }
        return Outcome::NoPanel;
    }

    Com<IWbemServices> services_;
    Com<IWbemClassObject> signature_;
    std::wstring instance_, methodPath_;
};

std::wstring deviceInstance(const wchar_t *path) {
    struct DeviceSet {
        HDEVINFO handle = SetupDiCreateDeviceInfoList(nullptr, nullptr);
        ~DeviceSet() {
            if (handle != INVALID_HANDLE_VALUE)
                SetupDiDestroyDeviceInfoList(handle);
        }
    } devices;
    SP_DEVICE_INTERFACE_DATA iface{};
    iface.cbSize = sizeof(iface);
    if (devices.handle == INVALID_HANDLE_VALUE ||
        !SetupDiOpenDeviceInterfaceW(devices.handle, path, 0, &iface))
        return {};
    SP_DEVINFO_DATA device{};
    device.cbSize = sizeof(device);
    DWORD required{};
    // SetupAPI fills the owning device even for the size-only interface detail query.
    if (!SetupDiGetDeviceInterfaceDetailW(devices.handle, &iface, nullptr, 0, &required, &device) &&
        GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return {};
    wchar_t id[MAX_PATH]{};
    return SetupDiGetDeviceInstanceIdW(devices.handle, &device, id, MAX_PATH, nullptr) ? id : L"";
}

std::wstring panelForDisplay(HMONITOR monitor) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!monitor || !GetMonitorInfoW(monitor, &info))
        return {};
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    LONG status = ERROR_INSUFFICIENT_BUFFER;
    for (int attempt = 0; attempt < 3 && status == ERROR_INSUFFICIENT_BUFFER; ++attempt) {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
            return {};
        paths.resize(pathCount);
        modes.resize(modeCount);
        status = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(),
                                    nullptr);
        paths.resize(pathCount);
    }
    if (status != ERROR_SUCCESS)
        return {};
    std::wstring panel;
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
            break;
        default:
            return {};
        }
        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
        target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        target.header.size = sizeof(target);
        target.header.adapterId = path.targetInfo.adapterId;
        target.header.id = path.targetInfo.id;
        if (!panel.empty() || DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS)
            return {};
        panel = deviceInstance(target.monitorDevicePath);
        if (panel.empty())
            return {};
    }
    return panel;
}

} // namespace

// Shared with the worker so a worker stuck inside a WMI call can be left behind at exit without
// touching freed memory.
struct ScreenBrightness::Shared {
    struct Request {
        HMONITOR monitor{};
        unsigned tag{};
        std::optional<int> level;
        bool mouseRefresh{};
    };
    HWND window{};
    UINT message{};
    std::mutex mutex;
    std::condition_variable wake;
    std::optional<Request> pending;
    HMONITOR monitor{};
    unsigned tag{};
    bool stop{}, started{}, finished{};

    bool current(const Request &req) const { return !stop && monitor == req.monitor && tag == req.tag; }
    void postLocked(Outcome outcome, int value, unsigned forTag) const {
        const WPARAM result = outcome == Outcome::Done      ? Level
                              : outcome == Outcome::NoPanel ? Unavailable
                                                            : Failed;
        PostMessageW(window, message, result,
                     static_cast<LPARAM>((static_cast<ULONG_PTR>(forTag) << 8) |
                                         static_cast<ULONG_PTR>(value & 0xff)));
    }

    static void run(std::shared_ptr<Shared> self) {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        {
            Wmi wmi;
            std::wstring selected;
            unsigned selectedTag{};
            for (;;) {
                Request req;
                {
                    std::unique_lock lock(self->mutex);
                    self->wake.wait(lock, [&] { return self->stop || self->pending; });
                    if (self->stop)
                        break;
                    req = *self->pending;
                    self->pending.reset();
                }
                // Only a new mouse gesture needs the platform check. A successful baseline binds
                // subsequent writes to the same tagged panel in the usual way.
                if (req.mouseRefresh &&
                    mouseUsesVolumeOnBothSides(PowerDeterminePlatformRoleEx(POWER_PLATFORM_ROLE_V2),
                                               GetSystemMetrics(SM_DIGITIZER))) {
                    selected.clear();
                    std::lock_guard lock(self->mutex);
                    if (self->current(req))
                        self->postLocked(Outcome::NoPanel, 0, req.tag);
                    continue;
                }
                const auto panel = panelForDisplay(req.monitor);
                Outcome outcome = Outcome::NoPanel;
                int value{};
                if (!panel.empty()) {
                    if (FAILED(com) || !wmi.connect()) {
                        outcome = Outcome::Error;
                    } else if (!req.level) {
                        selected.clear();
                        outcome = wmi.select(panel, value);
                        if (outcome == Outcome::Done) {
                            selected = panel;
                            selectedTag = req.tag;
                        }
                    } else if (selected == panel && selectedTag == req.tag) {
                        {
                            std::lock_guard lock(self->mutex);
                            if (!self->current(req) || self->pending)
                                continue;
                        }
                        outcome = wmi.set(*req.level, value);
                    }
                }
                std::lock_guard lock(self->mutex);
                if (self->current(req))
                    self->postLocked(outcome, value, req.tag);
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

void ScreenBrightness::cancel() {
    std::lock_guard lock(shared_->mutex);
    shared_->monitor = nullptr;
    shared_->pending.reset();
}

void ScreenBrightness::refresh(HMONITOR monitor, unsigned tag) { request(monitor, -1, tag); }
void ScreenBrightness::refreshForMouse(HMONITOR monitor, unsigned tag) { request(monitor, -1, tag, true); }
void ScreenBrightness::set(HMONITOR monitor, int level, unsigned tag) {
    request(monitor, std::clamp(level, 0, 100), tag);
}

void ScreenBrightness::request(HMONITOR monitor, int level, unsigned tag, bool mouseRefresh) {
    std::lock_guard lock(shared_->mutex);
    if (shared_->stop)
        return;
    shared_->monitor = monitor;
    shared_->tag = tag;
    shared_->pending =
        Shared::Request{monitor, tag, level >= 0 ? std::optional<int>(level) : std::nullopt, mouseRefresh};
    if (!shared_->started) {
        try {
            std::thread(Shared::run, shared_).detach();
            shared_->started = true;
        } catch (...) {
            shared_->postLocked(Outcome::Error, 0, tag);
            return;
        }
    }
    shared_->wake.notify_one();
}

} // namespace lp
