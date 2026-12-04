#pragma once

#include <ibm/module.hpp>

struct mapping_context {
    ibm::module::context module;
    unsigned char* image;
    decltype(&LoadLibraryA) load_library;
    decltype(&GetProcAddress) get_proc;
    decltype(&VirtualProtect) protect;
    decltype(&FlushInstructionCache) flush;
    decltype(&RtlAddFunctionTable) add_table;
    decltype(&RtlDeleteFunctionTable) delete_table;
};

DWORD WINAPI mapping_loader(mapping_context* context);
void mapping_loader_end();
