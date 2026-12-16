#include "memory.h"

#include <cctype>
#include <cstdint>

#include <unistd.h>
#ifdef HUD_MINIMAL
#include "hud_memory_probe.h"
#endif

bool IsPlausiblePointer(const void* pointer) {
    uintptr_t address = (uintptr_t)pointer;

    return address >= 0x10000 && address < 0x7FFFFFFFFFFFull && address % sizeof(void*) == 0;
}

bool IsReadableMemory(const void* address, size_t size) {
    uintptr_t value = (uintptr_t)address;
    // No alignment check, unlike IsPlausiblePointer: callers also use it before reading strings and members narrower
    // than a pointer, which can start at any byte offset.
    if (value < 0x10000 || value >= 0x7FFFFFFFFFFFull) {
        return false;
    }

#if defined(HUD_MINIMAL)
    // cs-demo-ui: one system call per probe instead of two, and no state shared between threads.
    return HudProbeReadable(address, size);
#else
    // Offset scans can hand us an address on a mapped but unreadable page (a PROT_NONE guard page), which mincore
    // reports as present.
    // write() makes the kernel do the read: copy_from_user returns EFAULT for anything unreadable without faulting the
    // process. One byte per page is enough since readability is per page, and each byte is drained right away so the
    // pipe never fills.
    static int probePipe[2] = {-1, -1};
    if (probePipe[0] == -1 && pipe(probePipe) != 0) {
        return false;
    }

    static const long pageSize = sysconf(_SC_PAGESIZE);
    if (pageSize <= 0) {
        return false;
    }

    uintptr_t current = value;
    uintptr_t end = value + size;
    while (current < end) {
        if (write(probePipe[1], (const void*)current, 1) != 1) {
            return false;
        }
        char drained;
        if (read(probePipe[0], &drained, 1) != 1) {
            return false;
        }
        current = (current & ~((uintptr_t)pageSize - 1)) + (uintptr_t)pageSize;
    }

    return true;
#endif
}

bool IsObject(const void* object) {
    return IsReadableMemory(object, sizeof(void*)) && IsPlausiblePointer(*(void* const*)object);
}

#ifdef CSDM_DEV_COMMANDS
bool ReadString(const uint8_t* address, char* string, size_t size) {
    if (address == NULL || !IsReadableMemory(address, 4)) {
        return false;
    }

    size_t length = 0;
    while (length < size - 1 && IsReadableMemory(address + length, 1) && address[length] != 0) {
        if (!isprint(address[length])) {
            return false;
        }
        string[length] = (char)address[length];
        length++;
    }
    string[length] = 0;

    return length >= 3;
}
#endif
