#pragma once
// See windows.h in this folder.
#include "windows.h"

constexpr int BCRYPT_SHA256_ALG_HANDLE = 0;
inline int BCryptHash(int, PUCHAR, ULONG, PUCHAR, ULONG, PUCHAR, ULONG) { return -1; }
