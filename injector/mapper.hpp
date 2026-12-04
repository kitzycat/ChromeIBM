#pragma once

#include <windows.h>

namespace ibm {

DWORD map_module(
    HANDLE process, HANDLE file, const void* argument, size_t argument_size, bool& resident);

}
