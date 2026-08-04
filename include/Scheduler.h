#pragma once
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Config.h"
#include "MemoryManager.h"
#include "ProcessModel.h"

class Scheduler {
public:
    explicit Scheduler(const Config& cfg);
    ~Scheduler();

    void start();
    void stop();

    // Process creation. Both return nullptr if the name is already taken.
    std::shared_ptr<Process> createProcess(const std::string& name, size_t memSize);
    std::shared_ptr<Process> createProcess(const std::string& name, size_t memSize,
                                           std::vector<Instruction> instructions);

    // Rolls a memory size for a process the user did not size explicitly.
    size_t rollMemorySize();

    // Batch generation toggle
    void startGenerating();
    void stopGenerating();

    // ── snapshots ────────────────────────────────────────────────────────────
    // Everything the console displays is copied out under the scheduler's lock,
    // so no console command ever reads a Process the tick thread is mutating.

    struct ProcInfo {
        int id = 0;
        std::string name;
        std::string createdAt;
        int coreId = -1;
        int currentLine = 0;
        int totalLines = 0;
        bool finished = false;
        bool violated = false;
        std::string violationTime;
        uint32_t violationAddress = 0;
        size_t memSize = 0;
        size_t residentBytes = 0;
        int variableCount = 0;
    };

    struct Snapshot {
        long long cpuCycle = 0;
        int numCores = 0;
        int busyCores = 0;
        std::vector<ProcInfo> procs;

        size_t totalMemory = 0;
        size_t usedMemory = 0;
        size_t freeMemory = 0;
        size_t frameSize = 0;
        size_t frameCount = 0;

        unsigned long long idleTicks = 0;
        unsigned long long activeTicks = 0;
        unsigned long long pagedIn = 0;
        unsigned long long pagedOut = 0;
    };

    Snapshot getSnapshot();

    // Copies one process's detail plus its log. False if no such process.
    bool getProcessDetail(const std::string& name, ProcInfo& info,
                          std::vector<std::string>& logs);

    bool hasProcess(const std::string& name);

    // Brings csopesy-backing-store.txt up to date. Called before any command
    // that shows memory to the user, so the file on disk is current whenever
    // somebody looks at it.
    void flushBackingStore();

    const Config& config() const { return cfg; }

private:
    Config cfg;
    std::unique_ptr<MemoryManager> mem;

    std::vector<std::shared_ptr<Process>> allProcesses;
    std::deque<std::shared_ptr<Process>> readyQueue;
    std::vector<std::shared_ptr<Process>> coreSlots;  // size = numCpu
    std::vector<long long> coreQuantumTicks;          // for RR
    std::vector<long long> coreDelayCounter;          // for delay-per-exec

    std::thread tickThread;
    std::atomic<bool> running{false};
    std::atomic<bool> generating{false};

    long long cpuCycle = 0;
    int nextProcessId = 1;
    int nextProcessNumber = 1;

    unsigned long long idleTicks = 0;
    unsigned long long activeTicks = 0;

    std::mutex mtx;

    void tickLoop();
    std::shared_ptr<Process> makeProcess(const std::string& name, size_t memSize,
                                         std::vector<Instruction> instructions);
    std::shared_ptr<Process> makeRandomProcess(const std::string& name);
    std::vector<Instruction> generateInstructions(int count, size_t memSize,
                                                  int nestDepth = 0);
    ProcInfo describe(const std::shared_ptr<Process>& p) const;  // caller holds mtx
    std::string nowTimestamp();
};
