#pragma once

#include "memory.hpp"

#include <windows.h>

#include <stddef.h>

namespace ibm::hook {
namespace detail {

inline char lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
}

inline bool str_eq(const char* a, const char* b, bool ignore_case) noexcept {
    for (; *a && *b; ++a, ++b) {
        if (ignore_case ? lower(*a) != lower(*b) : *a != *b) {
            return false;
        }
    }
    return *a == *b;
}

}

class slot_hook {
public:
    slot_hook() = default;

    slot_hook(void** slot, void* detour) {
        install(slot, detour);
    }

    ~slot_hook() {
        remove();
    }

    slot_hook(const slot_hook&) = delete;
    slot_hook& operator=(const slot_hook&) = delete;

    slot_hook(slot_hook&& other) noexcept : slot_(other.slot_), original_(other.original_) {
        other.slot_ = nullptr;
    }

    slot_hook& operator=(slot_hook&& other) noexcept {
        if (this != &other) {
            remove();
            slot_ = other.slot_;
            original_ = other.original_;
            other.slot_ = nullptr;
        }
        return *this;
    }

    bool install(void** slot, void* detour) {
        remove();
        if (!slot) {
            return false;
        }
        mem::protect_guard guard{slot, sizeof(void*)};
        if (!guard) {
            return false;
        }
        original_ = *slot;
        *slot = detour;
        slot_ = slot;
        return true;
    }

    void remove() {
        if (!slot_) {
            return;
        }
        mem::protect_guard guard{slot_, sizeof(void*)};
        if (guard) {
            *slot_ = original_;
        }
        slot_ = nullptr;
    }

    [[nodiscard]] bool installed() const noexcept {
        return slot_ != nullptr;
    }

    template <class Fn = void*>
    [[nodiscard]] Fn original() const noexcept {
        return reinterpret_cast<Fn>(original_);
    }

private:
    void** slot_ = nullptr;
    void* original_ = nullptr;
};

[[nodiscard]] inline void** vtable_slot(void* instance, size_t index) noexcept {
    return *reinterpret_cast<void***>(instance) + index;
}

[[nodiscard]] inline slot_hook vmt(void* instance, size_t index, void* detour) {
    return slot_hook{vtable_slot(instance, index), detour};
}

[[nodiscard]] inline void** iat_slot(const char* module, const char* dll, const char* func) {
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleA(module));
    if (!base) {
        return nullptr;
    }

    const auto* headers = mem::nt_headers(reinterpret_cast<uintptr_t>(base));
    const auto& imports = headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!imports.VirtualAddress) {
        return nullptr;
    }

    for (auto* descriptor =
             reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports.VirtualAddress);
        descriptor->Name; ++descriptor) {
        if (!detail::str_eq(reinterpret_cast<const char*>(base + descriptor->Name), dll, true)) {
            continue;
        }

        auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base +
            (descriptor->OriginalFirstThunk ? descriptor->OriginalFirstThunk
                                            : descriptor->FirstThunk));
        auto* thunks = reinterpret_cast<IMAGE_THUNK_DATA*>(base + descriptor->FirstThunk);

        for (; names->u1.AddressOfData; ++names, ++thunks) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) {
                continue;
            }
            auto* by_name =
                reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
            if (detail::str_eq(reinterpret_cast<const char*>(by_name->Name), func, false)) {
                return reinterpret_cast<void**>(&thunks->u1.Function);
            }
        }
    }
    return nullptr;
}

[[nodiscard]] inline slot_hook iat(
    const char* module, const char* dll, const char* func, void* detour) {
    return slot_hook{iat_slot(module, dll, func), detour};
}

}
