#include "vtable.h"

#include "log.h"

#include <sys/mman.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#define PAGESIZE 4096

bool PatchVTableEntry(void** vtable, int index, void* newFunc) {
    // Protect the slot's page, not the base's: the slot can be on a later page.
    void* slotAddr = (void*)&vtable[index];
    void* pageStart = (void*)((uintptr_t)slotAddr & ~(PAGESIZE - 1));
    if (mprotect(pageStart, PAGESIZE, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        Log("mprotect failed: %s", strerror(errno));
        return false;
    }
    vtable[index] = newFunc;
    if (mprotect(pageStart, PAGESIZE, PROT_READ) != 0) {
        Log("mprotect restore failed: %s", strerror(errno));
    }

    return true;
}
