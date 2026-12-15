#include <sys/uio.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>

#include "hud_memory_probe.h"

static std::atomic<int> probeFaults{0};
// File scope, not function-local: tools/test_build_folder.py holds every hud_ file to that.
static const uintptr_t pageSize = (uintptr_t)sysconf(_SC_PAGESIZE);
static const pid_t self = getpid();

// One byte of every page, read by the kernel: it reports a bad address instead of faulting the game.
bool HudProbeReadable(const void* address, size_t size) {
    uintptr_t start = (uintptr_t)address;
    uintptr_t end = start + (size > 0 ? size : 1);
    if (end < start) {
        return false;
    }

    constexpr int kPagesPerCall = 16;
    for (uintptr_t probe = start; probe < end;) {
        char bytes[kPagesPerCall];
        iovec remote[kPagesPerCall];
        int count = 0;
        for (; probe < end && count < kPagesPerCall; probe = (probe & ~(pageSize - 1)) + pageSize) {
            remote[count++] = {(void*)probe, 1};
        }
        iovec local = {bytes, (size_t)count};
        if (process_vm_readv(self, &local, 1, remote, (unsigned long)count, 0) != count) {
            probeFaults.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    }
    return true;
}

int HudTakeProbeFaultCount() { return probeFaults.exchange(0, std::memory_order_relaxed); }
