#include "OffscreenGl.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>

namespace
{

constexpr const wchar_t* windowClass = L"HogyunsVirtualDrumOffscreenGl";

using CreateContext = HGLRC (WINAPI*) (HDC);
using DeleteContext = BOOL (WINAPI*) (HGLRC);
using MakeCurrent = BOOL (WINAPI*) (HDC, HGLRC);
using GetAddress = PROC (WINAPI*) (LPCSTR);
using CreateContextWith = HGLRC (WINAPI*) (HDC, HGLRC, const int*);

const char* const needsCard = "그래픽 카드가 OpenGL 4.3을 지원하지 않습니다";

} // namespace

struct OffscreenGl::Impl
{
    HMODULE library = nullptr;
    HWND window = nullptr;
    HDC device = nullptr;
    HGLRC context = nullptr;

    CreateContext createContext = nullptr;
    DeleteContext deleteContext = nullptr;
    MakeCurrent makeCurrent = nullptr;
    GetAddress getAddress = nullptr;

    /** 옛 함수는 dll에서, 새 함수는 그래픽 드라이버에서 찾는다. */
    template <typename Function>
    bool find (Function& function, const char* name) const
    {
        auto address = reinterpret_cast<std::intptr_t> (getAddress (name));

        if (address >= -1 && address <= 3)    // 드라이버마다 "없음"을 다르게 알린다
            address = reinterpret_cast<std::intptr_t> (GetProcAddress (library, name));

        function = reinterpret_cast<Function> (address);
        return function != nullptr;
    }

    template <typename Function>
    bool findInLibrary (Function& function, const char* name) const
    {
        function = reinterpret_cast<Function> (reinterpret_cast<std::intptr_t> (GetProcAddress (library, name)));
        return function != nullptr;
    }

    ~Impl()
    {
        if (context != nullptr)
        {
            makeCurrent (nullptr, nullptr);
            deleteContext (context);
        }

        if (device != nullptr)
            ReleaseDC (window, device);

        if (window != nullptr)
            DestroyWindow (window);

        // 그래픽 드라이버는 제 스레드를 두기도 한다. dll은 내리지 않는다.
    }
};

OffscreenGl::OffscreenGl() = default;
OffscreenGl::~OffscreenGl() = default;

std::string OffscreenGl::open()
{
    impl = std::make_unique<Impl>();
    auto& d = *impl;
    const auto instance = GetModuleHandleW (nullptr);

    d.library = LoadLibraryExW (L"opengl32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

    if (d.library == nullptr
        || ! d.findInLibrary (d.createContext, "wglCreateContext") || ! d.findInLibrary (d.deleteContext, "wglDeleteContext")
        || ! d.findInLibrary (d.makeCurrent, "wglMakeCurrent") || ! d.findInLibrary (d.getAddress, "wglGetProcAddress"))
        return needsCard;

    WNDCLASSW type {};
    type.style = CS_OWNDC;
    type.lpfnWndProc = DefWindowProcW;
    type.hInstance = instance;
    type.lpszClassName = windowClass;
    RegisterClassW (&type);    // 이미 있으면 그것을 쓴다

    // 보이지 않는 창. 그리는 것은 모두 따로 둔 그림에 한다.
    d.window = CreateWindowExW (WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, windowClass, L"", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, instance, nullptr);
    d.device = d.window != nullptr ? GetDC (d.window) : nullptr;

    if (d.device == nullptr)
        return "그림을 그릴 자리를 만들지 못했습니다";

    PIXELFORMATDESCRIPTOR format {};
    format.nSize = sizeof (format);
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 32;

    if (! SetPixelFormat (d.device, ChoosePixelFormat (d.device, &format), &format))
        return needsCard;

    // 새 판의 맥락을 만드는 함수는 옛 맥락이 있어야 찾을 수 있다.
    d.context = d.createContext (d.device);
    CreateContextWith createWith = nullptr;

    if (d.context == nullptr || ! d.makeCurrent (d.device, d.context) || ! d.find (createWith, "wglCreateContextAttribsARB"))
        return needsCard;

    constexpr int major = 0x2091, minor = 0x2092, profile = 0x9126, core = 1;
    const int wanted[] = { major, 4, minor, 3, profile, core, 0 };
    const auto made = createWith (d.device, nullptr, wanted);

    if (made == nullptr)
        return needsCard;

    d.makeCurrent (nullptr, nullptr);
    d.deleteContext (d.context);
    d.context = made;

    if (! d.makeCurrent (d.device, d.context))
        return needsCard;

    auto found = true;
#define HVD_GL_FIND(result, name, parameters) found = d.find (gl::name, "gl" #name) && found;
    HVD_GL_FUNCTIONS (HVD_GL_FIND)
#undef HVD_GL_FIND

    return found ? std::string() : std::string (needsCard);
}

std::string OffscreenGl::describe() const
{
    const auto text = [] (unsigned name)
    {
        const auto* value = gl::GetString (name);
        return value != nullptr ? std::string (reinterpret_cast<const char*> (value)) : std::string ("?");
    };

    return text (gl::RENDERER) + ", OpenGL " + text (gl::VERSION);
}

void OffscreenGl::pumpMessages()
{
    MSG message;

    while (PeekMessageW (&message, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage (&message);
        DispatchMessageW (&message);
    }
}
