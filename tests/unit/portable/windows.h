#pragma once
// Only what Navigation/Build.cpp asks of Windows, for running unit tests on a Mac or Linux.
// Hashing and packing of stored maps are not available here: tests that need them run on Windows.
#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <thread>

using DWORD_PTR = std::uintptr_t;
using SIZE_T = std::size_t;
using ULONG = unsigned long;
using PUCHAR = unsigned char*;
constexpr int FALSE = 0;
constexpr unsigned ERROR_INSUFFICIENT_BUFFER = 122;

inline int GetCurrentProcess() { return 0; }
inline unsigned GetLastError() { return 0; }
inline int GetProcessAffinityMask(int, DWORD_PTR* process, DWORD_PTR* system)
{
    const unsigned count = std::thread::hardware_concurrency();
    *process = *system = count && count < 64 ? (DWORD_PTR(1) << count) - 1 : 1;
    return 1;
}
