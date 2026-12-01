#include "StartupTrace.h"

#include <algorithm>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace
{

std::vector<startuptrace::Mark>& store()
{
    static std::vector<startuptrace::Mark> marks;
    return marks;
}

unsigned long long ticksOf (const FILETIME& time)    // 100ns 단위
{
    ULARGE_INTEGER value;
    value.LowPart = time.dwLowDateTime;
    value.HighPart = time.dwHighDateTime;
    return value.QuadPart;
}

}

namespace startuptrace
{

double now()
{
    FILETIME created {}, exited {}, kernel {}, user {}, current {};

    if (! GetProcessTimes (GetCurrentProcess(), &created, &exited, &kernel, &user))
        return 0.0;

    GetSystemTimePreciseAsFileTime (&current);

    const auto from = ticksOf (created), to = ticksOf (current);
    return to > from ? static_cast<double> (to - from) / 10000.0 : 0.0;
}

void mark (const char* name)
{
    auto& marks = store();
    const auto same = [name] (const Mark& m) { return m.name == name; };

    if (std::find_if (marks.begin(), marks.end(), same) == marks.end())
        marks.push_back ({ name, now() });
}

const std::vector<Mark>& marks()
{
    return store();
}

double secondsSinceBoot()
{
    return static_cast<double> (GetTickCount64()) / 1000.0;
}

}
