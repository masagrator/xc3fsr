#include "nnlibc.hpp"
#include <cstdio>
#include <cstdlib>
#include "nvnhook.hpp"

namespace nnlibc {
    namespace {
        using VsnprintfFn = int (*)(char*, size_t, const char*, va_list);
        using AtofFn = double (*)(const char*);
#ifdef XC3FSR_DEBUG
        VsnprintfFn vsnprintfFn = vsnprintf;   // Reference 29.1
        AtofFn atofFn = atof;
#else
        // Reference 29.2
        int NoFormat(char* out, size_t size, const char*, va_list) { if (out && size) out[0] = 0; return 0; }
        double PlainAtof(const char* t) {
            while (*t == ' ' || *t == '\t') t++;
            const bool neg = *t == '-';
            if (*t == '-' || *t == '+') t++;
            double v = 0, scale = 1;
            for (; *t >= '0' && *t <= '9'; t++) v = v * 10 + (*t - '0');
            if (*t == '.') for (t++; *t >= '0' && *t <= '9'; t++) { scale /= 10; v += (*t - '0') * scale; }
            return neg ? -v : v;
        }
        VsnprintfFn vsnprintfFn = NoFormat;
        AtofFn atofFn = PlainAtof;
#endif
    }

    void Init() {
        if (const uintptr_t f = nvnhook::FindSymbol("vsnprintf")) vsnprintfFn = reinterpret_cast<VsnprintfFn>(f);
        if (const uintptr_t f = nvnhook::FindSymbol("atof")) atofFn = reinterpret_cast<AtofFn>(f);
    }

    int Vsnprintf(char* out, size_t size, const char* fmt, va_list args) { return vsnprintfFn(out, size, fmt, args); }

    int Snprintf(char* out, size_t size, const char* fmt, ...) {
        va_list args;
        va_start(args, fmt);
        const int n = vsnprintfFn(out, size, fmt, args);
        va_end(args);
        return n;
    }

    double Atof(const char* text) { return atofFn(text); }
}
