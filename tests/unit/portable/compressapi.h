#pragma once
// See windows.h in this folder. Every call fails, Build.cpp turns that into an exception.
#include "windows.h"

using COMPRESSOR_HANDLE = void*;
constexpr int COMPRESS_ALGORITHM_LZMS = 5;
inline int CreateCompressor(int, void*, COMPRESSOR_HANDLE*) { return 0; }
inline int CreateDecompressor(int, void*, COMPRESSOR_HANDLE*) { return 0; }
inline void CloseCompressor(COMPRESSOR_HANDLE) {}
inline void CloseDecompressor(COMPRESSOR_HANDLE) {}
inline int Compress(COMPRESSOR_HANDLE, const void*, SIZE_T, void*, SIZE_T, SIZE_T*) { return 0; }
inline int Decompress(COMPRESSOR_HANDLE, const void*, SIZE_T, void*, SIZE_T, SIZE_T*) { return 0; }
