#include "Scheduler.h"
#include <chrono>
#include <ctime>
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
      coreDelayCounter(cfg.numCpu, 0)
{}

Scheduler::~Scheduler() {
    stop();
}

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
    return s;
}

// ── tick loop ────────────────────────────────────────────────────────────────

void Scheduler::tickLoop() {
    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));

        std::lock_guard<std::mutex> lock(mtx);
        cpuCycle++;

        // Generate new process
        if (generating && (cpuCycle % cfg.batchProcessFreq == 0)) {
            std::ostringstream name;
            name << "p" << std::setw(2) << std::setfill('0') << nextProcessNumber++;
            auto proc = makeProcess(name.str());
            allProcesses.push_back(proc);
            readyQueue.push_back(proc);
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
            if (!coreSlots[i] && !readyQueue.empty()) {
                coreSlots[i] = readyQueue.front();
                readyQueue.pop_front();
                coreSlots[i]->coreId = i;
                coreQuantumTicks[i] = 0;
                coreDelayCounter[i] = 0;
            }
        }
    }
}

// ── helpers ──────────────────────────────────────────────────────────────────

std::shared_ptr<Process> Scheduler::makeProcess(const std::string& name) {
    int count = cfg.minIns + rand() % (cfg.maxIns - cfg.minIns + 1);
    auto instrs = generateInstructions(count, 0);
    auto proc = std::make_shared<Process>(name, nextProcessId++, makeTimestamp(), std::move(instrs));
    return proc;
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
