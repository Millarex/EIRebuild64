#pragma once
#include <windows.h>
#include <filesystem>
#include <stdexcept>
#include "../LiveObserver/AgentBackground.h"

// Writable paths belong to the x64 installation, never to WorkPath or the mod.
// Supported layout: <game>/Engine64/EIRebuild64.exe.
namespace RuntimePaths64 {
namespace fs = std::filesystem;
inline const fs::path& Engine() {
    static const fs::path root = [] {
        wchar_t module[32768]{};
        const DWORD size = GetModuleFileNameW(nullptr, module, 32768);
        if (!size || size >= 32768) throw std::runtime_error("Cannot resolve x64 game root");
        return fs::path(module).parent_path();
    }();
    return root;
}
inline fs::path Root() { return Engine().parent_path(); }
// Configuration inputs are resolved once, independently of process CWD.
inline fs::path ResolveSetting(const fs::path& value) {
    if (value.empty() || value.wstring().find(L'\0') != std::wstring::npos || (!value.is_absolute() && (value.has_root_name() || value.has_root_directory())))
        throw std::invalid_argument("Ambiguous settings path");
    return (value.is_absolute() ? value : Engine() / value).lexically_normal();
}
inline fs::path Directory(const wchar_t* name) {
    auto path = Root() / name;
    // Config64 remains a read-only input in unattended runs, including absent
    // subdirectories. Logs, cache and MCP save slots keep their normal roots.
    if (!AgentBackground::Enabled() || (wcscmp(name,L"Config64")!=0 && wcsncmp(name,L"Config64/",9)!=0))
        fs::create_directories(path);
    return path;
}
inline fs::path Config(const char* name) { return Directory(L"Config64") / name; }
inline std::string ConfigRead(const char* name, const char* initial) {
    const auto path = Config(name);
    return fs::exists(path) ? path.string() : std::string(initial);
}
inline fs::path Log(const char* name) { return Directory(L"Logs64") / name; }
inline const std::string& Textures() {
    static const auto path = Directory(L"Cache64/textures").string() + "\\";
    return path;
}
inline const std::string& Camera() {
    static const auto path = Directory(L"Config64/camera").string() + "\\";
    return path;
}
}
