#pragma once
#include <vector>
#include <deque>
#include <memory>
#include <thread>
#include <mutex>
#include <atomic>
#include <string>
#include "Config.h"
#include "Process.h"

class Scheduler {
public:
    explicit Scheduler(const Config& cfg);
    ~Scheduler();

    void start();
    void stop();

    // Process creation
    std::shared_ptr<Process> createProcess(const std::string& name);
    std::shared_ptr<Process> findProcess(const std::string& name);

    // Batch generation toggle
    void startGenerating();
    void stopGenerating();

    // Snapshot for display (caller must NOT hold mtx)
    struct Snapshot {
        int cpuCycle;
        int numCores;
        std::vector<std::shared_ptr<Process>> allProcesses;
        std::vector<int> coreAssignments; // process id per core (-1 = idle)
    };
    Snapshot getSnapshot();

    std::mutex mtx;

private:
    Config cfg;
    std::vector<std::shared_ptr<Process>> allProcesses;
    std::deque<std::shared_ptr<Process>> readyQueue;
    std::vector<std::shared_ptr<Process>> coreSlots; // size = numCpu
    std::vector<int> coreQuantumTicks;               // for RR

    std::thread tickThread;
    std::atomic<bool> running{false};
    std::atomic<bool> generating{false};

    int cpuCycle = 0;
    int nextProcessId = 1;
    int nextProcessNumber = 1;

    // delay tracking: how many extra ticks have been waited per core
    std::vector<int> coreDelayCounter;

    void tickLoop();
    std::shared_ptr<Process> makeProcess(const std::string& name);
    std::vector<Instruction> generateInstructions(int count, int nestDepth = 0);
    std::string nowTimestamp();
};
