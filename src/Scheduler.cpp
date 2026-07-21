#include "Scheduler.h"
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <cstdlib>
#include <algorithm>

static std::string makeTimestamp() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    std::ostringstream ss;
    ss << std::put_time(&tm, "(%m/%d/%Y %I:%M:%S%p)");
    return ss.str();
}

Scheduler::Scheduler(const Config& cfg)
    : cfg(cfg),
      coreSlots(cfg.numCpu, nullptr),
      coreQuantumTicks(cfg.numCpu, 0),
      coreDelayCounter(cfg.numCpu, 0),
      memoryBlocks({MemoryBlock{0, cfg.maxOverallMem, nullptr}})
{}

Scheduler::~Scheduler() {
    stop();
}

void Scheduler::start() {
    if (running) return;
    sessionStartedAt = makeTimestamp();
    sessionEndedAt.clear();
    running = true;
    tickThread = std::thread(&Scheduler::tickLoop, this);
}

void Scheduler::stop() {
    running = false;
    if (tickThread.joinable()) tickThread.join();
    if (sessionEndedAt.empty()) sessionEndedAt = makeTimestamp();
}

void Scheduler::startGenerating() { generating = true; }
void Scheduler::stopGenerating()  { generating = false; }

std::shared_ptr<Process> Scheduler::createProcess(const std::string& name) {
    std::lock_guard<std::mutex> lock(mtx);
    auto proc = makeProcess(name);
    allProcesses.push_back(proc);
    readyQueue.push_back(proc);
    return proc;
}

std::shared_ptr<Process> Scheduler::findProcess(const std::string& name) {
    std::lock_guard<std::mutex> lock(mtx);
    for (auto& p : allProcesses)
        if (p->name == name) return p;
    return nullptr;
}

Scheduler::Snapshot Scheduler::getSnapshot() {
    std::lock_guard<std::mutex> lock(mtx);
    Snapshot s;
    s.cpuCycle = cpuCycle;
    s.numCores = cfg.numCpu;
    s.allProcesses = allProcesses;
    s.coreAssignments.resize(cfg.numCpu, -1);
    for (int i = 0; i < cfg.numCpu; i++)
        if (coreSlots[i]) s.coreAssignments[i] = coreSlots[i]->id;
    s.readyQueue = readyQueue;
    return s;
}

bool Scheduler::hasPendingWork() {
    std::lock_guard<std::mutex> lock(mtx);
    if (!readyQueue.empty()) return true;
    for (const auto& proc : coreSlots)
        if (proc) return true;
    return false;
}

std::string Scheduler::getSessionStartedAt() {
    std::lock_guard<std::mutex> lock(mtx);
    return sessionStartedAt;
}

std::string Scheduler::getSessionEndedAt() {
    std::lock_guard<std::mutex> lock(mtx);
    return sessionEndedAt;
}

void Scheduler::clearAllProcesses() {
    std::lock_guard<std::mutex> lock(mtx);
    allProcesses.clear();
    readyQueue.clear();
    std::fill(coreSlots.begin(), coreSlots.end(), nullptr);
    std::fill(coreQuantumTicks.begin(), coreQuantumTicks.end(), 0);
    std::fill(coreDelayCounter.begin(), coreDelayCounter.end(), 0);
    memoryBlocks.clear();
    memoryBlocks.push_back(MemoryBlock{0, cfg.maxOverallMem, nullptr});
}

// ── tick loop ────────────────────────────────────────────────────────────────

