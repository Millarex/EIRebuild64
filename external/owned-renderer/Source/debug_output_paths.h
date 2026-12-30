#pragma once
#include <windows.h>
#include <string>

namespace owned {
#if defined(EID3D11_EMBEDDED) && defined(_WIN64)
inline constexpr const char* debug_output_environment = "EI_RENDERER64_DEBUG_DIR";
inline constexpr const wchar_t* debug_output_environment_w = L"EI_RENDERER64_DEBUG_DIR";
// The game's own log folder, beside Engine64 (RuntimePaths64::Directory).
inline std::string debug_output_default() {
    char path[MAX_PATH]{};
    const DWORD size = GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (!size || size >= MAX_PATH) return {};
    std::string folder(path, size);
    for (int up = 0; up < 2; ++up) {  // the program's folder, then the game's
        const auto slash = folder.find_last_of("\\/");
        if (slash == std::string::npos) return {};
        folder.resize(slash);
    }
    folder += "\\Logs64";
    return CreateDirectoryA(folder.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS ? folder : std::string();
}
inline constexpr const char* debug_output_fallback = ".\\EID3D11-x64-debug";
#else
inline constexpr const char* debug_output_environment = "EI_RENDERER_DEBUG_DIR";
inline constexpr const wchar_t* debug_output_environment_w = L"EI_RENDERER_DEBUG_DIR";
inline std::string debug_output_default() {
    char path[MAX_PATH]{};
    const DWORD size = GetEnvironmentVariableA("LOCALAPPDATA", path, MAX_PATH);
    return size && size < MAX_PATH ? std::string(path) + "\\EID3D11" : std::string();
}
inline constexpr const char* debug_output_fallback = ".\\EID3D11-debug";
#endif
inline std::string debug_output_root() {
    char path[MAX_PATH]{};
    const DWORD size = GetEnvironmentVariableA(debug_output_environment, path, MAX_PATH);
    if (size && size < MAX_PATH) return path;
    const std::string folder = debug_output_default();
    return folder.empty() ? debug_output_fallback : folder;
}
}
