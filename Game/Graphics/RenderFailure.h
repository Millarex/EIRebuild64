#pragma once
#include "../Diagnostics/GameJournal.h"

namespace RenderFailure {
// Capture before unwinding. Raw addresses plus the image base allow offline
// symbolization with the exact executable and PDB, without loading DbgHelp here.
[[noreturn]] __declspec(noinline) inline void
Raise(HRESULT hr, const char *operation, const char *file, int line, const char *function)
{
    void *frames[16]{};
    const USHORT count = CaptureStackBackTrace(1, 16, frames, nullptr);
    char addresses[16 * 20 + 1]{};
    size_t used = 0;
    for (USHORT i = 0; i < count; ++i)
    {
        const int n = sprintf_s(addresses + used, sizeof(addresses) - used, " %p", frames[i]);
        if (n <= 0)
            break;
        used += static_cast<size_t>(n);
    }
    GameJournal::Event(
        "ERROR", "hresult_throw",
        "hr=0x%08lX thread=%lu site=%s:%d function=%s operation=%.180s image=%p stack=%s",
        static_cast<unsigned long>(hr), GetCurrentThreadId(), file, line, function, operation,
        static_cast<void *>(GetModuleHandleW(nullptr)), addresses);
    throw hr;
}
} // namespace RenderFailure
#define EI_THROW_RENDER_HR(hr, operation) \
    ::RenderFailure::Raise((hr), (operation), __FILE__, __LINE__, __FUNCTION__)
