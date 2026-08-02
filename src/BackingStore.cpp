#include "BackingStore.h"

#include <cstring>
#include <fstream>

namespace {
const char* HEX = "0123456789abcdef";
}

BackingStore::BackingStore(size_t pageSize, const std::string& path)
    : pageSize(pageSize), path(path), lastFlush(std::chrono::steady_clock::now()) {
    // Start every emulator run from an empty store so leftovers from a previous
    // run cannot be mistaken for this run's paged-out data.
    pages.clear();
    names.clear();
    dirty = true;
    writeFile();
}

BackingStore::~BackingStore() {
    flushNow();
}

void BackingStore::store(int pid, const std::string& procName, size_t page,
                         const uint8_t* data) {
    auto& slot = pages[Key{pid, page}];
    slot.assign(data, data + pageSize);
    names[pid] = procName;
    dirty = true;
}

bool BackingStore::load(int pid, size_t page, uint8_t* out) const {
    auto it = pages.find(Key{pid, page});
    if (it == pages.end()) return false;
    std::memcpy(out, it->second.data(), pageSize);
    return true;
}

void BackingStore::erase(int pid) {
    for (auto it = pages.begin(); it != pages.end();) {
        if (it->first.pid == pid) it = pages.erase(it);
        else ++it;
    }
    names.erase(pid);
    dirty = true;
}

void BackingStore::flushIfDue() {
    if (!dirty) return;
    auto now = std::chrono::steady_clock::now();
    auto elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(now - lastFlush).count();
    if (elapsed < FLUSH_INTERVAL_MS) return;
    writeFile();
}

void BackingStore::flushNow() {
    if (!dirty) return;
    writeFile();
}

void BackingStore::writeFile() {
    std::ofstream file(path, std::ios::trunc);
    if (!file.is_open()) return;

    file << "# CSOPESY BACKING STORE\n";
    file << "# page-size=" << pageSize << " bytes\n";
    file << "# pages-stored=" << pages.size() << "\n";
    file << "# format: <pid> <process-name> <page-index> <page-contents-as-hex>\n";

    std::string hex;
    hex.reserve(pageSize * 2);
    for (const auto& [key, bytes] : pages) {
        hex.clear();
        for (uint8_t b : bytes) {
            hex.push_back(HEX[b >> 4]);
            hex.push_back(HEX[b & 0x0F]);
        }
        auto nameIt = names.find(key.pid);
        file << key.pid << ' '
             << (nameIt == names.end() ? std::string("?") : nameIt->second) << ' '
             << key.page << ' ' << hex << '\n';
    }

    file.close();  // closing flushes to disk, so the file is readable right now
    dirty = false;
    lastFlush = std::chrono::steady_clock::now();
}