void Scheduler::tickLoop() {
    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));

        std::lock_guard<std::mutex> lock(mtx);
        cpuCycle++;

        // Generate new process using the configured batch frequency.
        if (generating && (cpuCycle % std::max(1, cfg.batchProcessFreq) == 0)) {
            int inMemoryCount = 0;
            for (const auto& p : allProcesses) if (p->inMemory) ++inMemoryCount;
            if (inMemoryCount < 4) {
                std::ostringstream name;
                name << "p" << std::setw(2) << std::setfill('0') << nextProcessNumber++;
                auto proc = makeProcess(name.str());
                allProcesses.push_back(proc);
                readyQueue.push_back(proc);
            }
        }

        // Execute one instruction per active core (respecting delay-per-exec)
        for (int i = 0; i < cfg.numCpu; i++) {
            auto& proc = coreSlots[i];
            if (!proc) continue;

            bool shouldExecute = false;
            if (cfg.delayPerExec == 0) {
                shouldExecute = true;
            } else {
                coreDelayCounter[i]++;
                if (coreDelayCounter[i] > cfg.delayPerExec) {
                    coreDelayCounter[i] = 0;
                    shouldExecute = true;
                }
            }

            if (shouldExecute) {
                proc->executeNextInstruction(i);
                coreQuantumTicks[i]++;
            }

            // Check if finished
            if (proc->hasFinished()) {
                freeMemory(proc);
                proc->coreId = -1;
                proc = nullptr;
                continue;
            }

            // RR preemption
            if (cfg.scheduler == "rr" && coreQuantumTicks[i] >= cfg.quantumCycles) {
                proc->coreId = -1;
                readyQueue.push_back(proc);
                proc = nullptr;
                coreQuantumTicks[i] = 0;
            }
        }

        // Assign idle cores from ready queue (done AFTER execution so preempted
        // slots are refilled within the same tick — avoids snapshot seeing all -1)
        for (int i = 0; i < cfg.numCpu; i++) {
            if (coreSlots[i] || readyQueue.empty()) continue;

            int attempts = (int)readyQueue.size();
            while (attempts-- > 0 && !readyQueue.empty()) {
                auto proc = readyQueue.front();
                readyQueue.pop_front();

                bool canRun = proc->inMemory || allocateMemory(proc);
                if (canRun) {
                    coreSlots[i] = proc;
                    proc->coreId = i;
                    coreQuantumTicks[i] = 0;
                    coreDelayCounter[i] = 0;
                    break;
                }

                // Memory full: move process to queue tail
                readyQueue.push_back(proc);
            }
        }

        if (generating && cfg.quantumCycles > 0 && cpuCycle % std::max(1, cfg.quantumCycles) == 0) {
            writeMemorySnapshot();
        }
    }
}

// ── helpers ──────────────────────────────────────────────────────────────────

std::shared_ptr<Process> Scheduler::makeProcess(const std::string& name) {
    int count = cfg.minIns + rand() % (cfg.maxIns - cfg.minIns + 1);
    auto instrs = generateInstructions(count, 0);
    auto proc = std::make_shared<Process>(name, nextProcessId++, makeTimestamp(), std::move(instrs));
    proc->memorySize = cfg.memPerProc;
    return proc;
}

bool Scheduler::allocateMemory(const std::shared_ptr<Process>& proc) {
    if (proc->inMemory) return true;
    int needed = cfg.memPerProc;
    for (size_t i = 0; i < memoryBlocks.size(); ++i) {
        auto& block = memoryBlocks[i];
        if (!block.isFree() || block.size < needed) continue;

        int allocationStart = block.start;
        if (block.size == needed) {
            block.proc = proc;
        } else {
            MemoryBlock allocated{block.start, needed, proc};
            block.start += needed;
            block.size -= needed;
            memoryBlocks.insert(memoryBlocks.begin() + i, allocated);
        }

        proc->memoryStart = allocationStart;
        proc->memorySize = needed;
        proc->inMemory = true;
        return true;
    }
    return false;
}

