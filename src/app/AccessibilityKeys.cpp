#include "AccessibilityKeys.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cwchar>
#include <string>

namespace
{

/** 접근성 기능 하나. Settings는 STICKYKEYS, FILTERKEYS, TOGGLEKEYS다. */
template <typename Settings>
struct Feature
{
    UINT getAction, setAction;
    DWORD onFlag;              // 기능이 켜져 있음
    DWORD shortcutFlags;       // 단축키와 그 확인 창
    const wchar_t* registryKey;
    DWORD cleared = 0;         // 끈 비트. 되돌릴 때 다시 켠다

    bool read (Settings& settings) const
    {
        settings = {};
        settings.cbSize = sizeof (Settings);
        return SystemParametersInfoW (getAction, sizeof (Settings), &settings, 0) != FALSE;
    }

    bool write (Settings settings) const
    {
        // fWinIni 0: 이 로그인 동안만 바꾸고 사용자 설정에는 적지 않는다.
        return SystemParametersInfoW (setAction, sizeof (Settings), &settings, 0) != FALSE;
    }

    void turnOff()
    {
        Settings settings;

        // 기능을 켜 두었으면 쓰고 있는 것이니 그대로 둔다.
        if (! read (settings) || (settings.dwFlags & onFlag) != 0 || (settings.dwFlags & shortcutFlags) == 0)
            return;

        const auto bits = settings.dwFlags & shortcutFlags;
        settings.dwFlags &= ~shortcutFlags;

        if (write (settings))
            cleared = bits;
    }

    void restore()
    {
        Settings settings;

        if (cleared != 0 && read (settings))
        {
            settings.dwFlags |= cleared;
            write (settings);
        }

        cleared = 0;
    }

    unsigned long currentFlags() const
    {
        Settings settings;
        return read (settings) ? settings.dwFlags : 0;
    }

    unsigned long savedFlags() const
    {
        // 레지스트리에는 글자로 적혀 있다 (예: "510").
        const auto path = std::wstring (L"Control Panel\\Accessibility\\") + registryKey;
        wchar_t text[32] {};
        DWORD size = sizeof (text);

        if (RegGetValueW (HKEY_CURRENT_USER, path.c_str(), L"Flags", RRF_RT_REG_SZ, nullptr, text, &size) != ERROR_SUCCESS)
            return 0;

        return std::wcstoul (text, nullptr, 10);
    }

    bool isShortcutOff() const
    {
        Settings settings;
        return read (settings) && ((settings.dwFlags & onFlag) != 0 || (settings.dwFlags & shortcutFlags) == 0);
    }
};

Feature<STICKYKEYS> stickyKeys { SPI_GETSTICKYKEYS, SPI_SETSTICKYKEYS, SKF_STICKYKEYSON, SKF_HOTKEYACTIVE | SKF_CONFIRMHOTKEY, L"StickyKeys" };
Feature<FILTERKEYS> filterKeys { SPI_GETFILTERKEYS, SPI_SETFILTERKEYS, FKF_FILTERKEYSON, FKF_HOTKEYACTIVE | FKF_CONFIRMHOTKEY, L"Keyboard Response" };
Feature<TOGGLEKEYS> toggleKeys { SPI_GETTOGGLEKEYS, SPI_SETTOGGLEKEYS, TKF_TOGGLEKEYSON, TKF_HOTKEYACTIVE | TKF_CONFIRMHOTKEY, L"ToggleKeys" };
bool suppressing = false;

} // namespace

void accessibilitykeys::suppressShortcuts (bool shouldSuppress)
{
    if (shouldSuppress == suppressing)
        return;

    suppressing = shouldSuppress;

    if (shouldSuppress)
    {
        stickyKeys.turnOff();
        filterKeys.turnOff();
        toggleKeys.turnOff();
    }
    else
    {
        stickyKeys.restore();
        filterKeys.restore();
        toggleKeys.restore();
    }
}

std::array<unsigned long, 3> accessibilitykeys::currentFlags()
{
    return { stickyKeys.currentFlags(), filterKeys.currentFlags(), toggleKeys.currentFlags() };
}

std::array<unsigned long, 3> accessibilitykeys::savedFlags()
{
    return { stickyKeys.savedFlags(), filterKeys.savedFlags(), toggleKeys.savedFlags() };
}

bool accessibilitykeys::areShortcutsOff()
{
    return stickyKeys.isShortcutOff() && filterKeys.isShortcutOff() && toggleKeys.isShortcutOff();
}
