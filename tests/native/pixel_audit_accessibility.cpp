#include <uiautomation.h>
#include <windows.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

using Microsoft::WRL::ComPtr;

namespace {
struct Text {
    BSTR value{};
    ~Text() { SysFreeString(value); }
    std::wstring str() const { return value ? std::wstring(value, SysStringLen(value)) : std::wstring{}; }
};
BOOL CALLBACK findStockCancel(HWND child, LPARAM data) {
    wchar_t cls[48]{};
    GetClassNameW(child, cls, ARRAYSIZE(cls));
    if (GetDlgCtrlID(child) != IDCANCEL || !IsWindowVisible(child) || std::wstring_view(cls) != L"Button")
        return TRUE;
    *reinterpret_cast<HWND *>(data) = child;
    return FALSE;
}
const char *flag(bool value) { return value ? "true" : "false"; }
} // namespace

int wmain(int argc, wchar_t **argv) {
    if (argc != 5 || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
        return 2;
    struct Uninit {
        ~Uninit() { CoUninitialize(); }
    } uninit;
    const auto pid = static_cast<DWORD>(std::wcstoul(argv[1], nullptr, 10));
    auto handle = reinterpret_cast<HWND>(std::wcstoull(argv[2], nullptr, 10));
    const std::wstring_view kind(argv[3]);
    DWORD actual{};
    if (!pid || !GetWindowThreadProcessId(handle, &actual) || actual != pid)
        return 3;
    if (kind == L"stock") {
        HWND cancel{};
        EnumChildWindows(handle, findStockCancel, reinterpret_cast<LPARAM>(&cancel));
        if (!cancel || !GetWindowThreadProcessId(cancel, &actual) || actual != pid)
            return 4;
        handle = cancel;
    }
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationElement> node;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(automation.GetAddressOf()))) ||
        FAILED(automation->ElementFromHandle(handle, node.GetAddressOf())))
        return 5;
    CONTROLTYPEID role{};
    Text name, value, document;
    node->get_CurrentControlType(&role);
    node->get_CurrentName(&name.value);
    ComPtr<IUIAutomationInvokePattern> invoke;
    ComPtr<IUIAutomationValuePattern> val;
    ComPtr<IUIAutomationTextPattern> text;
    node->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(invoke.GetAddressOf()));
    node->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(val.GetAddressOf()));
    node->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(text.GetAddressOf()));
    BOOL readonly{};
    if (val) {
        val->get_CurrentValue(&value.value);
        val->get_CurrentIsReadOnly(&readonly);
    }
    ComPtr<IUIAutomationTextRange> range;
    if (text && SUCCEEDED(text->get_DocumentRange(range.GetAddressOf())) && range)
        range->GetText(-1, &document.value);
    std::wstring words = document.str();
    while (!words.empty() && (words.back() == L'\r' || words.back() == L'\n'))
        words.pop_back();
    const bool isReadOnly = (GetWindowLongW(handle, GWL_STYLE) & ES_READONLY) && (!val || readonly);
    const bool exactValue = val && value.str() == argv[4], exactText = text && words == argv[4];
    const bool isOk = name.str() == L"OK";
    const bool body = kind == L"body";
    bool good = body ? (role == UIA_EditControlTypeId || role == UIA_DocumentControlTypeId) && isReadOnly &&
                           (exactText || exactValue)
                     : role == UIA_ButtonControlTypeId && invoke && (kind == L"stock" || isOk);
    if (kind == L"invoke" && good)
        good = SUCCEEDED(invoke->Invoke());
    std::printf(
        "{\"role\":%d,\"id\":%d,\"okName\":%s,\"invoke\":%s,\"valueAvailable\":%s,\"textAvailable\":%s,"
        "\"matchesValue\":%s,\"matchesText\":%s,\"readOnly\":%s,\"valid\":%s}\n",
        role, GetDlgCtrlID(handle), flag(isOk), flag(static_cast<bool>(invoke)), flag(static_cast<bool>(val)),
        flag(static_cast<bool>(text)), flag(exactValue), flag(exactText), flag(isReadOnly), flag(good));
    return 0;
}
