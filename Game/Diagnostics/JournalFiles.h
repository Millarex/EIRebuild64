#pragma once
#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>

// Names and lifetime of journal files, without Windows. A run writes journal-<date>-<time>-<pid>.log,
// then the same name with .part02, .part03 and so on: nothing written earlier is replaced.
namespace JournalFiles {
constexpr unsigned long long PartBytes = 100ull * 1024 * 1024;
// A run that floods the journal stops here and cannot push out the runs before it.
constexpr unsigned PartsPerRun = 20;
// Old runs are removed only above this total, the oldest first.
constexpr unsigned long long TotalBytes = 10ull * 1024 * 1024 * 1024;

inline std::wstring PartName(const std::wstring& run, unsigned part) {
    if (part <= 1) return run + L".log";
    wchar_t suffix[24];
    std::swprintf(suffix, 24, L".part%02u.log", part);
    return run + suffix;
}

// Strictly our own names. Never delete a directory or an arbitrary wildcard match.
inline bool Owned(const std::wstring& name) {
    const auto digits = [&](size_t from, size_t to) {
        if (from >= to) return false;
        for (size_t i = from; i < to; ++i)
            if (name[i] < L'0' || name[i] > L'9') return false;
        return true;
    };
    if (name.size() < 29 || name.compare(0, 8, L"journal-") || name.compare(name.size() - 4, 4, L".log")) return false;
    size_t end = name.size() - 4;
    const size_t part = name.find(L".part");
    if (part != std::wstring::npos) {
        if (part + 5 >= end || !digits(part + 5, end)) return false;
        end = part;
    }
    return end > 24 && digits(8, 16) && name[16] == L'-' && digits(17, 23) && name[23] == L'-' && digits(24, end);
}

struct File {
    std::wstring name;
    unsigned long long time = 0, bytes = 0;
};
// Files to delete so that the rest fits the total. `run` is the current run: its files always stay.
inline std::vector<std::wstring> Expired(std::vector<File> files, const std::wstring& run, unsigned long long total = TotalBytes) {
    std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.time == b.time ? a.name < b.name : a.time < b.time; });
    unsigned long long sum = 0;
    for (const auto& file : files) sum += file.bytes;
    std::vector<std::wstring> expired;
    for (const auto& file : files) {
        if (sum <= total) break;
        if (!Owned(file.name) || file.name.compare(0, run.size(), run) == 0) continue;
        expired.push_back(file.name);
        sum -= file.bytes;
    }
    return expired;
}
}
