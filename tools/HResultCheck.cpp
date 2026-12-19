#include "stdafx.h"
#include <cstdarg>
#include <cstdio>
#ifdef TRACY_ENABLE
#include <tracy/Tracy.hpp>
#endif

static int failures, allocations;
namespace GameJournal {
void Event(const char *, const char *event, const char *format, ...) noexcept
{
    if (strcmp(event, "hresult_throw") != 0)
        return;
    ++failures;
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    puts("");
}
void AllocationFailure(const char *) noexcept
{
    ++allocations;
}
} // namespace GameJournal
int main()
{
#ifdef TRACY_ENABLE
    for (int i = 0; i < 500 && !TracyIsConnected; ++i)
        Sleep(10);
    if (!TracyIsConnected)
        return 7;
    for (int i = 0; i < 150; ++i)
    {
        {
            ZoneScopedN("DiagnosticCheck");
            Sleep(10);
        }
        FrameMark;
    }
#endif
    int evaluations = 0;
    IfFailedThrowHR((++evaluations, S_FALSE));
    if (evaluations != 1 || failures)
        return 1;
    try
    {
        IfFailedThrowHR((++evaluations, E_PENDING), "pending");
        return 2;
    }
    catch (HRESULT hr)
    {
        if (hr != E_PENDING || evaluations != 2)
            return 3;
    }
    try
    {
        IfFailedThrowHR(E_OUTOFMEMORY);
        return 4;
    }
    catch (HRESULT hr)
    {
        if (hr != E_OUTOFMEMORY || allocations != 1)
            return 5;
    }
    return failures == 2 ? 0 : 6;
}
