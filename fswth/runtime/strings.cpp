#include "fswth/runtime/strings.h"

namespace fswth::str {

template <typename C>
static int FormatT(C *to, int size, const C *format, va_list args) {
    int n = 0;
    const auto put = [&](unsigned int c) {
        if (n < size - 1)
            to[n] = sizeof(C) == 1 && c > 255 ? C('?') : static_cast<C>(c);
        n++;
    };
    const auto putString = [&](const auto *s, int width, int precision, bool left) {
        int length = 0;
        while (s && s[length] && (precision < 0 || length < precision))
            length++;
        for (int i = length; !left && i < width; i++)
            put(' ');
        for (int i = 0; i < length; i++)
            put(Code(s[i]));
        for (int i = length; left && i < width; i++)
            put(' ');
    };
    for (const C *f = format; *f; f++) {
        if (*f != '%') {
            put(Code(*f));
            continue;
        }
        char spec[32] = "%";
        int at = 1, width = 0, precision = -1;
        bool left = false;
        for (f++; *f == '-' || *f == '+' || *f == ' ' || *f == '#' || *f == '0'; f++) {
            left |= *f == '-';
            if (at < 8)
                spec[at++] = static_cast<char>(*f);
        }
        const auto number = [&] {
            int v = 0;
            if (*f == '*') {
                f++;
                return va_arg(args, int);
            }
            for (; *f >= '0' && *f <= '9'; f++)
                v = v * 10 + (*f - '0');
            return v;
        };
        width = number();
        if (width < 0) {
            left = true;
            width = -width;
            spec[at++] = '-';
        }
        if (*f == '.') {
            f++;
            precision = number();
        }
        int bits = 32;
        bool narrow = false, wide = false;
        for (;; f++) {
            if (*f == 'h')
                narrow = true;
            else if (*f == 'l' && f[1] == 'l')
                bits = 64, f++;
            else if (*f == 'l' || *f == 'w')
                wide = true;
            else if (*f == 'I' && f[1] == '6' && f[2] == '4')
                bits = 64, f += 2;
            else
                break;
        }
        if (!*f)
            break;
        const char type = static_cast<char>(*f);
        char out[400];
        switch (type) {
        case 's':
        case 'S':
            if (!narrow && !wide)
                wide = (sizeof(C) > 1) == (type == 's');
            if (wide && !narrow)
                putString(va_arg(args, const wchar *), width, precision, left);
            else
                putString(va_arg(args, const char *), width, precision, left);
            continue;
        case 'c':
        case 'C': {
            const C c[2] = {static_cast<C>(va_arg(args, int)), 0};
            putString(c, width, -1, left);
            continue;
        }
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'p':
        case 'f': case 'e': case 'E': case 'g': case 'G':
            break;
        default:  // %% and unknown ones
            put(Code(*f));
            continue;
        }
        const bool real = std::strchr("feEgG", type);
        width = width < 300 ? width : 300;
        precision = precision < 60 ? precision : 60;
        if (width)
            at += std::snprintf(spec + at, sizeof(spec) - at, "%d", width);
        if (precision >= 0)
            at += std::snprintf(spec + at, sizeof(spec) - at, ".%d", precision);
        std::snprintf(spec + at, sizeof(spec) - at, "%s%c", real || type == 'p' || bits == 32 ? "" : "ll", type);
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
#endif
        if (real)
            std::snprintf(out, sizeof(out), spec, va_arg(args, double));
        else if (type == 'p')
            std::snprintf(out, sizeof(out), spec, va_arg(args, void *));
        else if (bits == 64)
            std::snprintf(out, sizeof(out), spec, va_arg(args, long long));
        else
            std::snprintf(out, sizeof(out), spec, va_arg(args, int));
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
        for (const char *p = out; *p; p++)
            put(Code(*p));
    }
    if (size > 0)
        to[n < size - 1 ? n : size - 1] = 0;
    return n < size ? n : -1;
}

int Format(char *to, int size, const char *format, va_list args) {
    return FormatT(to, size, format, args);
}

int Format(wchar *to, int size, const wchar *format, va_list args) {
    return FormatT(to, size, format, args);
}

}  // namespace fswth::str
