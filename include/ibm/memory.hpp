#pragma once

#include <windows.h>

#include <initializer_list>
#include <stddef.h>
#include <stdint.h>

namespace ibm::mem {

struct module_info {
    uintptr_t base = 0;
    size_t size = 0;

    [[nodiscard]] explicit operator bool() const noexcept {
        return base != 0;
    }

    [[nodiscard]] bool contains(uintptr_t address) const noexcept {
        return address >= base && address < base + size;
    }
};

[[nodiscard]] inline const IMAGE_NT_HEADERS* nt_headers(uintptr_t base) noexcept {
    return reinterpret_cast<const IMAGE_NT_HEADERS*>(
        base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
}

[[nodiscard]] inline module_info module(const char* name = nullptr) noexcept {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleA(name));
    if (!base) {
        return {};
    }
    return {base, nt_headers(base)->OptionalHeader.SizeOfImage};
}

struct pattern {
    static constexpr size_t max_size = 256;

    uint8_t bytes[max_size];
    bool wild[max_size];
    size_t size = 0;

    explicit pattern(const char* cursor) noexcept {
        while (*cursor) {
            if (*cursor == ' ') {
                ++cursor;
                continue;
            }
            if (size == max_size) {
                size = 0;
                return;
            }
            if (*cursor == '?') {
                wild[size] = true;
                bytes[size++] = 0;
                cursor += cursor[1] == '?' ? 2 : 1;
            } else if (hex_digit(cursor[0]) >= 0 && hex_digit(cursor[1]) >= 0) {
                wild[size] = false;
                bytes[size++] =
                    static_cast<uint8_t>(hex_digit(cursor[0]) << 4 | hex_digit(cursor[1]));
                cursor += 2;
            } else {
                size = 0;
                return;
            }
        }
    }

private:
    static int hex_digit(char c) noexcept {
        if (c >= '0' && c <= '9') {
            return c - '0';
        }
        if (c >= 'a' && c <= 'f') {
            return c - 'a' + 10;
        }
        if (c >= 'A' && c <= 'F') {
            return c - 'A' + 10;
        }
        return -1;
    }
};

[[nodiscard]] inline uintptr_t find_pattern(
    uintptr_t start, size_t size, const pattern& signature) noexcept {
    if (!signature.size || signature.size > size) {
        return 0;
    }

    const auto* data = reinterpret_cast<const uint8_t*>(start);
    const size_t last = size - signature.size;
    for (size_t i = 0; i <= last; ++i) {
        size_t j = 0;
        while (j < signature.size && (signature.wild[j] || data[i + j] == signature.bytes[j])) {
            ++j;
        }
        if (j == signature.size) {
            return start + i;
        }
    }
    return 0;
}

[[nodiscard]] inline uintptr_t find_pattern(
    uintptr_t start, size_t size, const char* signature) noexcept {
    return find_pattern(start, size, pattern{signature});
}

[[nodiscard]] inline uintptr_t find_pattern(
    const module_info& image, const char* signature) noexcept {
    if (!image) {
        return 0;
    }
    const pattern parsed_signature{signature};
    const auto* headers = nt_headers(image.base);
    const auto* section = IMAGE_FIRST_SECTION(headers);
    for (WORD i = 0; i < headers->FileHeader.NumberOfSections; ++i, ++section) {
        if (!(section->Characteristics & IMAGE_SCN_MEM_EXECUTE)) {
            continue;
        }
        if (auto hit = find_pattern(image.base + section->VirtualAddress, section->Misc.VirtualSize,
                parsed_signature)) {
            return hit;
        }
    }
    return 0;
}

[[nodiscard]] inline uintptr_t find_pattern(
    const char* module_name, const char* signature) noexcept {
    return find_pattern(module(module_name), signature);
}

template <class T>
[[nodiscard]] inline T read(uintptr_t address) noexcept {
    T out;
    __builtin_memcpy(&out, reinterpret_cast<const void*>(address), sizeof(T));
    return out;
}

template <class T>
inline void write(uintptr_t address, const T& value) noexcept {
    __builtin_memcpy(reinterpret_cast<void*>(address), &value, sizeof(T));
}

[[nodiscard]] inline uintptr_t resolve_rel(
    uintptr_t instruction, size_t displacement_offset, size_t instruction_length) noexcept {
    if (!instruction) {
        return 0;
    }
    return instruction + instruction_length +
        static_cast<intptr_t>(read<int32_t>(instruction + displacement_offset));
}

class protect_guard {
public:
    protect_guard(void* address, size_t size, DWORD protection = 0) noexcept
        : addr_(address), size_(size) {
        if (!protection) {
            MEMORY_BASIC_INFORMATION region;
            if (!VirtualQuery(address, &region, sizeof(region))) {
                return;
            }
            constexpr DWORD executable_pages =
                PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
            const bool executable = (region.Protect & executable_pages) != 0;
            const bool file_backed = region.Type == MEM_IMAGE || region.Type == MEM_MAPPED;
            if (executable) {
                protection = file_backed ? PAGE_EXECUTE_WRITECOPY : PAGE_EXECUTE_READWRITE;
            } else {
                protection = file_backed ? PAGE_WRITECOPY : PAGE_READWRITE;
            }
        }
        ok_ = VirtualProtect(addr_, size_, protection, &old_) != 0;
    }

    ~protect_guard() {
        DWORD previous_protection;
        if (ok_) {
            VirtualProtect(addr_, size_, old_, &previous_protection);
        }
    }

    protect_guard(const protect_guard&) = delete;
    protect_guard& operator=(const protect_guard&) = delete;

    [[nodiscard]] explicit operator bool() const noexcept {
        return ok_;
    }

private:
    void* addr_;
    size_t size_;
    DWORD old_ = 0;
    bool ok_ = false;
};

inline bool patch(
    uintptr_t address, const void* bytes, size_t size, void* original = nullptr) noexcept {
    auto* dst = reinterpret_cast<void*>(address);
    protect_guard guard{dst, size};
    if (!guard) {
        return false;
    }
    if (original) {
        __builtin_memcpy(original, dst, size);
    }
    __builtin_memcpy(dst, bytes, size);
    FlushInstructionCache(GetCurrentProcess(), dst, size);
    return true;
}

inline bool patch(
    uintptr_t address, std::initializer_list<uint8_t> bytes, void* original = nullptr) noexcept {
    return patch(address, bytes.begin(), bytes.size(), original);
}

inline bool nop(uintptr_t address, size_t size, void* original = nullptr) noexcept {
    auto* dst = reinterpret_cast<void*>(address);
    protect_guard guard{dst, size};
    if (!guard) {
        return false;
    }
    if (original) {
        __builtin_memcpy(original, dst, size);
    }
    __builtin_memset(dst, 0x90, size);
    FlushInstructionCache(GetCurrentProcess(), dst, size);
    return true;
}

}
