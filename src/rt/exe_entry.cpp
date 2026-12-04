#include "rt.hpp"
#include <windows.h>

extern "C" int wmain(int argc, wchar_t** argv);

namespace {

int split_arguments(const wchar_t* command_line, wchar_t** argv, wchar_t* buffer) {
    int argc = 0;
    while (*command_line) {
        while (*command_line == L' ' || *command_line == L'\t') {
            ++command_line;
        }
        if (!*command_line) {
            break;
        }

        if (argv) {
            argv[argc] = buffer;
        }
        bool quoted = false;
        for (; *command_line && (quoted || (*command_line != L' ' && *command_line != L'\t'));
            ++command_line) {
            if (*command_line == L'"') {
                quoted = !quoted;
            } else if (buffer) {
                *buffer++ = *command_line;
            }
        }
        if (buffer) {
            *buffer++ = L'\0';
        }
        ++argc;
    }
    return argc;
}

}

extern "C" void wmainCRTStartup() {
    ibm::rt::init();

    const wchar_t* command_line = GetCommandLineW();
    const int argc = split_arguments(command_line, nullptr, nullptr);

    int length = 0;
    while (command_line[length]) {
        ++length;
    }

    HANDLE heap = GetProcessHeap();
    auto** argv = static_cast<wchar_t**>(HeapAlloc(heap, 0, sizeof(wchar_t*) * (argc + 1)));
    auto* store = static_cast<wchar_t*>(HeapAlloc(heap, 0, sizeof(wchar_t) * (length + argc + 1)));

    int exit_code = 1;
    if (argv && store) {
        split_arguments(command_line, argv, store);
        argv[argc] = nullptr;
        exit_code = wmain(argc, argv);
    }

    ibm::rt::term();
    ExitProcess(static_cast<UINT>(exit_code));
}
