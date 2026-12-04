#pragma once

#include <windows.h>

#include <stddef.h>
#include <stdint.h>
#include <type_traits>

namespace ibm {
namespace detail {

struct fmt_arg {
    enum kind_t : unsigned char {
        s64,
        u64,
        ptr,
        str,
        wstr,
        chr
    } kind = u64;

    union {
        long long i;
        unsigned long long u = 0;
        const char* s;
        const wchar_t* w;
    };
};

template <class T>
    requires(std::is_integral_v<T> && std::is_signed_v<T> && !std::is_same_v<T, char>)
inline fmt_arg make_arg(T value) {
    fmt_arg argument;
    argument.kind = fmt_arg::s64;
    argument.i = value;
    return argument;
}

template <class T>
    requires(std::is_integral_v<T> && std::is_unsigned_v<T> && !std::is_same_v<T, bool>)
inline fmt_arg make_arg(T value) {
    fmt_arg argument;
    argument.kind = fmt_arg::u64;
    argument.u = value;
    return argument;
}

template <class T>
    requires std::is_enum_v<T>
inline fmt_arg make_arg(T value) {
    return make_arg(static_cast<std::underlying_type_t<T>>(value));
}

template <class T>
inline fmt_arg make_arg(T* p) {
    fmt_arg argument;
    argument.kind = fmt_arg::ptr;
    argument.u = reinterpret_cast<uintptr_t>(p);
    return argument;
}

inline fmt_arg make_arg(bool value) {
    fmt_arg argument;
    argument.kind = fmt_arg::str;
    argument.s = value ? "true" : "false";
    return argument;
}

inline fmt_arg make_arg(char c) {
    fmt_arg argument;
    argument.kind = fmt_arg::chr;
    argument.u = static_cast<unsigned char>(c);
    return argument;
}

inline fmt_arg make_arg(const char* s) {
    fmt_arg argument;
    argument.kind = fmt_arg::str;
    argument.s = s;
    return argument;
}

inline fmt_arg make_arg(char* s) {
    return make_arg(static_cast<const char*>(s));
}

inline fmt_arg make_arg(const wchar_t* w) {
    fmt_arg argument;
    argument.kind = fmt_arg::wstr;
    argument.w = w;
    return argument;
}

inline fmt_arg make_arg(wchar_t* w) {
    return make_arg(static_cast<const wchar_t*>(w));
}

inline fmt_arg make_arg(decltype(nullptr)) {
    return make_arg(static_cast<void*>(nullptr));
}

class fmt_sink {
public:
    fmt_sink(char* out, size_t capacity) : out_(out), cap_(capacity) {}

    void put(char c) {
        if (len_ + 1 < cap_) {
            out_[len_++] = c;
        }
    }

    void put(const char* s) {
        while (*s) {
            put(*s++);
        }
    }

