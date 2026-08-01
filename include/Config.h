#pragma once
#include <string>
#include <vector>

// Emulator configuration, read from config.txt by the `initialize` command.
// Every tunable the grader may edit lives here — nothing memory- or CPU-related
// is hardcoded anywhere else in the emulator.
struct Config {
    // ── MO1 / scheduler parameters ──────────────────────────────────────────
    int          numCpu           = 4;
    std::string  scheduler        = "rr";
    long long    quantumCycles    = 5;
    long long    batchProcessFreq = 1;
    long long    minIns           = 1000;
    long long    maxIns           = 2000;
    long long    delayPerExec     = 0;

    // ── MO2 / memory parameters ─────────────────────────────────────────────
    long long    maxOverallMem    = 16384;  // total physical memory, bytes
    long long    memPerFrame      = 256;    // bytes per frame == bytes per page
    long long    minMemPerProc    = 64;     // for scheduler-start processes
    long long    maxMemPerProc    = 4096;

    // Reads `key value` pairs, one per line. Unknown keys are ignored; keys with
    // unparseable values are reported through `errors`.
    bool load(const std::string& filename, std::vector<std::string>& errors);

    // Checks every parameter against its documented range. Collects *all*
    // problems rather than bailing on the first, so one `initialize` tells the
    // user everything that is wrong with their config.txt.
    bool validate(std::vector<std::string>& errors) const;

    long long frameCount() const {
        return (memPerFrame > 0) ? (maxOverallMem / memPerFrame) : 0;
    }

    static bool isPowerOfTwo(long long v) { return v > 0 && (v & (v - 1)) == 0; }

    // Memory sizes are constrained to [2^6, 2^16] and must be powers of two.
    static constexpr long long MEM_MIN = 64;      // 2^6
    static constexpr long long MEM_MAX = 65536;   // 2^16
    static bool isValidMemSize(long long v) {
        return v >= MEM_MIN && v <= MEM_MAX && isPowerOfTwo(v);
    }
};
