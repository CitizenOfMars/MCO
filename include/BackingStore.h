#pragma once
#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Secondary storage for pages that have been evicted from physical memory.
//
// Backed by a real text file (csopesy-backing-store.txt) that stays readable
// while the emulator runs. Writes are not buffered until exit: the file is
// rewritten whenever its contents change, throttled to at most one rewrite per
// FLUSH_INTERVAL_MS so a page-fault storm cannot drown the tick loop in I/O.
// Any command that shows memory to the user calls flushNow() first, so what is
// on disk is always current at the moment somebody looks at it.
class BackingStore {
public:
    explicit BackingStore(size_t pageSize,
                          const std::string& path = "csopesy-backing-store.txt");
    ~BackingStore();

    // Writes one page out. `data` must be `pageSize` bytes.
    void store(int pid, const std::string& procName, size_t page, const uint8_t* data);

    // Reads one page back into `out` (pageSize bytes). Returns false if the page
    // was never written — the caller then zero-fills, which is how "uninitialized
    // memory reads as 0" is implemented.
    bool load(int pid, size_t page, uint8_t* out) const;

    // Drops every page belonging to a terminated process.
    void erase(int pid);

    void flushIfDue();  // called from the tick loop; respects the throttle
    void flushNow();    // called before anything shows memory to the user

    size_t pageCount() const { return pages.size(); }

private:
    struct Key {
        int pid;
        size_t page;
        bool operator<(const Key& o) const {
            if (pid != o.pid) return pid < o.pid;
            return page < o.page;
        }
    };

    static constexpr long long FLUSH_INTERVAL_MS = 50;

    size_t pageSize;
    std::string path;
    std::map<Key, std::vector<uint8_t>> pages;
    std::map<int, std::string> names;
    bool dirty = false;
    std::chrono::steady_clock::time_point lastFlush;

    void writeFile();
};