void Scheduler::freeMemory(const std::shared_ptr<Process>& proc) {
    for (size_t i = 0; i < memoryBlocks.size(); ++i) {
        auto& block = memoryBlocks[i];
        if (block.proc != proc) continue;

        block.proc = nullptr;
        proc->inMemory = false;
        proc->memoryStart = -1;

        if (i > 0 && memoryBlocks[i - 1].isFree()) {
            memoryBlocks[i - 1].size += block.size;
            memoryBlocks.erase(memoryBlocks.begin() + i);
            i--;
        }
        if (i + 1 < memoryBlocks.size() && memoryBlocks[i + 1].isFree()) {
            memoryBlocks[i].size += memoryBlocks[i + 1].size;
            memoryBlocks.erase(memoryBlocks.begin() + i + 1);
        }
        return;
    }
}

int Scheduler::computeExternalFragmentation() const {
    int freeBytes = 0;
    for (const auto& block : memoryBlocks)
        if (block.isFree()) freeBytes += block.size;
    return freeBytes;
}

std::string Scheduler::formatMemoryDump() const {
    std::ostringstream out;
    out << "----end---- = " << cfg.maxOverallMem << "\n\n";
    for (int i = (int)memoryBlocks.size() - 1; i >= 0; --i) {
        const auto& block = memoryBlocks[i];
        int upper = block.start + block.size;
        out << upper << "\n";
        if (block.proc)
            out << block.proc->name << "\n";
        else
            out << "\n";
        out << block.start << "\n";
        if (i > 0) out << "\n";
    }
    out << "\n----start---- = 0\n";
    return out.str();
}

void Scheduler::writeMemorySnapshot() {
    int inMemoryCount = 0;
    for (const auto& p : allProcesses)
        if (p->inMemory) inMemoryCount++;

    int freeBytes = computeExternalFragmentation();
    double freeKB = freeBytes / 1024.0;
    std::ostringstream filename;
    filename << "memory_stamp_" << cpuCycle << ".txt";

    std::ofstream file(filename.str());
    if (!file.is_open()) return;

    file << "Timestamp: " << makeTimestamp() << "\n";
    file << "Number of processes in memory: " << inMemoryCount << "\n";
    file << "Total external fragmentation in KB: " << std::fixed << std::setprecision(2) << freeKB << "\n\n";
    file << formatMemoryDump();
}

std::vector<Instruction> Scheduler::generateInstructions(int count, int nestDepth) {
    std::vector<Instruction> result;
    result.reserve(count);

    for (int i = 0; i < count; i++) {
        int roll = rand() % 7;
        Instruction ins;

        if (roll == 0 || roll == 1) {
            ins.type = InstructionType::PRINT;
            if (roll == 1) {
                ins.printHasVariable = true;
                ins.printVar = "x";
                ins.printPrefix = "Value of x: ";
            } else {
                ins.printHasVariable = false;
                ins.printPrefix = "Hello world from ";
            }
        } else if (roll == 2) {
            ins.type = InstructionType::DECLARE;
            ins.varName = "x";
            ins.value = (uint16_t)(rand() % 100);
        } else if (roll == 3) {
            ins.type = InstructionType::ADD;
            ins.varName = "x";
            ins.lhs.isLiteral = false; ins.lhs.var = "x";
            ins.rhs.isLiteral = true;  ins.rhs.literal = 1;
        } else if (roll == 4) {
            ins.type = InstructionType::SUBTRACT;
            ins.varName = "x";
            ins.lhs.isLiteral = false; ins.lhs.var = "x";
            ins.rhs.isLiteral = true;  ins.rhs.literal = 1;
        } else if (roll == 5) {
            ins.type = InstructionType::SLEEP;
            ins.sleepTicks = 1 + rand() % 5;
        } else {
            if (nestDepth < 3 && count > 3) {
                ins.type = InstructionType::FOR_LOOP;
                ins.repeats = 2 + rand() % 3;
                int bodyCount = 1 + rand() % 3;
                ins.body = generateInstructions(bodyCount, nestDepth + 1);
            } else {
                ins.type = InstructionType::PRINT;
                ins.printHasVariable = false;
                ins.printPrefix = "Hello world from ";
            }
        }

        result.push_back(std::move(ins));
    }

    return result;
}

std::string Scheduler::nowTimestamp() {
    return makeTimestamp();
}
