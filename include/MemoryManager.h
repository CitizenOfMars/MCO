#pragma once
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

#include "BackingStore.h"
#include "IMemoryAllocator.h"

// Demand-paging memory manager.
//
// Physical memory is a flat byte array carved into `frameCount` frames of
// `memPerFrame` bytes. A process's pages start entirely in the backing store,
// marked invalid; a page only occupies a frame once the process actually
// references it while running on a CPU worker. When no frame is free, a FIFO
// victim is evicted to the backing store to make room.
class MemoryManager : public IMemoryAllocator {
public:
    MemoryManager(size_t maxOverallMem, size_t memPerFrame);

    void      admit(int pid, const std::string& name, size_t memSize) override;
    void      release(int pid) override;
    MemStatus touch(int pid, uint32_t vaddr) override;
    uint8_t   readByte(int pid, uint32_t vaddr) const override;
    void      writeByte(int pid, uint32_t vaddr, uint8_t value) override;
    std::string visualizeMemory() const override;

    size_t totalBytes() const { return maximumSize; }
    size_t usedBytes()  const { return currentAllocatedSize; }
    size_t freeBytes()  const { return maximumSize - currentAllocatedSize; }
    size_t frameSize()  const { return pageSize; }
    size_t frameCount() const { return frames.size(); }
    size_t residentBytes(int pid) const;

    unsigned long long pagedIn()  const { return pagedInCount; }
    unsigned long long pagedOut() const { return pagedOutCount; }

    BackingStore& store() { return backing; }

    // Pages needed to cover `memSize`, rounded up and never zero. The spec's
    // P = M / mem-per-frame truncates to zero when a process is smaller than one
    // frame (e.g. a 64-byte process with 256-byte frames), which would leave it
    // with no address space at all.
    size_t pagesFor(size_t memSize) const;

private:
    struct FrameEntry {
        int    owner    = -1;
        size_t page     = 0;
        bool   occupied = false;
    };

    struct PageTableEntry {
        int  frame = -1;
        bool valid = false;
    };

    struct ProcSpace {
        std::string name;
        size_t memSize = 0;
        std::vector<PageTableEntry> pageTable;
        size_t residentPages = 0;
    };

    size_t pageSize;
    std::vector<uint8_t>    ram;
    std::vector<FrameEntry> frames;
    std::vector<int>        freeFrames;  // indices of unoccupied frames
    std::deque<int>         fifo;        // occupied frames, oldest load first

    std::unordered_map<int, ProcSpace> spaces;
    BackingStore backing;

    unsigned long long pagedInCount  = 0;
    unsigned long long pagedOutCount = 0;

    int  obtainFrame();          // a free frame, evicting a FIFO victim if needed
    void evictFrame(int index);  // write frame out and detach it from its owner
    void detachFrame(int index); // free a frame without writing it out
};
