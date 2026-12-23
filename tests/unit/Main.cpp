#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest/doctest.h"

#ifdef _WIN32
#include <windows.h>
#include <string>
#include <vector>

// Test names are in Russian: arguments and output have to be UTF-8, not the system code page.
int wmain(int argc, wchar_t** argv)
{
    SetConsoleOutputCP(CP_UTF8);
    std::vector<std::string> storage(argc);
    std::vector<const char*> arguments;
    for (int i = 0; i < argc; ++i)
    {
        const int size = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
        storage[i].resize(size);
        WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, &storage[i][0], size, nullptr, nullptr);
        arguments.push_back(storage[i].c_str());
    }
    return doctest::Context(argc, arguments.data()).run();
}
#else
int main(int argc, char** argv)
{
    return doctest::Context(argc, argv).run();
}
#endif
