#pragma once

#include <windows.h>

namespace ibm::module {

struct context {
    LPTHREAD_START_ROUTINE worker = nullptr;
    HANDLE source_file = nullptr;
    void* argument = nullptr;
    bool resident = false;
};

inline BOOL start(void* reserved, LPTHREAD_START_ROUTINE worker) noexcept {
    if (!reserved) {
        return FALSE;
    }
    static_cast<context*>(reserved)->worker = worker;
    return TRUE;
}

}
