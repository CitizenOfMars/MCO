#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "IMemoryAllocator.h"

class PagingMemoryAllocator : public IMemoryAllocator {
public:
    explicit PagingMemoryAllocator(size_t totalMemoryBytes, size_t pageSize = 4096);
    ~PagingMemoryAllocator() = default;

    void admit(int pid, const std::string& name, size_t memSize) override;
    void release(int pid) override;
    MemStatus touch(int pid, uint32_t vaddr) override;
    uint8_t readByte(int pid, uint32_t vaddr) const override;
    void writeByte(int pid, uint32_t vaddr, uint8_t value) override;
    std::string visualizeMemory() const override;

    size_t getPageSize() const;
    size_t getNumPagedIn() const;
    size_t getNumPagedOut() const;

private:
    struct PageTableEntry {
        bool valid = false;
        size_t pageNumber = 0;
        size_t frameNumber = 0;
        size_t allocationSize = 0;
    };

    struct AllocationRecord {
        size_t pageCount = 0;
        size_t firstPage = 0;
        size_t allocatedBytes = 0;
        std::vector<void*> pagePointers;
    };

    size_t pageSize;
    size_t pageCount;
    size_t frameCount;
    std::vector<std::byte> backingStore;
    std::vector<PageTableEntry> pageTable;
    std::vector<bool> freeFrames;
    struct ProcessRecord {
        void* base = nullptr;
        size_t memSize = 0;
        size_t numPages = 0;
        size_t firstPage = 0;
    };

    std::unordered_map<void*, size_t> ptrToPage;
    std::unordered_map<void*, AllocationRecord> allocations;
    std::unordered_map<int, ProcessRecord> processes;

    size_t numPagedIn = 0;
    size_t numPagedOut = 0;

    size_t alignUp(size_t value) const;
    size_t findContiguousFreePages(size_t requiredPages) const;
    void pageInFrame(size_t pageIndex);
    void pageOutFrame(size_t pageIndex);
};
