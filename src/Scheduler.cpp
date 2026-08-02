#include "Scheduler.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <sstream>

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
      mem(std::make_unique<MemoryManager>(static_cast<size_t>(cfg.maxOverallMem),
                                          static_cast<size_t>(cfg.memPerFrame))),
      coreSlots(cfg.numCpu, nullptr),
      coreQuantumTicks(cfg.numCpu, 0),
      coreDelayCounter(cfg.numCpu, 0) {}

Scheduler::~Scheduler() { stop(); }

void Scheduler::start() {
    running = true;
    tickThread = std::thread(&Scheduler::tickLoop, this);
}

void Scheduler::stop() {
    running = false;
    if (tickThread.joinable()) tickThread.join();
}

void Scheduler::startGenerating() { generating = true; }
void Scheduler::stopGenerating()  { generating = false; }

// ── process creation ─────────────────────────────────────────────────────────

std::shared_ptr<Process> Scheduler::createProcess(const std::string& name,
                                                  size_t memSize) {
    std::lock_guard<std::mutex> lock(mtx);
    for (const auto& p : allProcesses)
        if (p->name == name) return nullptr;

    auto proc = makeProcess(name, memSize, generateInstructions(
        static_cast<int>(cfg.minIns + rand() % (cfg.maxIns - cfg.minIns + 1)), memSize));
    allProcesses.push_back(proc);
    readyQueue.push_back(proc);
    return proc;
}

std::shared_ptr<Process> Scheduler::createProcess(const std::string& name,
                                                  size_t memSize,
                                                  std::vector<Instruction> instructions) {
    std::lock_guard<std::mutex> lock(mtx);
    for (const auto& p : allProcesses)
        if (p->name == name) return nullptr;

    auto proc = makeProcess(name, memSize, std::move(instructions));
    allProcesses.push_back(proc);
    readyQueue.push_back(proc);
    return proc;
}

bool Scheduler::hasProcess(const std::string& name) {
    std::lock_guard<std::mutex> lock(mtx);
    for (const auto& p : allProcesses)
        if (p->name == name) return true;
    return false;
}

size_t Scheduler::rollMemorySize() {
    // Rolls uniformly among the powers of two in
    // [min-mem-per-proc, max-mem-per-proc], so a generated process obeys the
    // same power-of-two rule that `screen -s` enforces on the user.
    std::vector<long long> choices;
    for (long long m = cfg.minMemPerProc; m <= cfg.maxMemPerProc && m <= Config::MEM_MAX;
         m *= 2) {
        choices.push_back(m);
    }
    if (choices.empty()) return static_cast<size_t>(cfg.minMemPerProc);
    return static_cast<size_t>(choices[rand() % choices.size()]);
}

// Caller must hold mtx.
std::shared_ptr<Process> Scheduler::makeProcess(const std::string& name, size_t memSize,
                                                std::vector<Instruction> instructions) {
    int pid = nextProcessId++;
    auto proc = std::make_shared<Process>(name, pid, makeTimestamp(),
                                          std::move(instructions), memSize);
    // Registers the address space only. Demand paging commits no frame here:
    // pages arrive when the process references them on a CPU worker.
    mem->admit(pid, name, memSize);
    return proc;
}

std::shared_ptr<Process> Scheduler::makeRandomProcess(const std::string& name) {
    size_t memSize = rollMemorySize();
    int count = static_cast<int>(cfg.minIns + rand() % (cfg.maxIns - cfg.minIns + 1));
    return makeProcess(name, memSize, generateInstructions(count, memSize));
}

// ── tick loop ────────────────────────────────────────────────────────────────

void Scheduler::tickLoop() {
    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));

        std::lock_guard<std::mutex> lock(mtx);
        cpuCycle++;

        if (generating && cfg.batchProcessFreq > 0 &&
            (cpuCycle % cfg.batchProcessFreq == 0)) {
            std::ostringstream name;
            name << "p" << std::setw(2) << std::setfill('0') << nextProcessNumber++;
            auto proc = makeRandomProcess(name.str());
            allProcesses.push_back(proc);
            readyQueue.push_back(proc);
        }

        for (int i = 0; i < cfg.numCpu; i++) {
            auto& proc = coreSlots[i];
            if (!proc) {
                idleTicks++;
                continue;
            }

            // The core is occupied, whether it executes, busy-waits on
            // delay-per-exec, or services a page fault.
            activeTicks++;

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
                // Memory allocation and page-fault handling happen here and
                // nowhere else, i.e. only while the process holds a CPU worker.
                proc->executeNextInstruction(i, *mem);
                coreQuantumTicks[i]++;
            }

            if (proc->hasFinished()) {
                mem->release(proc->id);  // frames and backing-store pages go back
                proc->coreId = -1;
                proc = nullptr;
                continue;
            }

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
            if (!coreSlots[i] && !readyQueue.empty()) {
                coreSlots[i] = readyQueue.front();
                readyQueue.pop_front();
                coreSlots[i]->coreId = i;
                coreQuantumTicks[i] = 0;
                coreDelayCounter[i] = 0;
            }
        }

        mem->store().flushIfDue();
    }
}

// ── snapshots ────────────────────────────────────────────────────────────────

