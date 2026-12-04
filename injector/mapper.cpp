#include "mapper.hpp"
#include "loader.hpp"

namespace {

struct handle {
    HANDLE value = nullptr;

    ~handle() {
        if (value && value != INVALID_HANDLE_VALUE) {
            CloseHandle(value);
        }
    }
};

struct mapped_view {
    const unsigned char* data;

    ~mapped_view() {
        if (data) {
            UnmapViewOfFile(data);
        }
    }
};

struct remote_allocation {
    HANDLE process;
    void* address;

    ~remote_allocation() {
        if (address) {
            VirtualFreeEx(process, address, 0, MEM_RELEASE);
        }
    }
};

bool contains_range(SIZE_T offset, SIZE_T size, SIZE_T limit) {
    return offset <= limit && size <= limit - offset;
}

const IMAGE_NT_HEADERS64* validate_image(const unsigned char* data) {
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(data);
    const auto* headers = reinterpret_cast<const IMAGE_NT_HEADERS64*>(data + dos->e_lfanew);
    const auto& optional = headers->OptionalHeader;
    if (headers->Signature != IMAGE_NT_SIGNATURE ||
        headers->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        !(headers->FileHeader.Characteristics & IMAGE_FILE_DLL) ||
        headers->FileHeader.SizeOfOptionalHeader != sizeof(optional) ||
        optional.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        optional.NumberOfRvaAndSizes != IMAGE_NUMBEROF_DIRECTORY_ENTRIES ||
        optional.SectionAlignment < 4096 ||
        (optional.SectionAlignment & (optional.SectionAlignment - 1)) ||
        optional.SizeOfImage < 4096 || optional.SizeOfImage > 0x7fffffff ||
        optional.SizeOfHeaders > optional.SizeOfImage) {
        return nullptr;
    }
    const auto* section = IMAGE_FIRST_SECTION(headers);
    const auto section_end = reinterpret_cast<const unsigned char*>(section) - data +
        static_cast<SIZE_T>(headers->FileHeader.NumberOfSections) * sizeof(*section);
    if (!headers->FileHeader.NumberOfSections || headers->FileHeader.NumberOfSections > 96 ||
        section_end > optional.SizeOfHeaders) {
        return nullptr;
    }
    DWORD section_limit = (optional.SizeOfHeaders + 4095) & ~4095u;
    bool valid_entry_point = !optional.AddressOfEntryPoint;
    for (WORD i = 0; i < headers->FileHeader.NumberOfSections; ++i, ++section) {
        const DWORD span = section->Misc.VirtualSize > section->SizeOfRawData
            ? section->Misc.VirtualSize
            : section->SizeOfRawData;
        if ((section->VirtualAddress & 4095) || section->VirtualAddress < section_limit ||
            !contains_range(section->VirtualAddress, span, optional.SizeOfImage)) {
            return nullptr;
        }
        if (span && optional.AddressOfEntryPoint >= section->VirtualAddress &&
            optional.AddressOfEntryPoint - section->VirtualAddress < span &&
            (section->Characteristics & IMAGE_SCN_MEM_EXECUTE)) {
            valid_entry_point = true;
        }
        section_limit = (section->VirtualAddress + span + 4095) & ~4095u;
    }
    for (unsigned i = 0; i < IMAGE_NUMBEROF_DIRECTORY_ENTRIES; ++i) {
        const auto& directory = optional.DataDirectory[i];
        if (i != IMAGE_DIRECTORY_ENTRY_SECURITY && directory.Size &&
            (!directory.VirtualAddress ||
                !contains_range(directory.VirtualAddress, directory.Size, optional.SizeOfImage))) {
            return nullptr;
        }
    }
    if (!valid_entry_point ||
        optional.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION].Size % sizeof(RUNTIME_FUNCTION)) {
        return nullptr;
    }
    return headers;
}

}

