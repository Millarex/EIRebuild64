#pragma once
#include "SaveLoader.h"

// Keep the pre-slot stream aligned through the retired tutorial fields.
namespace LegacyInterface {
inline void ReadTail(CSave& file, CString& quest)
{
    if (file.GetVersion() < 86) return;
    int count, page;
    CString name;
    file.Read(count);
    for (int i = 0; i < count; ++i) {
        file.Read(name);
        file.Read(page);
    }
    file.Read(name);
    if (file.GetVersion() >= 93) file.Read(page);
    if (file.GetVersion() >= 95) file.Read(quest);
}

inline void WriteTail(CSave& file, const CString& quest)
{
    file.Write(0);
    file.Write(CString());
    file.Write(0);
    file.Write(quest);
}
}
