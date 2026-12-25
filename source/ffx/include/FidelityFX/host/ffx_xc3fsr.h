// xc3fsr: what the FidelityFX components need on devkitA64 (newlib), included first by ffx_types.h
#pragma once
// AMD's code as released: its MSVC pragmas and warnings stay quiet here (the module builds with -Wall -Werror)
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#include <stddef.h>
#include <string.h>
#include <wchar.h>
#ifdef __cplusplus
#include <bit>   // std::popcount (ffx_util.h)
// Windows CRT names used by the components
template<size_t N> inline int wcscpy_s(wchar_t (&dst)[N], const wchar_t* src) { wcsncpy(dst, src, N - 1); dst[N - 1] = 0; return 0; }
inline int wcscpy_s(wchar_t* dst, size_t n, const wchar_t* src) { wcsncpy(dst, src, n - 1); dst[n - 1] = 0; return 0; }
// no locks: newlib here has no thread support, and the components are only used from the presenting thread
struct FfxNoMutex { void lock() {} void unlock() {} void lock_shared() {} void unlock_shared() {} };
#define FFX_MUTEX FfxNoMutex
#define FFX_MUTEX_IMPL_SHARED
#endif
#ifndef _countof
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#endif
#define FFX_UNUSED(x)               ((void)(x))   // as ffx_util.h (ffx_message.cpp uses it without including it)
