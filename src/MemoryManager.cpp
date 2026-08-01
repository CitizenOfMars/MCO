#include "MemoryManager.h"

#include <algorithm>
#include <cstring>
#include <sstream>

MemoryManager::MemoryManager(size_t maxOverallMem, size_t memPerFrame)
    : pageSize(memPerFrame), backing(memPerFrame) {
    memoryAllocatorType  = DEMAND_PAGING;
    maximumSize          = maxOverallMem;
    currentAllocatedSize = 0;

    size_t nFrames = (pageSize > 0) ? (maxOverallMem / pageSize) : 0;
    if (nFrames == 0) nFrames = 1;  // config validation should prevent this

    ram.assign(nFrames * pageSize, 0);
    frames.assign(nFrames, FrameEntry{});
    freeFrames.reserve(nFrames);
    for (size_t i = nFrames; i-- > 0;) freeFrames.push_back(static_cast<int>(i));
}

size_t MemoryManager::pagesFor(size_t memSize) const {
    if (pageSize == 0) return 1;
    size_t pages = (memSize + pageSize - 1) / pageSize;
    return pages == 0 ? 1 : pages;
}

void MemoryManager::admit(int pid, const std::string& name, size_t memSize) {
    ProcSpace space;
    space.name    = name;
    space.memSize = memSize;
    space.pageTable.assign(pagesFor(memSize), PageTableEntry{});
    space.residentPages = 0;
    spaces[pid] = std::move(space);
    // Nothing is committed to a frame here: pages arrive on demand, and only
    // once the process is running on a CPU worker.
}

void MemoryManager::release(int pid) {
    auto it = spaces.find(pid);
    if (it != spaces.end()) {
        for (auto& pte : it->second.pageTable) {
            if (pte.valid) detachFrame(pte.frame);
        }
        spaces.erase(it);
    }
    backing.erase(pid);
}

void MemoryManager::detachFrame(int index) {
    FrameEntry& f = frames[index];
    if (!f.occupied) return;

    auto owner = spaces.find(f.owner);
    if (owner != spaces.end() && f.page < owner->second.pageTable.size()) {
        auto& pte = owner->second.pageTable[f.page];
        if (pte.valid && pte.frame == index) {
            pte.valid = false;
            pte.frame = -1;
            if (owner->second.residentPages > 0) owner->second.residentPages--;
        }
    }

    f.occupied = false;
    f.owner    = -1;

    fifo.erase(std::remove(fifo.begin(), fifo.end(), index), fifo.end());
    freeFrames.push_back(index);

    if (currentAllocatedSize >= pageSize) currentAllocatedSize -= pageSize;
    else currentAllocatedSize = 0;
}

void MemoryManager::evictFrame(int index) {
    FrameEntry& f = frames[index];
    if (f.occupied) {
        auto owner = spaces.find(f.owner);
        const std::string& name = (owner != spaces.end()) ? owner->second.name : std::string();
        backing.store(f.owner, name, f.page, &ram[static_cast<size_t>(index) * pageSize]);
        pagedOutCount++;
    }
    detachFrame(index);
}

int MemoryManager::obtainFrame() {
    if (!freeFrames.empty()) {
        int index = freeFrames.back();
        freeFrames.pop_back();
        return index;
    }

    // No free frame: FIFO picks the frame that has been resident the longest.
    if (fifo.empty()) return -1;  // only possible with zero frames configured
    int victim = fifo.front();
    evictFrame(victim);  // detachFrame() hands the frame back to freeFrames
    auto it = std::find(freeFrames.begin(), freeFrames.end(), victim);
    if (it != freeFrames.end()) freeFrames.erase(it);
    return victim;
}

MemStatus MemoryManager::touch(int pid, uint32_t vaddr) {
    auto it = spaces.find(pid);
    if (it == spaces.end()) return MemStatus::VIOLATION;

    ProcSpace& space = it->second;
    if (vaddr >= space.memSize) return MemStatus::VIOLATION;

    size_t page = vaddr / pageSize;
    if (page >= space.pageTable.size()) return MemStatus::VIOLATION;

    PageTableEntry& pte = space.pageTable[page];
    if (pte.valid) return MemStatus::OK;

    // Page fault: find a frame (evicting a victim if the system is full) and
    // bring the page in from the backing store.
    int frame = obtainFrame();
    if (frame < 0) return MemStatus::VIOLATION;

    uint8_t* dst = &ram[static_cast<size_t>(frame) * pageSize];
    if (!backing.load(pid, page, dst)) {
        std::memset(dst, 0, pageSize);  // never written: reads as zero
    }

    frames[frame] = FrameEntry{pid, page, true};
    pte.valid = true;
    pte.frame = frame;
    space.residentPages++;
    fifo.push_back(frame);
    currentAllocatedSize += pageSize;
    pagedInCount++;

    return MemStatus::FAULT;
}

uint8_t MemoryManager::readByte(int pid, uint32_t vaddr) const {
    auto it = spaces.find(pid);
    if (it == spaces.end()) return 0;

    size_t page = vaddr / pageSize;
    if (page >= it->second.pageTable.size()) return 0;

    const PageTableEntry& pte = it->second.pageTable[page];
    if (!pte.valid) return 0;

    return ram[static_cast<size_t>(pte.frame) * pageSize + (vaddr % pageSize)];
}

void MemoryManager::writeByte(int pid, uint32_t vaddr, uint8_t value) {
    auto it = spaces.find(pid);
    if (it == spaces.end()) return;

    size_t page = vaddr / pageSize;
    if (page >= it->second.pageTable.size()) return;

    PageTableEntry& pte = it->second.pageTable[page];
    if (!pte.valid) return;

    ram[static_cast<size_t>(pte.frame) * pageSize + (vaddr % pageSize)] = value;
}

size_t MemoryManager::residentBytes(int pid) const {
    auto it = spaces.find(pid);
    if (it == spaces.end()) return 0;
    return it->second.residentPages * pageSize;
}

std::string MemoryManager::visualizeMemory() const {
    std::ostringstream out;
    out << "Frames: " << frames.size() << " x " << pageSize << " bytes\n";
    for (size_t i = 0; i < frames.size(); i++) {
        out << "  [" << i << "] ";
        if (!frames[i].occupied) {
            out << "free\n";
            continue;
        }
        auto owner = spaces.find(frames[i].owner);
        out << (owner != spaces.end() ? owner->second.name : std::string("?"))
            << " page " << frames[i].page << "\n";
    }
    return out.str();
}
