#include <stddef.h>
#include <windows.h>

void* operator new(size_t size) {
    return HeapAlloc(GetProcessHeap(), 0, size ? size : 1);
}

void* operator new[](size_t size) {
    return operator new(size);
}

void operator delete(void* address) noexcept {
    if (address) {
        HeapFree(GetProcessHeap(), 0, address);
    }
}

void operator delete[](void* address) noexcept {
    operator delete(address);
}

void operator delete(void* address, size_t) noexcept {
    operator delete(address);
}

void operator delete[](void* address, size_t) noexcept {
    operator delete(address);
}
