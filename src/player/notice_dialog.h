#pragma once

#define IDD_PLAYER_NOTICE 4200
#define IDC_NOTICE_TITLE 4201
#define IDC_NOTICE_BODY 4202

#ifdef __cplusplus
#include <windows.h>

namespace lp::ui {
void showNotice(HWND owner, const wchar_t *title, const wchar_t *message);
}
#endif