DWORD ibm::map_module(
    HANDLE process, HANDLE file, const void* argument, size_t argument_size, bool& resident) {
    resident = false;
    handle mapping{
        CreateFileMappingW(file, nullptr, PAGE_READONLY | SEC_IMAGE_NO_EXECUTE, 0, 0, nullptr)};
    if (!mapping.value) {
        return GetLastError();
    }
    mapped_view source{
        static_cast<const unsigned char*>(MapViewOfFile(mapping.value, FILE_MAP_READ, 0, 0, 0))};
    if (!source.data) {
        return GetLastError();
    }
    const auto* headers = validate_image(source.data);
    if (!headers) {
        return ERROR_BAD_EXE_FORMAT;
    }
    const auto& optional = headers->OptionalHeader;
    if (optional.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS].Size ||
        optional.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT].Size ||
        optional.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].Size ||
        optional.DataDirectory[IMAGE_DIRECTORY_ENTRY_LOAD_CONFIG].Size) {
        return ERROR_NOT_SUPPORTED;
    }

    USHORT process_machine;
    USHORT native_machine;
    if (!IsWow64Process2(process, &process_machine, &native_machine)) {
        return GetLastError();
    }
    if (process_machine || native_machine != IMAGE_FILE_MACHINE_AMD64) {
        return ERROR_BAD_EXE_FORMAT;
    }

    remote_allocation image{process,
        VirtualAllocEx(process, reinterpret_cast<void*>(optional.ImageBase), optional.SizeOfImage,
            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)};
    if (!image.address) {
        image.address = VirtualAllocEx(
            process, nullptr, optional.SizeOfImage, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    }
    if (!image.address) {
        return GetLastError();
    }
    if (!WriteProcessMemory(process, image.address, source.data, optional.SizeOfHeaders, nullptr)) {
        return GetLastError();
    }
    const auto* section = IMAGE_FIRST_SECTION(headers);
    for (WORD i = 0; i < headers->FileHeader.NumberOfSections; ++i, ++section) {
        if (section->SizeOfRawData &&
            !WriteProcessMemory(process,
                static_cast<unsigned char*>(image.address) + section->VirtualAddress,
                source.data + section->VirtualAddress,
                section->Misc.VirtualSize && section->Misc.VirtualSize < section->SizeOfRawData
                    ? section->Misc.VirtualSize
                    : section->SizeOfRawData,
                nullptr)) {
            return GetLastError();
        }
    }

    if (argument_size > 4096 - sizeof(mapping_context)) {
        return ERROR_BUFFER_OVERFLOW;
    }

    struct remote_handle {
        HANDLE process;
        HANDLE value = nullptr;

        ~remote_handle() {
            HANDLE local = nullptr;
            if (value &&
                DuplicateHandle(process, value, GetCurrentProcess(), &local, 0, FALSE,
                    DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE)) {
                CloseHandle(local);
            }
        }
    } source_file{process};

    if (!DuplicateHandle(
            GetCurrentProcess(), file, process, &source_file.value, GENERIC_READ, FALSE, 0)) {
        return GetLastError();
    }
    mapping_context context{{nullptr, source_file.value, nullptr, false},
        static_cast<unsigned char*>(image.address), &LoadLibraryA, &GetProcAddress, &VirtualProtect,
        &FlushInstructionCache, &RtlAddFunctionTable, &RtlDeleteFunctionTable};
    const auto code_size = reinterpret_cast<ULONG_PTR>(&mapping_loader_end) -
        reinterpret_cast<ULONG_PTR>(&mapping_loader);
    if (!code_size || code_size > 4096) {
        return ERROR_INVALID_DATA;
    }

    remote_allocation bootstrap{process,
        VirtualAllocEx(
            process, nullptr, 4096 + code_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)};
    if (!bootstrap.address) {
        return GetLastError();
    }
    auto* code = static_cast<unsigned char*>(bootstrap.address) + 4096;
    context.module.argument =
        argument_size ? static_cast<unsigned char*>(bootstrap.address) + sizeof(context) : nullptr;
    DWORD previous_protection;
    if ((argument_size &&
            !WriteProcessMemory(
                process, context.module.argument, argument, argument_size, nullptr)) ||
        !WriteProcessMemory(process, bootstrap.address, &context, sizeof(context), nullptr) ||
        !WriteProcessMemory(
            process, code, reinterpret_cast<const void*>(&mapping_loader), code_size, nullptr) ||
        !VirtualProtectEx(process, code, code_size, PAGE_EXECUTE_READ, &previous_protection) ||
        !FlushInstructionCache(process, code, code_size)) {
        return GetLastError();
    }
    handle thread{CreateRemoteThread(process, nullptr, 0,
        reinterpret_cast<LPTHREAD_START_ROUTINE>(code), bootstrap.address, 0, nullptr)};
    if (!thread.value) {
        return GetLastError();
    }

    void* mapped_image = image.address;
    image.address = nullptr;
    if (WaitForSingleObject(thread.value, INFINITE) != WAIT_OBJECT_0) {
        bootstrap.address = nullptr;
        source_file.value = nullptr;
        return GetLastError();
    }
    DWORD result;
    if (!GetExitCodeThread(thread.value, &result)) {
        return GetLastError();
    }
    if (result) {
        image.address = mapped_image;
    }
    if (result > 1) {
        return result;
    }
    resident = result == 0;
    if (resident) {
        source_file.value = nullptr;
    }
    return 0;
}
