#pragma once
// Reference 4.1
#ifdef XC3FSR_DEBUG
#define XC3FSR_DEBUG_BUILD 1
#define XDBG(...) __VA_ARGS__
#else
#define XC3FSR_DEBUG_BUILD 0
#define XDBG(...)
#endif
