#pragma once
#include <cstdarg>
#include <cstddef>

// Reference 30.1
namespace nnlibc {
    void Init();   // Reference 30.2
    int Vsnprintf(char* out, size_t size, const char* fmt, va_list args);
    int Snprintf(char* out, size_t size, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
    double Atof(const char* text);
}
