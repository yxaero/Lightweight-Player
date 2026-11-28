#pragma once

#include <windows.h>

namespace lp::accessibility {
// Return false for non-UIA WM_GETOBJECT requests so the native HWND can handle them.
bool getObject(HWND window, WPARAM wp, LPARAM lp, bool slider, bool seek, LRESULT &result);
void detach(HWND window);
} // namespace lp::accessibility
