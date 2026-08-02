#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

// Outcome of a single emulated memory reference.
enum class MemStatus {
    OK,         // page is resident; the byte may be read/written now
    FAULT,      // page was not resident; one page-in was performed by this call
    VIOLATION   // address lies outside the process's dedicated memory space
};

// Interface for the emulator's memory back ends.
//
// The API is deliberately byte-granular rather than block-granular: a demand
// pager has to be able to report a fault (or an access violation) at the exact
// reference that triggered it, so the interpreter can stop, let the page be
// brought in, and restart the instruction.
class IMemoryAllocator {
public:
    enum MemoryAllocatorType {
        FLAT_MEMORY_ALLOCATOR,
        PAGING,
        DEMAND_PAGING,
    };

    virtual ~IMemoryAllocator() = default;

    // Registers a process's address space. For a demand pager this only builds
    // the page table — no frame is committed until the process actually runs.
    virtual void admit(int pid, const std::string& name, size_t memSize) = 0;

    // Returns every frame the process holds and drops its backing-store pages.
    virtual void release(int pid) = 0;

    // Ensures the page containing `vaddr` is resident, paging it in if needed.
    virtual MemStatus touch(int pid, uint32_t vaddr) = 0;

    // Valid only immediately after touch() returned OK for the same address.
    virtual uint8_t readByte(int pid, uint32_t vaddr) const = 0;
    virtual void    writeByte(int pid, uint32_t vaddr, uint8_t value) = 0;

    virtual std::string visualizeMemory() const = 0;

protected:
    MemoryAllocatorType memoryAllocatorType = DEMAND_PAGING;
    size_t maximumSize = 0;           // total physical memory, bytes
    size_t currentAllocatedSize = 0;  // bytes currently held in frames
};
