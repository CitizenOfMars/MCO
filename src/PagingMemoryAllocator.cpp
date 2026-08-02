#include "PagingMemoryAllocator.h"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>

PagingMemoryAllocator::PagingMemoryAllocator(size_t totalMemoryBytes, size_t pageSize)
    : pageSize(pageSize), pageCount((totalMemoryBytes + pageSize - 1) / pageSize),
      frameCount(pageCount), backingStore(pageCount * pageSize, std::byte{0}),
      pageTable(pageCount), freeFrames(pageCount, true) {
    memoryAllocatorType = PAGING;
    maximumSize = totalMemoryBytes;
    currentAllocatedSize = 0;
}

size_t PagingMemoryAllocator::alignUp(size_t value) const {
    return (value + pageSize - 1) / pageSize;
}

size_t PagingMemoryAllocator::findContiguousFreePages(size_t requiredPages) const {
    size_t count = 0;
    for (size_t i = 0; i < frameCount; ++i) {
        if (freeFrames[i]) {
            ++count;
            if (count == requiredPages) {
                return i - requiredPages + 1;
            }
        } else {
            count = 0;
        }
    }
    return frameCount;
}

void PagingMemoryAllocator::pageInFrame(size_t pageIndex) {
    ++numPagedIn;
}

void PagingMemoryAllocator::pageOutFrame(size_t pageIndex) {
    ++numPagedOut;
}

void PagingMemoryAllocator::admit(int pid, const std::string& /*name*/, size_t memSize) {
    if (memSize == 0) {
        return;
    }

    const size_t requiredPages = alignUp(memSize);
    const size_t firstPage = findContiguousFreePages(requiredPages);
    if (firstPage == frameCount) {
        return;
    }

    AllocationRecord record;
    record.pageCount = requiredPages;
    record.firstPage = firstPage;
    record.allocatedBytes = memSize;

    for (size_t i = 0; i < requiredPages; ++i) {
        const size_t pageIndex = firstPage + i;

        if (!freeFrames[pageIndex]) {
            return;
        }

        void* pagePtr = static_cast<void*>(backingStore.data() + (pageIndex * pageSize));
        record.pagePointers.push_back(pagePtr);

        PageTableEntry& entry = pageTable[pageIndex];
        entry.valid = true;
        entry.pageNumber = pageIndex;
        entry.frameNumber = pageIndex;
        entry.allocationSize = memSize;

        freeFrames[pageIndex] = false;
        pageInFrame(pageIndex);
    }

    void* blockStart = record.pagePointers.front();
    allocations[blockStart] = record;
    ptrToPage[blockStart] = firstPage;
    currentAllocatedSize += memSize;

    ProcessRecord proc;
    proc.base = blockStart;
    proc.memSize = memSize;
    proc.numPages = requiredPages;
    proc.firstPage = firstPage;
    processes[pid] = proc;
}

void PagingMemoryAllocator::release(int pid) {
    auto pit = processes.find(pid);
    if (pit == processes.end()) {
        return;
    }

    void* base = pit->second.base;
    auto it = allocations.find(base);
    if (it == allocations.end()) {
        processes.erase(pit);
        return;
    }

    AllocationRecord& record = it->second;
    const size_t firstPage = record.firstPage;
    for (size_t i = 0; i < record.pageCount; ++i) {
        const size_t pageIndex = firstPage + i;
        PageTableEntry& entry = pageTable[pageIndex];

        if (entry.valid) {
            entry.valid = false;
            entry.pageNumber = 0;
            entry.frameNumber = 0;
            entry.allocationSize = 0;
            freeFrames[pageIndex] = true;
            pageOutFrame(pageIndex);
        }
    }

    currentAllocatedSize = (currentAllocatedSize > record.allocatedBytes)
        ? currentAllocatedSize - record.allocatedBytes
        : 0;

    ptrToPage.erase(base);
    allocations.erase(it);
    processes.erase(pit);
}

MemStatus PagingMemoryAllocator::touch(int pid, uint32_t vaddr) {
    auto pit = processes.find(pid);
    if (pit == processes.end()) return MemStatus::VIOLATION;
    if (vaddr >= pit->second.memSize) return MemStatus::VIOLATION;

    size_t page = vaddr / pageSize;
    if (page >= pit->second.numPages) return MemStatus::VIOLATION;

    void* base = pit->second.base;
    auto ait = allocations.find(base);
    if (ait == allocations.end()) return MemStatus::VIOLATION;

    return MemStatus::OK;
}

uint8_t PagingMemoryAllocator::readByte(int pid, uint32_t vaddr) const {
    auto pit = processes.find(pid);
    if (pit == processes.end()) return 0;
    if (vaddr >= pit->second.memSize) return 0;

    size_t pageIndex = vaddr / pageSize;
    size_t offset = vaddr % pageSize;

    size_t physPage = pit->second.firstPage + pageIndex;
    if (physPage >= pageCount) return 0;

    return static_cast<uint8_t>(backingStore[physPage * pageSize + offset]);
}

void PagingMemoryAllocator::writeByte(int pid, uint32_t vaddr, uint8_t value) {
    auto pit = processes.find(pid);
    if (pit == processes.end()) return;
    if (vaddr >= pit->second.memSize) return;

    size_t pageIndex = vaddr / pageSize;
    size_t offset = vaddr % pageSize;

    auto ait = allocations.find(pit->second.base);
    if (ait == allocations.end()) return;
    size_t firstPage = ait->second.firstPage;
    size_t physPage = firstPage + pageIndex;
    if (physPage >= pageCount) return;

    backingStore[physPage * pageSize + offset] = static_cast<std::byte>(value);
}

std::string PagingMemoryAllocator::visualizeMemory() const {
    std::ostringstream out;
    out << "Paging allocator summary\n";
    out << "pageSize=" << pageSize << " totalPages=" << pageCount
        << " currentAllocatedSize=" << currentAllocatedSize << "\n";
    out << "numPagedIn=" << numPagedIn << " numPagedOut=" << numPagedOut << "\n";

    for (size_t i = 0; i < pageCount; ++i) {
        out << "Page " << i << ": "
            << (pageTable[i].valid ? "allocated" : "free")
            << " frame=" << pageTable[i].frameNumber << "\n";
    }

    return out.str();
}

size_t PagingMemoryAllocator::getPageSize() const {
    return pageSize;
}

size_t PagingMemoryAllocator::getNumPagedIn() const {
    return numPagedIn;
}

size_t PagingMemoryAllocator::getNumPagedOut() const {
    return numPagedOut;
}
