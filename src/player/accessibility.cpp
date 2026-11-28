#include "accessibility.hpp"

#include <commctrl.h>
#include <uiautomation.h>

#include <array>
#include <atomic>
#include <cmath>
#include <new>

namespace lp::accessibility {
namespace {
constexpr wchar_t providerKey[] = L"LightweightPlayer.AccessibilityProvider";

class ControlProvider final : public IRawElementProviderSimple,
                              public IInvokeProvider,
                              public IRangeValueProvider {
  public:
    ControlProvider(HWND window, bool slider, bool seek)
        : window_(window), slider_(slider), units_(seek ? 10 : 1) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        if (id == __uuidof(IUnknown) || id == __uuidof(IRawElementProviderSimple))
            *out = static_cast<IRawElementProviderSimple *>(this);
        else if (!slider_ && id == __uuidof(IInvokeProvider))
            *out = static_cast<IInvokeProvider *>(this);
        else if (slider_ && id == __uuidof(IRangeValueProvider))
            *out = static_cast<IRangeValueProvider *>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG left = --references_;
        if (!left)
            delete this;
        return left;
    }
    void disconnect() {
        window_ = nullptr;
        UiaDisconnectProvider(this);
    }
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions *out) override {
        if (!out)
            return E_POINTER;
        // Marshal UI work into the player's STA where HWND state and command dispatch are owned.
        // Windows defines ProviderOptions as combinable flags.
        // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
        *out = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider |
                                            ProviderOptions_UseComThreading);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple **out) override {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        HWND window = window_;
        return window ? UiaHostProviderFromHwnd(window, out) : UIA_E_ELEMENTNOTAVAILABLE;
    }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown **out) override {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        if (!window_)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (pattern == UIA_InvokePatternId && !slider_)
            *out = static_cast<IInvokeProvider *>(this);
        if (pattern == UIA_RangeValuePatternId && slider_)
            *out = static_cast<IRangeValueProvider *>(this);
        if (*out)
            AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property, VARIANT *out) override {
        if (!out)
            return E_POINTER;
        VariantInit(out);
        HWND window = window_;
        if (!window)
            return UIA_E_ELEMENTNOTAVAILABLE;
        auto setBool = [&](bool value) {
            out->vt = VT_BOOL;
            out->boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
        };
        switch (property) {
        case UIA_ControlTypePropertyId:
            out->vt = VT_I4;
            out->lVal = slider_ ? UIA_SliderControlTypeId : UIA_ButtonControlTypeId;
            break;
        case UIA_NamePropertyId: {
            std::array<wchar_t, 1024> label{};
            int length = GetWindowTextW(window, label.data(), static_cast<int>(label.size()));
            out->bstrVal = SysAllocStringLen(label.data(), static_cast<UINT>(length));
            if (!out->bstrVal)
                return E_OUTOFMEMORY;
            out->vt = VT_BSTR;
            break;
        }
        case UIA_IsControlElementPropertyId:
        case UIA_IsContentElementPropertyId:
            setBool(true);
            break;
        case UIA_IsEnabledPropertyId:
            setBool(IsWindowEnabled(window));
            break;
        case UIA_IsKeyboardFocusablePropertyId:
            setBool(IsWindowEnabled(window) && (GetWindowLongPtrW(window, GWL_STYLE) & WS_TABSTOP));
            break;
        case UIA_IsInvokePatternAvailablePropertyId:
            setBool(!slider_);
            break;
        case UIA_IsRangeValuePatternAvailablePropertyId:
            setBool(slider_);
            break;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke() override {
        HWND window = window_;
        if (!window)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (!IsWindowEnabled(window))
            return UIA_E_ELEMENTNOTENABLED;
        // A button may open a modal picker or close the player. Return before the command runs.
        return PostMessageW(window, BM_CLICK, 0, 0) ? S_OK : UIA_E_ELEMENTNOTAVAILABLE;
    }
    HRESULT STDMETHODCALLTYPE SetValue(double value) override {
        HWND window = window_;
        if (!window)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (!IsWindowEnabled(window))
            return UIA_E_ELEMENTNOTENABLED;
        if (!std::isfinite(value) || value < 0 || value > 100)
            return E_INVALIDARG;
        HWND parent = GetParent(window);
        if (!parent)
            return UIA_E_ELEMENTNOTAVAILABLE;
        int pos = static_cast<int>(std::lround(value * units_));
        SendMessageW(window, TBM_SETPOS, FALSE, pos);
        SendMessageW(parent, WM_HSCROLL, MAKEWPARAM(TB_THUMBPOSITION, pos), reinterpret_cast<LPARAM>(window));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Value(double *out) override {
        if (!out)
            return E_POINTER;
        HWND window = window_;
        if (!window)
            return UIA_E_ELEMENTNOTAVAILABLE;
        *out = static_cast<double>(SendMessageW(window, TBM_GETPOS, 0, 0)) / units_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL *out) override {
        if (!out)
            return E_POINTER;
        HWND window = window_;
        if (!window)
            return UIA_E_ELEMENTNOTAVAILABLE;
        *out = !IsWindowEnabled(window);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_Maximum(double *out) override { return rangeNumber(out, 100); }
    HRESULT STDMETHODCALLTYPE get_Minimum(double *out) override { return rangeNumber(out, 0); }
    HRESULT STDMETHODCALLTYPE get_LargeChange(double *out) override {
        return trackStep(out, TBM_GETPAGESIZE);
    }
    HRESULT STDMETHODCALLTYPE get_SmallChange(double *out) override {
        return trackStep(out, TBM_GETLINESIZE);
    }

  private:
    std::atomic<ULONG> references_{1}; // The HWND property owns the initial reference through WM_NCDESTROY.
    std::atomic<HWND> window_;
    const bool slider_;
    const int units_;
    HRESULT rangeNumber(double *out, double value) const {
        if (!out)
            return E_POINTER;
        if (!window_)
            return UIA_E_ELEMENTNOTAVAILABLE;
        *out = value;
        return S_OK;
    }
    HRESULT trackStep(double *out, UINT msg) const {
        if (!out)
            return E_POINTER;
        HWND window = window_;
        if (!window)
            return UIA_E_ELEMENTNOTAVAILABLE;
        *out = static_cast<double>(SendMessageW(window, msg, 0, 0)) / units_;
        return S_OK;
    }
};
} // namespace

bool getObject(HWND window, WPARAM wp, LPARAM lp, bool slider, bool seek, LRESULT &result) {
    if (static_cast<LONG>(lp) != UiaRootObjectId)
        return false;
    result = 0;
    auto *provider = static_cast<ControlProvider *>(GetPropW(window, providerKey));
    if (!provider) {
        provider = new (std::nothrow) ControlProvider(window, slider, seek);
        if (!provider)
            return true;
        if (!SetPropW(window, providerKey, provider)) {
            provider->Release();
            return true;
        }
    }
    result = UiaReturnRawElementProvider(window, wp, lp, provider);
    return true;
}
void detach(HWND window) {
    if (auto *provider = static_cast<ControlProvider *>(RemovePropW(window, providerKey))) {
        provider->disconnect();
        provider->Release();
    }
}
} // namespace lp::accessibility
