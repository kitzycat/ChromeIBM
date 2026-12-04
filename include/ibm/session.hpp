#pragma once

#include <stdint.h>
#include <windows.h>

namespace ibm::dom {
inline constexpr uint32_t protocol_version = 1;
enum class operation : uint32_t {
    documents,
    query,
    text,
    attribute,
    set_text,
    set_attribute,
    set_html,
    append_html,
    remove,
    create,
    create_text,
    move,
    parent,
    first_child,
    next_sibling,
    shadow,
    stylesheet,
    remove_stylesheet,
    shadow_stylesheet,
    remove_shadow_stylesheet,
    computed,
    bounds,
    canvas,
    script,
    watch,
    unwatch,
    stop,
    mouse_move,
    click,
    type_text,
    key,
    scroll,
    drag,
    input_target
};

inline constexpr uint32_t input_coordinates = 1u << 16, input_double_click = 1u << 12;
enum class drawing : uint32_t {
    fill_rect,
    clear,
    begin_path,
    move_to,
    line_to,
    stroke,
    line_width,
    fill_style,
    stroke_style,
    fill_text
};

struct document_info {
    uint32_t pid;
    int32_t id;
    char16_t url[512];
};

struct packet {
    uint32_t version = protocol_version;
    operation op = operation::documents;
    uint32_t pid = 0;
    int32_t document = 0;
    int32_t node = 0;
    int32_t other = 0;
    uint32_t flags = 0;
    uint32_t rule = 0;
    uint32_t timeout_ms = 5000;
    DWORD status = 0;
    uint32_t count = 0;
    uint32_t length = 0;
    uint32_t kind = 0;
    char16_t selector[512]{};
    char16_t name[128]{};
    char16_t data[8192]{};

    char16_t url[512]{};
    double numbers[8]{};
    int32_t nodes[512]{};
    document_info documents[64]{};
};

inline void pipe_name(DWORD pid, wchar_t (&output)[64]) {
    const wchar_t prefix[] = L"\\\\.\\pipe\\ibm-dom-";
    size_t i = 0;
    while (prefix[i]) {
        output[i] = prefix[i];
        ++i;
    }
    wchar_t digits[10];
    size_t n = 0;
    do {
        digits[n++] = static_cast<wchar_t>(L'0' + pid % 10);
        pid /= 10;
    } while (pid);
    while (n) {
        output[i++] = digits[--n];
    }
    output[i] = 0;
}

template <size_t N>
bool copy(char16_t (&dest)[N], const char16_t* source) {
    size_t i = 0;
    while (source[i] && i + 1 < N) {
        dest[i] = source[i];
        ++i;
    }
    dest[i] = 0;
    return source[i] == 0;
}

class client {
public:
    explicit client(DWORD browser_pid) {
        pipe_name(browser_pid, path_);
    }

    DWORD send(packet& value, DWORD connect_timeout = 5000) const {
        if (!WaitNamedPipeW(path_, connect_timeout)) {
            return GetLastError();
        }
        HANDLE pipe = CreateFileW(path_, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
            FILE_FLAG_OVERLAPPED, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            return GetLastError();
        }
        DWORD mode = PIPE_READMODE_MESSAGE;
        DWORD status = 0;
        HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!event) {
            status = GetLastError();
            CloseHandle(pipe);
            return status;
        }
        if (!SetNamedPipeHandleState(pipe, &mode, nullptr, nullptr)) {
            status = GetLastError();
        } else {
            status = transfer(pipe, event, value, true);
            if (!status) {
                status = transfer(pipe, event, value, false);
            }
        }
        CloseHandle(event);
        CloseHandle(pipe);
        return status ? status : value.status;
    }

private:
    static DWORD transfer(HANDLE pipe, HANDLE event, packet& value, bool write) {
        OVERLAPPED overlap{};
        overlap.hEvent = event;
        ResetEvent(event);
        DWORD count = 0;
        BOOL ok = write ? WriteFile(pipe, &value, sizeof(value), &count, &overlap)
                        : ReadFile(pipe, &value, sizeof(value), &count, &overlap);
        if (!ok) {
            DWORD error = GetLastError();
            if (error != ERROR_IO_PENDING) {
                return error;
            }
            const DWORD timeout = value.timeout_ms > 60000 ? 70000 : value.timeout_ms + 10000;
            if (WaitForSingleObject(event, timeout) != WAIT_OBJECT_0) {
                CancelIoEx(pipe, &overlap);
                GetOverlappedResult(pipe, &overlap, &count, TRUE);
                return ERROR_TIMEOUT;
            }
            if (!GetOverlappedResult(pipe, &overlap, &count, FALSE)) {
                return GetLastError();
            }
        }
        return count == sizeof(value) ? 0 : ERROR_INVALID_DATA;
    }

    wchar_t path_[64]{};
};
}