Scheduler::ProcInfo Scheduler::describe(const std::shared_ptr<Process>& p) const {
    ProcInfo info;
    info.id               = p->id;
    info.name             = p->name;
    info.createdAt        = p->createdAt;
    info.coreId           = p->coreId;
    info.currentLine      = p->getCurrentLine();
    info.totalLines       = p->totalInstructions;
    info.finished         = p->hasFinished();
    info.violated         = p->violated;
    info.violationTime    = p->violationTime;
    info.violationAddress = p->violationAddress;
    info.memSize          = p->memSize;
    info.residentBytes    = mem->residentBytes(p->id);
    info.variableCount    = p->variableCount();
    return info;
}

Scheduler::Snapshot Scheduler::getSnapshot() {
    std::lock_guard<std::mutex> lock(mtx);

    Snapshot s;
    s.cpuCycle    = cpuCycle;
    s.numCores    = cfg.numCpu;
    s.totalMemory = mem->totalBytes();
    s.usedMemory  = mem->usedBytes();
    s.freeMemory  = mem->freeBytes();
    s.frameSize   = mem->frameSize();
    s.frameCount  = mem->frameCount();
    s.idleTicks   = idleTicks;
    s.activeTicks = activeTicks;
    s.pagedIn     = mem->pagedIn();
    s.pagedOut    = mem->pagedOut();

    for (int i = 0; i < cfg.numCpu; i++)
        if (coreSlots[i]) s.busyCores++;

    s.procs.reserve(allProcesses.size());
    for (const auto& p : allProcesses) s.procs.push_back(describe(p));

    return s;
}

bool Scheduler::getProcessDetail(const std::string& name, ProcInfo& info,
                                 std::vector<std::string>& logs) {
    std::lock_guard<std::mutex> lock(mtx);
    for (const auto& p : allProcesses) {
        if (p->name != name) continue;
        info = describe(p);
        logs = p->logs;
        return true;
    }
    return false;
}

void Scheduler::flushBackingStore() {
    std::lock_guard<std::mutex> lock(mtx);
    mem->store().flushNow();
}

// ── random instruction generation ────────────────────────────────────────────

std::vector<Instruction> Scheduler::generateInstructions(int count, size_t memSize,
                                                         int nestDepth) {
    std::vector<Instruction> result;
    if (count < 0) count = 0;
    result.reserve(count);

    // Data region begins just past the 64-byte symbol-table segment. A process
    // sized down to the segment itself has nowhere to READ/WRITE, so it gets
    // none of those instructions rather than a guaranteed access violation.
    const uint32_t dataBase = Process::SYMBOL_TABLE_BYTES;
    const bool hasDataRegion = memSize >= dataBase + 2;
    const uint32_t dataSlots =
        hasDataRegion ? static_cast<uint32_t>((memSize - dataBase) / 2) : 0;

    auto randomVar = [] {
        // A pool wider than the 32-slot symbol table, so long processes exercise
        // the "table full, ignore the declaration" path.
        return "v" + std::to_string(rand() % 36);
    };
    auto randomAddress = [&] {
        return dataBase + 2 * (static_cast<uint32_t>(rand()) % dataSlots);
    };

    for (int i = 0; i < count; i++) {
        Instruction ins;
        int roll = rand() % 9;
        if (!hasDataRegion && (roll == 6 || roll == 7)) roll = 2;  // no READ/WRITE

        switch (roll) {
        case 0:
            ins.type = InstructionType::PRINT;
            ins.printHasVariable = false;
            ins.printAppendName = true;
            ins.printPrefix = "Hello world from ";
            break;
        case 1:
            ins.type = InstructionType::PRINT;
            ins.printHasVariable = true;
            ins.printVar = randomVar();
            ins.printPrefix = "Value of " + ins.printVar + ": ";
            break;
        case 2:
            ins.type = InstructionType::DECLARE;
            ins.varName = randomVar();
            ins.value = static_cast<uint16_t>(rand() % 100);
            break;
        case 3:
            ins.type = InstructionType::ADD;
            ins.varName = randomVar();
            ins.lhs.isLiteral = false; ins.lhs.var = randomVar();
            ins.rhs.isLiteral = true;  ins.rhs.literal = static_cast<uint16_t>(rand() % 10);
            break;
        case 4:
            ins.type = InstructionType::SUBTRACT;
            ins.varName = randomVar();
            ins.lhs.isLiteral = false; ins.lhs.var = randomVar();
            ins.rhs.isLiteral = true;  ins.rhs.literal = static_cast<uint16_t>(rand() % 10);
            break;
        case 5:
            ins.type = InstructionType::SLEEP;
            ins.sleepTicks = static_cast<uint8_t>(1 + rand() % 5);
            break;
        case 6:
            ins.type = InstructionType::READ;
            ins.varName = randomVar();
            ins.address = randomAddress();
            break;
        case 7:
            ins.type = InstructionType::WRITE;
            ins.address = randomAddress();
            ins.lhs.isLiteral = true;
            ins.lhs.literal = static_cast<uint16_t>(rand() % 65536);
            break;
        default:
            if (nestDepth < 3 && count > 3) {
                ins.type = InstructionType::FOR_LOOP;
                ins.repeats = 2 + rand() % 3;
                int bodyCount = 1 + rand() % 3;
                ins.body = generateInstructions(bodyCount, memSize, nestDepth + 1);
            } else {
                ins.type = InstructionType::PRINT;
                ins.printHasVariable = false;
                ins.printAppendName = true;
                ins.printPrefix = "Hello world from ";
            }
            break;
        }

        result.push_back(std::move(ins));
    }

    return result;
}

std::string Scheduler::nowTimestamp() { return makeTimestamp(); }
