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

void* PagingMemoryAllocator::allocate(size_t size) {
    if (size == 0) {
        return nullptr;
    }

    const size_t requiredPages = alignUp(size);
    const size_t firstPage = findContiguousFreePages(requiredPages);
    if (firstPage == frameCount) {
        return nullptr;
    }

    const size_t bytesRequested = size;
    AllocationRecord record;
    record.pageCount = requiredPages;
    record.firstPage = firstPage;
    record.allocatedBytes = bytesRequested;

    for (size_t i = 0; i < requiredPages; ++i) {
        const size_t pageIndex = firstPage + i;

        if (!freeFrames[pageIndex]) {
            return nullptr;
        }

        void* pagePtr = static_cast<void*>(backingStore.data() + (pageIndex * pageSize));
        record.pagePointers.push_back(pagePtr);

        PageTableEntry& entry = pageTable[pageIndex];
        entry.valid = true;
        entry.pageNumber = pageIndex;
        entry.frameNumber = pageIndex;
        entry.allocationSize = bytesRequested;

        freeFrames[pageIndex] = false;
        pageInFrame(pageIndex);
    }

    void* blockStart = record.pagePointers.front();
    allocations[blockStart] = record;
    ptrToPage[blockStart] = firstPage;
    currentAllocatedSize += bytesRequested;

    return blockStart;
}

void PagingMemoryAllocator::deallocate(void* ptr) {
    if (ptr == nullptr) {
        return;
    }

    auto it = allocations.find(ptr);
    if (it == allocations.end()) {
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

    ptrToPage.erase(ptr);
    allocations.erase(it);
}

std::string PagingMemoryAllocator::visualizeMemory() {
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
