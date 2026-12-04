#pragma once

#include "memory.hpp"

namespace ibm::chrome {

struct contract {
    uint8_t guid[16];
    uint32_t age;
    uint32_t image_size;
    uint32_t all_contents;
    uint32_t destroy_contents;
    uint32_t primary_frame;
    uint32_t committed_url;
    uint32_t live_frame;
    uint32_t execute;
    uint32_t execute_isolated;
    uint32_t ui_runner;
    uint32_t post_task;
    uint32_t destroy_runner;
};

namespace detail {

struct vector {
    void** data;
    size_t size;
    size_t capacity;
};

struct string {
    const char16_t* data;
    size_t size;
    size_t capacity;
};

static_assert(sizeof(vector) == 24 && sizeof(string) == 24);

struct task {
    LONG refs = 1;
    uint32_t padding = 0;
    void (*invoke)(task*);
    void (*destroy)(task*);
    bool (*query)(task*, bool);
    HANDLE done;
    DWORD (*function)(void*);
    void* argument;
    DWORD result = ERROR_CANCELLED;
};

static_assert(offsetof(task, done) == 32);

inline void invoke(task* value) {
    value->result = value->function(value->argument);
}

inline bool query(task*, bool maybe_valid) {
    return maybe_valid;
}

__attribute__((naked)) inline void destroy(task*) {
    __asm__("movq 32(%rcx), %rcx\n\tjmpq *__imp_SetEvent(%rip)");
}

inline void release_runner(void* runner, uintptr_t destroy_runner) {
    if (!InterlockedDecrement(reinterpret_cast<LONG*>(static_cast<uint8_t*>(runner) + 8))) {
        reinterpret_cast<void (*)(void*)>(destroy_runner)(runner);
    }
}

inline DWORD dispatch(void* runner, uintptr_t post_task, uintptr_t destroy_runner,
    DWORD (*function)(void*), void* argument) {
    if (!runner) {
        return ERROR_INVALID_STATE;
    }
    HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!done) {
        const DWORD error = GetLastError();
        release_runner(runner, destroy_runner);
        return error;
    }
    task value{1, 0, invoke, destroy, query, done, function, argument};

    const uintptr_t location[4] = {0, 0, static_cast<uintptr_t>(-1), post_task};
    auto* closure = &value;
    reinterpret_cast<bool (*)(void*, const void*, task**)>(post_task)(runner, location, &closure);
    release_runner(runner, destroy_runner);

    const DWORD wait = WaitForSingleObject(done, INFINITE);
    CloseHandle(done);
    return wait == WAIT_OBJECT_0 ? value.result : ERROR_FUNCTION_FAILED;
}

}

class bridge {
public:
    explicit bridge(const contract& build) : build_(build), module_(mem::module("chrome.dll")) {}

    [[nodiscard]] bool matches() const noexcept {
        if (!module_ || module_.size != build_.image_size) {
            return false;
        }
        const auto& dir = mem::nt_headers(module_.base)
                              ->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
        if (!dir.VirtualAddress || dir.Size < sizeof(IMAGE_DEBUG_DIRECTORY)) {
            return false;
        }
        auto* debug =
            reinterpret_cast<const IMAGE_DEBUG_DIRECTORY*>(module_.base + dir.VirtualAddress);
        for (size_t i = 0; i < dir.Size / sizeof(*debug); ++i) {
            if (debug[i].Type != IMAGE_DEBUG_TYPE_CODEVIEW || debug[i].SizeOfData < 24) {
                continue;
            }
            auto* cv = reinterpret_cast<const uint8_t*>(module_.base + debug[i].AddressOfRawData);
            if (!__builtin_memcmp(cv, "RSDS", 4) && !__builtin_memcmp(cv + 4, build_.guid, 16) &&
                *reinterpret_cast<const uint32_t*>(cv + 20) == build_.age) {
                return true;
            }
        }
        return false;
    }

    DWORD on_ui(DWORD (*function)(void*), void* argument) const {
        if (!matches()) {
            return ERROR_REVISION_MISMATCH;
        }

        constexpr wchar_t child[] = L"--type=";
        for (const wchar_t* cursor = GetCommandLineW(); *cursor; ++cursor) {
            size_t i = 0;
            while (child[i] && cursor[i] == child[i]) {
                ++i;
            }
            if (!child[i]) {
                return ERROR_NOT_SUPPORTED;
            }
        }

        const uint8_t traits[8] = {0, 0, 0, 0, 2};
        void* runner = nullptr;
        at<void (*)(void**, const void*)>(build_.ui_runner)(&runner, traits);
        return detail::dispatch(runner, module_.base + build_.post_task,
            module_.base + build_.destroy_runner, function, argument);
    }

    void for_each(void (*visit)(const bridge&, void*, const char*, void*), void* argument) const {
        detail::vector contents{};
        at<void (*)(detail::vector*)>(build_.all_contents)(&contents);
        for (size_t i = 0; i < contents.size; ++i) {
            void* frame = at<void* (*)(void*)>(build_.primary_frame)(contents.data[i]);
            if (!frame || !at<bool (*)(void*)>(build_.live_frame)(frame)) {
                continue;
            }
            auto* url = at<const uint8_t* (*)(void*)>(build_.committed_url)(frame);
            const char* text = url[23] & 0x80 ? *reinterpret_cast<const char* const*>(url)
                                              : reinterpret_cast<const char*>(url);
            visit(*this, frame, text, argument);
        }

        auto* value = &contents;
        at<void (*)(detail::vector**)>(build_.destroy_contents)(&value);
    }

    void evaluate(void* frame, const char16_t* source, size_t size, int world = 1) const {
        const detail::string script{source, size, size | (size_t{1} << 63)};
        void* callback = nullptr;
        if (world) {
            at<void (*)(void*, const detail::string*, void**, int)>(build_.execute_isolated)(
                frame, &script, &callback, world);
        } else {
            at<void (*)(void*, const detail::string*, void**)>(build_.execute)(
                frame, &script, &callback);
        }
    }

private:
    template <class T>
    T at(uint32_t rva) const {
        return reinterpret_cast<T>(module_.base + rva);
    }

    const contract& build_;
    mem::module_info module_;
};

}
