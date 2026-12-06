#include "WindowIcon.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace
{
constexpr int iconResource = 1;    // assets/app.rc의 번호

int wantedSize (HWND hwnd, int metric)
{
    return GetSystemMetricsForDpi (metric, GetDpiForWindow (hwnd));
}

int widthOf (HICON icon)
{
    ICONINFO info {};

    if (icon == nullptr || ! GetIconInfo (icon, &info))
        return 0;

    BITMAP bitmap {};
    const auto source = info.hbmColor != nullptr ? info.hbmColor : info.hbmMask;
    const auto width = GetObjectW (source, sizeof (bitmap), &bitmap) != 0 ? static_cast<int> (bitmap.bmWidth) : 0;

    if (info.hbmColor != nullptr)
        DeleteObject (info.hbmColor);

    if (info.hbmMask != nullptr)
        DeleteObject (info.hbmMask);

    return width;
}
}

void applyWindowIcons (void* handle)
{
    const auto hwnd = static_cast<HWND> (handle);

    if (hwnd == nullptr)
        return;

    // 창이 있는 동안 써야 하므로 지우지 않는다. 프로그램이 끝나면 Windows가 거둔다.
    const auto load = [hwnd] (int metric)
    {
        const auto size = wantedSize (hwnd, metric);
        return LoadImageW (GetModuleHandleW (nullptr), MAKEINTRESOURCEW (iconResource), IMAGE_ICON, size, size, LR_DEFAULTCOLOR);
    };

    if (const auto large = load (SM_CXICON))
        SendMessageW (hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM> (large));

    if (const auto title = load (SM_CXSMICON))
        SendMessageW (hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM> (title));
}

int countWindowIcons (void* handle)
{
    const auto hwnd = static_cast<HWND> (handle);

    if (hwnd == nullptr)
        return 0;

    const auto sizeOf = [hwnd] (WPARAM which)
    {
        return widthOf (reinterpret_cast<HICON> (SendMessageW (hwnd, WM_GETICON, which, 0)));
    };

    return (sizeOf (ICON_BIG) == wantedSize (hwnd, SM_CXICON) ? 1 : 0)
         + (sizeOf (ICON_SMALL) == wantedSize (hwnd, SM_CXSMICON) ? 1 : 0);
}

void allowOtherProgramsToComeForward()
{
    AllowSetForegroundWindow (ASFW_ANY);
}

bool applyRoundedCorners (void* handle, unsigned int borderRgb)
{
    const auto hwnd = static_cast<HWND> (handle);

    if (hwnd == nullptr)
        return false;

    // dwmapi를 직접 잇지 않고 찾아 쓴다 (Windows 11의 항목이라 오래된 SDK에도 없다).
    using SetAttribute = HRESULT (WINAPI*) (HWND, DWORD, LPCVOID, DWORD);
    static const auto setAttribute = []
    {
        const auto module = LoadLibraryW (L"dwmapi.dll");
        return module != nullptr ? reinterpret_cast<SetAttribute> (reinterpret_cast<void*> (GetProcAddress (module, "DwmSetWindowAttribute"))) : nullptr;
    }();

    if (setAttribute == nullptr)
        return false;

    constexpr DWORD cornerPreference = 33, borderColour = 34;    // DWMWA_WINDOW_CORNER_PREFERENCE, DWMWA_BORDER_COLOR
    constexpr int round = 2;                                     // DWMWCP_ROUND
    const COLORREF border = RGB ((borderRgb >> 16) & 0xff, (borderRgb >> 8) & 0xff, borderRgb & 0xff);

    if (FAILED (setAttribute (hwnd, cornerPreference, &round, sizeof (round))))
        return false;

    setAttribute (hwnd, borderColour, &border, sizeof (border));
    return true;
}
