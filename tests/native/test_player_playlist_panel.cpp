#include "playlist_panel.hpp"

#include <commctrl.h>
#include <cstdio>
#include <thread>
#include <uiautomation.h>
#include <wrl/client.h>

namespace {
using Microsoft::WRL::ComPtr;
std::wstring nameOf(IUIAutomationElement *element) {
    BSTR bstr{};
    if (FAILED(element->get_CurrentName(&bstr)))
        return {};
    std::wstring result = bstr ? bstr : L"";
    SysFreeString(bstr);
    return result;
}
bool inspect(HWND window, const std::vector<std::wstring> &expected) {
    ComPtr<IUIAutomation> client;
    ComPtr<IUIAutomationElement> root;
    ComPtr<IUIAutomationCondition> all;
    ComPtr<IUIAutomationElementArray> children;
    int count{};
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(client.GetAddressOf()))) ||
        FAILED(client->ElementFromHandle(window, &root)) || FAILED(client->CreateTrueCondition(&all)) ||
        FAILED(root->FindAll(TreeScope_Descendants, all.Get(), &children)) ||
        FAILED(children->get_Length(&count)))
        return false;
    bool selected = false, close = false, play = false;
    std::vector<std::wstring> rows;
    for (int i = 0; i < count; ++i) {
        ComPtr<IUIAutomationElement> child;
        CONTROLTYPEID type{};
        if (FAILED(children->GetElement(i, &child)) || FAILED(child->get_CurrentControlType(&type)))
            return false;
        const auto name = nameOf(child.Get());
        if (type == UIA_ListControlTypeId && name == L"Playlist") {
            ComPtr<IUIAutomationSelectionPattern> pattern;
            ComPtr<IUIAutomationElementArray> selection;
            ComPtr<IUIAutomationElement> item;
            int size{};
            selected = SUCCEEDED(child->GetCurrentPatternAs(UIA_SelectionPatternId,
                                                            IID_PPV_ARGS(pattern.GetAddressOf()))) &&
                       pattern && SUCCEEDED(pattern->GetCurrentSelection(&selection)) &&
                       SUCCEEDED(selection->get_Length(&size)) && size == 1 &&
                       SUCCEEDED(selection->GetElement(0, &item)) && nameOf(item.Get()) == expected[2];
        } else if (type == UIA_ListItemControlTypeId)
            rows.push_back(name);
        else if (type == UIA_ButtonControlTypeId) {
            close |= name == L"Close playlist";
            play |= name == L"Play selected";
        }
    }
    if (!selected || !close || !play || rows != expected)
        std::fprintf(stderr, "UIA elements=%d namedButtons=%d listSelection=%d orderedRows=%zu\n", count,
                     close && play, selected, rows.size());
    return selected && close && play && rows == expected;
}
LRESULT CALLBACK procedure(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_TIMER)
        PostMessageW(w, WM_CLOSE, 0, 0);
    if (m == WM_DESTROY)
        PostQuitMessage(0);
    return DefWindowProcW(w, m, wp, lp);
}
} // namespace

// The off-screen host stays inactive while a separate COM apartment inspects its actual providers.
int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return 1;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    INITCOMMONCONTROLSEX common{sizeof(common), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&common);
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpszClassName = L"GeneratedPlaylistPanelObserver";
    wc.lpfnWndProc = procedure;
    if (!RegisterClassW(&wc))
        return 1;
    const int x = GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN) + 64;
    auto host = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Generated playlist",
                                WS_POPUP, x, 0, 960, 540, nullptr, nullptr, instance, nullptr);
    lp::ui::PlaylistPanel panel;
    int activated = -1, calls = 0, dismissed = 0;
    if (!host || !panel.create(
                     host,
                     [&](size_t i) {
                         activated = static_cast<int>(i);
                         ++calls;
                     },
                     [&] { ++dismissed; }))
        return 1;
    const auto window = FindWindowExW(host, nullptr, L"LightweightPlayerPlaylist", nullptr);
    const auto list = FindWindowExW(window, nullptr, L"LISTBOX", nullptr);
    if (!window || !list)
        return 1;
    const std::vector<std::wstring> labels{L"Clip & \u03a9 2.mkv", L"Clip 10.mkv", L"Clip 30.mkv"};
    panel.setRows(labels, 0);
    SendMessageW(list, LB_SETCURSEL, 2, 0);
    panel.setPlaying(1);
    SendMessageW(list, WM_KEYDOWN, VK_RETURN, 0);
    SendMessageW(list, WM_KEYDOWN, VK_RETURN, 1L << 30);
    SendMessageW(list, WM_KEYDOWN, VK_ESCAPE, 0);
    if (activated != 2 || calls != 1 || dismissed != 1 || SendMessageW(list, LB_GETCURSEL, 0, 0) != 2)
        return 1;
    std::vector<int> heights;
    for (UINT dpi : {96u, 144u, 192u}) {
        for (const RECT bounds : {RECT{0, 0, 240, 135}, RECT{0, 0, 960, 540}}) {
            panel.layout(bounds, dpi);
            RECT actual{};
            GetWindowRect(window, &actual);
            MapWindowPoints(nullptr, host, reinterpret_cast<POINT *>(&actual), 2);
            RECT row{};
            if (actual.left < 0 || actual.top < 0 || actual.right > bounds.right ||
                actual.bottom > bounds.bottom || actual.right <= actual.left || actual.bottom <= actual.top ||
                SendMessageW(list, LB_GETITEMRECT, 0, reinterpret_cast<LPARAM>(&row)) == LB_ERR ||
                row.bottom - row.top != MulDiv(44, dpi, 96))
                return 1;
            heights.push_back(static_cast<int>(row.bottom - row.top));
        }
    }
    panel.layout({0, 0, 960, 540}, 96);
    ShowWindow(host, SW_SHOWNOACTIVATE);
    ShowWindow(window, SW_SHOWNOACTIVATE);
    SetTimer(host, 1, 20000, nullptr);
    bool accessible{};
    std::thread observer([&] {
        if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
            auto expected = labels;
            expected[1] = L"Playing  \u00b7  " + labels[1];
            accessible = inspect(window, expected);
            CoUninitialize();
        }
        PostMessageW(host, WM_CLOSE, 0, 0);
    });
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    observer.join();
    CoUninitialize();
    if (accessible)
        std::printf(
            "PASS: UIA list, three ordered names, separate playing and selected items, two action buttons.\n"
            "Native row heights at 96, 144 and 192 requested DPI: %d/%d, %d/%d, %d/%d pixels "
            "(240x135 and 960x540). Held Enter invoked once; Escape dismissed.\n",
            heights[0], heights[1], heights[2], heights[3], heights[4], heights[5]);
    return accessible ? 0 : 1;
}
