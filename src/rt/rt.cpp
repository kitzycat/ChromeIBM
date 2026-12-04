#include "rt.hpp"
#include <stddef.h>

extern "C" {

__attribute__((used)) int _fltused = 0;

void* __cdecl memcpy(void* destination, const void* source, size_t count) {
    void* result = destination;
    __asm__ volatile("rep movsb" : "+D"(destination), "+S"(source), "+c"(count) : : "memory");
    return result;
}

void* __cdecl memset(void* destination, int c, size_t count) {
    void* result = destination;
    __asm__ volatile("rep stosb" : "+D"(destination), "+c"(count) : "a"(c) : "memory");
    return result;
}

void* __cdecl memmove(void* destination, const void* source, size_t count) {
    auto* destination_bytes = static_cast<unsigned char*>(destination);
    const auto* source_bytes = static_cast<const unsigned char*>(source);
    if (destination_bytes <= source_bytes || destination_bytes >= source_bytes + count) {
        return memcpy(destination, source, count);
    }
    destination_bytes += count - 1;
    source_bytes += count - 1;
    __asm__ volatile("std\n\trep movsb\n\tcld"
        : "+D"(destination_bytes), "+S"(source_bytes), "+c"(count)
        :
        : "memory");
    return destination;
}

int __cdecl memcmp(const void* left, const void* right, size_t count) {
    const auto* left_bytes = static_cast<const unsigned char*>(left);
    const auto* right_bytes = static_cast<const unsigned char*>(right);
    for (; count; --count, ++left_bytes, ++right_bytes) {
        if (*left_bytes != *right_bytes) {
            return *left_bytes - *right_bytes;
        }
    }
    return 0;
}

size_t __cdecl strlen(const char* source) {
    const char* cursor = source;
    while (*cursor) {
        ++cursor;
    }
    return static_cast<size_t>(cursor - source);
}

size_t __cdecl wcslen(const wchar_t* source) {
    const wchar_t* cursor = source;
    while (*cursor) {
        ++cursor;
    }
    return static_cast<size_t>(cursor - source);
}

int __cdecl _purecall() {
    __builtin_trap();
}

__attribute__((naked)) void __chkstk() {
    __asm__ volatile(".intel_syntax noprefix\n"
                     "  sub   rsp, 0x10\n"
                     "  mov   [rsp], r10\n"
                     "  mov   [rsp + 8], r11\n"
                     "  xor   r11, r11\n"
                     "  lea   r10, [rsp + 0x18]\n"
                     "  sub   r10, rax\n"
                     "  cmovb r10, r11\n"
                     "  mov   r11, qword ptr gs:[0x10]\n"
                     "  cmp   r10, r11\n"
                     "  jae   2f\n"
                     "  and   r10w, 0xF000\n"
                     "1:\n"
                     "  lea   r11, [r11 - 0x1000]\n"
                     "  mov   byte ptr [r11], 0\n"
                     "  cmp   r10, r11\n"
                     "  jne   1b\n"
                     "2:\n"
                     "  mov   r10, [rsp]\n"
                     "  mov   r11, [rsp + 8]\n"
                     "  add   rsp, 0x10\n"
                     "  ret\n"
                     ".att_syntax\n");
}

using callback = void(__cdecl*)();

#pragma section(".CRT$XCA", long, read)
#pragma section(".CRT$XCZ", long, read)
#pragma comment(linker, "/merge:.CRT=.rdata")

__declspec(allocate(".CRT$XCA")) const callback ibm_xc_a[] = {nullptr};
__declspec(allocate(".CRT$XCZ")) const callback ibm_xc_z[] = {nullptr};

static constexpr int max_exit_callbacks = 32;
static callback exit_callbacks[max_exit_callbacks];
static int atexit_count = 0;

int __cdecl atexit(callback function) {
    if (atexit_count >= max_exit_callbacks) {
        return -1;
    }
    exit_callbacks[atexit_count++] = function;
    return 0;
}
}

namespace ibm::rt {

void init() {
    const callback* current = ibm_xc_a;
    const callback* end = ibm_xc_z;
    __asm__("" : "+r"(current), "+r"(end));
    for (; current < end; ++current) {
        if (*current) {
            (*current)();
        }
    }
}

void term() {
    while (atexit_count > 0) {
        exit_callbacks[--atexit_count]();
    }
}

}
