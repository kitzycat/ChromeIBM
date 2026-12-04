#pragma once

#include "fmt.hpp"

#include <windows.h>

namespace ibm {
namespace detail {
inline HANDLE log_handle = nullptr;
}

class console {
public:
    explicit console(const char* title = "ChromeIBM") {
        if (!AllocConsole()) {
            return;
        }
        owned_ = true;
        SetConsoleTitleA(title);
        out_ = CreateFileA("CONOUT$", GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (out_ == INVALID_HANDLE_VALUE) {
            out_ = nullptr;
        }
        detail::log_handle = out_;
    }

    ~console() {
        if (!owned_) {
            return;
        }
        detail::log_handle = nullptr;
        if (out_) {
            CloseHandle(out_);
        }
        FreeConsole();
    }

    console(const console&) = delete;
    console& operator=(const console&) = delete;

private:
    HANDLE out_ = nullptr;
    bool owned_ = false;
};

template <class... A>
inline void log(const char* fmt, const A&... args) {
    char buf[1024] = "[ibm] ";
    size_t n = 6 + format(buf + 6, sizeof(buf) - 7, fmt, args...);
    buf[n++] = '\n';
    detail::write(
        detail::log_handle ? detail::log_handle : GetStdHandle(STD_OUTPUT_HANDLE), buf, n);
}

}
