#include "loader.hpp"

namespace {

__attribute__((always_inline)) inline bool image_contains(
    const IMAGE_OPTIONAL_HEADER64& optional, ULONG_PTR address, ULONG_PTR size) {
    return address < optional.SizeOfImage && size <= optional.SizeOfImage - address;
}

__attribute__((always_inline)) inline bool has_terminated_string(
    const unsigned char* base, const IMAGE_OPTIONAL_HEADER64& optional, ULONG_PTR address) {
    for (; address < optional.SizeOfImage; ++address) {
        if (!base[address]) {
            return true;
        }
    }
    return false;
}

}

__declspec(code_seg(".ibm$a")) __attribute__((noinline)) DWORD WINAPI mapping_loader(
    mapping_context* context) {
    auto* base = context->image;
    auto* headers = reinterpret_cast<IMAGE_NT_HEADERS64*>(
        base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    auto& optional = headers->OptionalHeader;
    auto* directories = optional.DataDirectory;
    const auto delta = reinterpret_cast<ULONG_PTR>(base) - optional.ImageBase;

    if (delta) {
        const auto& relocations = directories[IMAGE_DIRECTORY_ENTRY_BASERELOC];
        if (!relocations.Size) {
            return ERROR_INVALID_ADDRESS;
        }
        DWORD offset = 0;
        while (offset < relocations.Size) {
            auto* block = reinterpret_cast<IMAGE_BASE_RELOCATION*>(
                base + relocations.VirtualAddress + offset);
            if (relocations.Size - offset < sizeof(*block) || block->SizeOfBlock < sizeof(*block) ||
                block->SizeOfBlock > relocations.Size - offset || (block->SizeOfBlock & 1)) {
                return ERROR_BAD_EXE_FORMAT;
            }
            auto* entries = reinterpret_cast<WORD*>(block + 1);
            const DWORD count = (block->SizeOfBlock - sizeof(*block)) / sizeof(WORD);
            for (DWORD i = 0; i < count; ++i) {
                const WORD type = entries[i] >> 12;
                if (!type) {
                    continue;
                }
                const ULONG_PTR address =
                    static_cast<ULONG_PTR>(block->VirtualAddress) + (entries[i] & 0xfff);
                if (type != IMAGE_REL_BASED_DIR64 ||
                    address > optional.SizeOfImage - sizeof(ULONG_PTR)) {
                    return ERROR_BAD_EXE_FORMAT;
                }
                *reinterpret_cast<ULONG_PTR*>(base + address) += delta;
            }
            offset += block->SizeOfBlock;
        }
    }

    const auto& imports = directories[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (imports.Size) {
        DWORD offset = 0;
        for (;;) {
            if (imports.Size - offset < sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
                return ERROR_BAD_EXE_FORMAT;
            }
            auto* descriptor =
                reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + imports.VirtualAddress + offset);
            if (!descriptor->Name) {
                break;
            }
            if (!has_terminated_string(base, optional, descriptor->Name)) {
                return ERROR_BAD_EXE_FORMAT;
            }
            HMODULE library =
                context->load_library(reinterpret_cast<const char*>(base + descriptor->Name));
            if (!library) {
                return ERROR_MOD_NOT_FOUND;
            }
            ULONG_PTR source = descriptor->OriginalFirstThunk ? descriptor->OriginalFirstThunk
                                                              : descriptor->FirstThunk;
            ULONG_PTR target = descriptor->FirstThunk;
            for (;; source += sizeof(ULONG_PTR), target += sizeof(ULONG_PTR)) {
                if (!image_contains(optional, source, sizeof(ULONG_PTR)) ||
                    !image_contains(optional, target, sizeof(ULONG_PTR))) {
                    return ERROR_BAD_EXE_FORMAT;
                }
                const auto thunk = *reinterpret_cast<ULONG_PTR*>(base + source);
                if (!thunk) {
                    break;
                }
                const char* name;
                if (IMAGE_SNAP_BY_ORDINAL64(thunk)) {
                    name = reinterpret_cast<const char*>(IMAGE_ORDINAL64(thunk));
                } else {
                    if (!image_contains(optional, thunk, sizeof(WORD) + 1) ||
                        !has_terminated_string(base, optional, thunk + sizeof(WORD))) {
                        return ERROR_BAD_EXE_FORMAT;
                    }
                    name = reinterpret_cast<const char*>(base + thunk + sizeof(WORD));
                }
                auto function = context->get_proc(library, name);
                if (!function) {
                    return ERROR_PROC_NOT_FOUND;
                }
                *reinterpret_cast<ULONG_PTR*>(base + target) =
                    reinterpret_cast<ULONG_PTR>(function);
            }
            offset += sizeof(*descriptor);
        }
    }

    DWORD previous_protection;
    if (!context->protect(base, optional.SizeOfHeaders, PAGE_READONLY, &previous_protection)) {
        return ERROR_ACCESS_DENIED;
    }
    const auto* section = IMAGE_FIRST_SECTION(headers);
    for (WORD i = 0; i < headers->FileHeader.NumberOfSections; ++i, ++section) {
        const DWORD size = section->Misc.VirtualSize > section->SizeOfRawData
            ? section->Misc.VirtualSize
            : section->SizeOfRawData;
        if (!size) {
            continue;
        }
        const DWORD flags = section->Characteristics;
        const bool executable = (flags & IMAGE_SCN_MEM_EXECUTE) != 0;
        const bool writable = (flags & IMAGE_SCN_MEM_WRITE) != 0;
        const bool readable = (flags & IMAGE_SCN_MEM_READ) != 0;
        DWORD protection = PAGE_NOACCESS;
        if (executable) {
            protection = writable ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ;
        } else if (writable) {
            protection = PAGE_READWRITE;
        } else if (readable) {
            protection = PAGE_READONLY;
        }

        if (!context->protect(
                base + section->VirtualAddress, size, protection, &previous_protection)) {
            return ERROR_ACCESS_DENIED;
        }
    }
    if (!context->flush(reinterpret_cast<HANDLE>(-1), base, optional.SizeOfImage)) {
        return ERROR_FUNCTION_FAILED;
    }

    const auto& exceptions = directories[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    auto* function_table = reinterpret_cast<RUNTIME_FUNCTION*>(base + exceptions.VirtualAddress);
    if (exceptions.Size &&
        !context->add_table(function_table, exceptions.Size / sizeof(*function_table),
            reinterpret_cast<DWORD64>(base))) {
        return ERROR_FUNCTION_FAILED;
    }

    using entry_function = BOOL(WINAPI*)(HINSTANCE, DWORD, LPVOID);
    auto entry_point = reinterpret_cast<entry_function>(base + optional.AddressOfEntryPoint);
    DWORD result = 0;
    if (optional.AddressOfEntryPoint &&
        !entry_point(reinterpret_cast<HINSTANCE>(base), DLL_PROCESS_ATTACH, &context->module)) {
        result = ERROR_DLL_INIT_FAILED;
    } else if (context->module.worker) {
        const DWORD status = context->module.worker(base);
        if (status == 1) {
            result = ERROR_FUNCTION_FAILED;
        } else if (status) {
            result = status;
        } else if (!context->module.resident) {
            result = 1;
        }

        if (result) {
            entry_point(reinterpret_cast<HINSTANCE>(base), DLL_PROCESS_DETACH, nullptr);
        }
    }

    if (result && exceptions.Size) {
        context->delete_table(function_table);
    }
    return result;
}

__declspec(code_seg(".ibm$z")) __attribute__((noinline)) void mapping_loader_end() {}