    size_t finish() {
        if (cap_) {
            out_[len_] = '\0';
        }
        return len_;
    }

private:
    char* out_;
    size_t cap_;
    size_t len_ = 0;
};

inline void put_utf8(fmt_sink& output, const wchar_t* w) {
    for (; *w; ++w) {
        unsigned c = static_cast<unsigned>(*w);
        if (c >= 0xD800 && c <= 0xDBFF && w[1] >= 0xDC00 && w[1] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (static_cast<unsigned>(*++w) - 0xDC00);
        }

        if (c < 0x80) {
            output.put(static_cast<char>(c));
        } else if (c < 0x800) {
            output.put(static_cast<char>(0xC0 | c >> 6));
            output.put(static_cast<char>(0x80 | (c & 0x3F)));
        } else if (c < 0x10000) {
            output.put(static_cast<char>(0xE0 | c >> 12));
            output.put(static_cast<char>(0x80 | (c >> 6 & 0x3F)));
            output.put(static_cast<char>(0x80 | (c & 0x3F)));
        } else {
            output.put(static_cast<char>(0xF0 | c >> 18));
            output.put(static_cast<char>(0x80 | (c >> 12 & 0x3F)));
            output.put(static_cast<char>(0x80 | (c >> 6 & 0x3F)));
            output.put(static_cast<char>(0x80 | (c & 0x3F)));
        }
    }
}

inline size_t vformat(char* out, size_t capacity, const char* format_string, const fmt_arg* args,
    size_t argument_count) {
    fmt_sink output{out, capacity};
    size_t next = 0;

    while (*format_string) {
        const char c = *format_string++;
        if (c == '}' && *format_string == '}') {
            output.put('}');
            ++format_string;
            continue;
        }
        if (c != '{') {
            output.put(c);
            continue;
        }
        if (*format_string == '{') {
            output.put('{');
            ++format_string;
            continue;
        }

        bool alternate = false;
        bool hex = false;
        bool upper = false;
        char pad = ' ';
        unsigned width = 0;
        if (*format_string == ':') {
            ++format_string;
            if (*format_string == '#') {
                alternate = true;
                ++format_string;
            }
            if (*format_string == '0') {
                pad = '0';
                ++format_string;
            }
            while (*format_string >= '0' && *format_string <= '9') {
                width = width * 10 + static_cast<unsigned>(*format_string++ - '0');
            }
            if (*format_string == 'x') {
                hex = true;
                ++format_string;
            } else if (*format_string == 'X') {
                hex = upper = true;
                ++format_string;
            } else if (*format_string == 'd') {
                ++format_string;
            }
        }
        while (*format_string && *format_string != '}') {
            ++format_string;
        }
        if (*format_string == '}') {
            ++format_string;
        }
        if (next >= argument_count) {
            continue;
        }

        const fmt_arg& argument = args[next++];
        switch (argument.kind) {
            case fmt_arg::str:
                output.put(argument.s ? argument.s : "(null)");
                continue;
            case fmt_arg::wstr:
                if (argument.w) {
                    put_utf8(output, argument.w);
                } else {
                    output.put("(null)");
                }
                continue;
            case fmt_arg::chr:
                output.put(static_cast<char>(argument.u));
                continue;
            case fmt_arg::ptr:
                hex = alternate = true;
                break;
            default:
                break;
        }

        unsigned long long value = argument.u;
        bool negative = false;
        if (argument.kind == fmt_arg::s64 && !hex && argument.i < 0) {
            negative = true;
            value = 0ull - argument.u;
        }

        char digits[24];
        unsigned digit_count = 0;
        const char* alphabet = upper ? "0123456789ABCDEF" : "0123456789abcdef";
        const unsigned base = hex ? 16 : 10;
        do {
            digits[digit_count++] = alphabet[value % base];
            value /= base;
        } while (value);

        const unsigned prefix = (negative ? 1u : 0u) + (alternate && hex ? 2u : 0u);
        unsigned fill = width > digit_count + prefix ? width - digit_count - prefix : 0;

        if (pad == ' ') {
            while (fill) {
                output.put(' ');
                --fill;
            }
        }
        if (negative) {
            output.put('-');
        }
        if (alternate && hex) {
            output.put('0');
            output.put(upper ? 'X' : 'x');
        }
        while (fill) {
            output.put('0');
            --fill;
        }
        while (digit_count) {
            output.put(digits[--digit_count]);
        }
    }
    return output.finish();
}

inline void write(HANDLE stream, const char* s, size_t length) {
    DWORD written;
    if (stream && stream != INVALID_HANDLE_VALUE) {
        WriteFile(stream, s, static_cast<DWORD>(length), &written, nullptr);
    }
}

}

template <class... A>
inline size_t format(char* out, size_t capacity, const char* fmt, const A&... args) {
    const detail::fmt_arg list[] = {detail::make_arg(args)..., detail::fmt_arg{}};
    return detail::vformat(out, capacity, fmt, list, sizeof...(A));
}

template <class... A>
inline void print_to(HANDLE stream, const char* fmt, const A&... args) {
    char buf[1024];
    detail::write(stream, buf, format(buf, sizeof(buf), fmt, args...));
}

template <class... A>
inline void print(const char* fmt, const A&... args) {
    print_to(GetStdHandle(STD_OUTPUT_HANDLE), fmt, args...);
}

template <class... A>
inline void eprint(const char* fmt, const A&... args) {
    print_to(GetStdHandle(STD_ERROR_HANDLE), fmt, args...);
}

}
