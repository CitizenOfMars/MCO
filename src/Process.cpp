#include "ProcessModel.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace {

std::tm localNow() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

std::string nowTimestamp() {
    std::tm tm = localNow();
    std::ostringstream ss;
    ss << std::put_time(&tm, "(%m/%d/%Y %I:%M:%S%p)");
    return ss.str();
}

std::string nowClock() {
    std::tm tm = localNow();
    std::ostringstream ss;
    ss << std::put_time(&tm, "%H:%M:%S");
    return ss.str();
}

std::string hexAddress(uint32_t addr) {
    std::ostringstream ss;
    ss << "0x" << std::hex << std::uppercase << addr;
    return ss.str();
}

}  // namespace

int Process::countInstructions(const std::vector<Instruction>& instrs) {
    int count = 0;
    for (const auto& ins : instrs) {
        if (ins.type == InstructionType::FOR_LOOP)
            count += ins.repeats * countInstructions(ins.body);
        else
            count++;
    }
    return count;
}

Process::Process(const std::string& name, int id, const std::string& ts,
                 std::vector<Instruction> instrs, size_t memSize)
    : name(name), id(id), createdAt(ts), memSize(memSize),
      instructions(std::move(instrs)) {
    totalInstructions = countInstructions(instructions);
    callStack.push_back({&instructions, 0, 1});
}

bool Process::hasFinished() const { return finished; }
int  Process::getCurrentLine() const { return executedInstructions; }

uint16_t Process::clampUint16(long value) {
    if (value < 0) return 0;
    if (value > 65535) return 65535;
    return static_cast<uint16_t>(value);
}

void Process::resetExecState() { exec = ExecState{}; }

void Process::recordViolation(uint32_t addr) {
    violated = true;
    violationAddress = addr;
    violationTime = nowClock();
}

// ── symbol table ─────────────────────────────────────────────────────────────

bool Process::hasVariable(const std::string& var) const {
    return varSlot.find(var) != varSlot.end();
}

uint32_t Process::variableAddress(const std::string& var) const {
    auto it = varSlot.find(var);
    if (it == varSlot.end()) return SYMBOL_TABLE_BASE;
    return SYMBOL_TABLE_BASE + static_cast<uint32_t>(it->second) * 2;
}

// Assigns a symbol-table slot on first use. Returns false once all 32 slots are
// taken, which is the signal to ignore the declaring instruction entirely.
bool Process::ensureVariable(const std::string& var) {
    if (hasVariable(var)) return true;
    if (nextSlot >= MAX_VARIABLES) return false;
    varSlot[var] = nextSlot++;
    return true;
}

// ── emulated memory access ───────────────────────────────────────────────────

Process::Step Process::fetchWord(IMemoryAllocator& mem, uint32_t addr, uint16_t& out) {
    while (exec.bytePhase < 2) {
        uint32_t byteAddr = addr + static_cast<uint32_t>(exec.bytePhase);
        MemStatus status = mem.touch(id, byteAddr);
        if (status == MemStatus::VIOLATION) { recordViolation(addr); return Step::VIOLATION; }
        if (status == MemStatus::FAULT) return Step::FAULT;

        exec.partial |= static_cast<uint16_t>(mem.readByte(id, byteAddr))
                        << (8 * exec.bytePhase);
        exec.bytePhase++;
    }
    out = exec.partial;
    exec.partial = 0;
    exec.bytePhase = 0;
    return Step::OK;
}

Process::Step Process::storeWord(IMemoryAllocator& mem, uint32_t addr, uint16_t value) {
    while (exec.bytePhase < 2) {
        uint32_t byteAddr = addr + static_cast<uint32_t>(exec.bytePhase);
        MemStatus status = mem.touch(id, byteAddr);
        if (status == MemStatus::VIOLATION) { recordViolation(addr); return Step::VIOLATION; }
        if (status == MemStatus::FAULT) return Step::FAULT;

        mem.writeByte(id, byteAddr,
                      static_cast<uint8_t>((value >> (8 * exec.bytePhase)) & 0xFF));
        exec.bytePhase++;
    }
    exec.bytePhase = 0;
    return Step::OK;
}

// An undeclared variable reads as 0 and touches no memory, so referencing one
// can neither fault nor consume a symbol-table slot.
Process::Step Process::readVariable(IMemoryAllocator& mem, const std::string& var,
                                    uint16_t& out) {
    if (!hasVariable(var)) { out = 0; return Step::OK; }
    return fetchWord(mem, variableAddress(var), out);
}

Process::Step Process::resolveOperand(IMemoryAllocator& mem, const Operand& op,
                                      uint16_t& out) {
    if (op.isLiteral) { out = op.literal; return Step::OK; }
    return readVariable(mem, op.var, out);
}

std::string Process::describeOperand(const Operand& op, uint16_t value) const {
    if (op.isLiteral) return std::to_string(op.literal);
    return op.var + "(" + std::to_string(value) + ")";
}

// ── instruction execution ────────────────────────────────────────────────────

Process::Outcome Process::tryExecute(const Instruction& instr, int core,
                                     IMemoryAllocator& mem) {
    std::ostringstream msg;
    msg << nowTimestamp() << " Core:" << core << " ";

    switch (instr.type) {

    case InstructionType::PRINT: {
        if (instr.printHasVariable) {
            if (exec.phase == 0) {
                uint16_t v = 0;
                Step s = readVariable(mem, instr.printVar, v);
                if (s == Step::FAULT) return Outcome::FAULTED;
                if (s == Step::VIOLATION) return Outcome::VIOLATION;
                exec.v0 = v;
                exec.phase = 1;
            }
            msg << "\"" << instr.printPrefix << exec.v0 << "\"";
        } else if (instr.printAppendName) {
            msg << "\"" << instr.printPrefix << name << "!\"";
        } else {
            msg << "\"" << instr.printPrefix << "\"";
        }
        logs.push_back(msg.str());
        break;
    }

    case InstructionType::DECLARE: {
        // Symbol table full: the declaration is ignored rather than erroring.
        if (!ensureVariable(instr.varName)) break;

        Step s = storeWord(mem, variableAddress(instr.varName), instr.value);
        if (s == Step::FAULT) return Outcome::FAULTED;
        if (s == Step::VIOLATION) return Outcome::VIOLATION;

        msg << "DECLARE " << instr.varName << " = " << instr.value;
        logs.push_back(msg.str());
        break;
    }

    case InstructionType::ADD:
    case InstructionType::SUBTRACT: {
        if (exec.phase == 0) {
            uint16_t v = 0;
            Step s = resolveOperand(mem, instr.lhs, v);
            if (s == Step::FAULT) return Outcome::FAULTED;
            if (s == Step::VIOLATION) return Outcome::VIOLATION;
            exec.v0 = v;
            exec.phase = 1;
        }
        if (exec.phase == 1) {
            uint16_t v = 0;
            Step s = resolveOperand(mem, instr.rhs, v);
            if (s == Step::FAULT) return Outcome::FAULTED;
            if (s == Step::VIOLATION) return Outcome::VIOLATION;
            exec.v1 = v;
            exec.phase = 2;
        }

        bool isAdd = (instr.type == InstructionType::ADD);
        long raw = isAdd ? static_cast<long>(exec.v0) + static_cast<long>(exec.v1)
                         : static_cast<long>(exec.v0) - static_cast<long>(exec.v1);
        uint16_t result = clampUint16(raw);

        if (!ensureVariable(instr.varName)) break;

        Step s = storeWord(mem, variableAddress(instr.varName), result);
        if (s == Step::FAULT) return Outcome::FAULTED;
        if (s == Step::VIOLATION) return Outcome::VIOLATION;

        msg << (isAdd ? "ADD " : "SUBTRACT ") << instr.varName << " = "
            << describeOperand(instr.lhs, exec.v0) << (isAdd ? " + " : " - ")
            << describeOperand(instr.rhs, exec.v1) << " -> " << result;
        logs.push_back(msg.str());
        break;
    }

    case InstructionType::READ: {
        if (exec.phase == 0) {
            uint16_t v = 0;
            Step s = fetchWord(mem, instr.address, v);
            if (s == Step::FAULT) return Outcome::FAULTED;
            if (s == Step::VIOLATION) return Outcome::VIOLATION;
            exec.v0 = v;
            exec.phase = 1;
        }

        if (!ensureVariable(instr.varName)) break;

        Step s = storeWord(mem, variableAddress(instr.varName), exec.v0);
        if (s == Step::FAULT) return Outcome::FAULTED;
        if (s == Step::VIOLATION) return Outcome::VIOLATION;

        msg << "READ " << instr.varName << " <- [" << hexAddress(instr.address)
            << "] = " << exec.v0;
        logs.push_back(msg.str());
        break;
    }

    case InstructionType::WRITE: {
        if (exec.phase == 0) {
            uint16_t v = 0;
            Step s = resolveOperand(mem, instr.lhs, v);
            if (s == Step::FAULT) return Outcome::FAULTED;
            if (s == Step::VIOLATION) return Outcome::VIOLATION;
            exec.v0 = v;
            exec.phase = 1;
        }

        Step s = storeWord(mem, instr.address, exec.v0);
        if (s == Step::FAULT) return Outcome::FAULTED;
        if (s == Step::VIOLATION) return Outcome::VIOLATION;

        msg << "WRITE [" << hexAddress(instr.address) << "] <- "
            << describeOperand(instr.lhs, exec.v0);
        logs.push_back(msg.str());
        break;
    }

    case InstructionType::SLEEP: {
        sleepTicksLeft = instr.sleepTicks;
        msg << "SLEEP " << static_cast<int>(instr.sleepTicks) << " tick(s)";
        logs.push_back(msg.str());
        break;
    }

    case InstructionType::FOR_LOOP:
        // Handled by executeNextInstruction, which pushes the body onto the
        // call stack rather than dispatching here.
        break;
    }

    resetExecState();
    return Outcome::COMPLETED;
}

void Process::executeNextInstruction(int core, IMemoryAllocator& mem) {
    if (finished) return;

    if (sleepTicksLeft > 0) {
        sleepTicksLeft--;
        return;
    }

    // Bounds a pathological nest of empty FOR loops; normal programs leave the
    // loop through one of the returns below on their first pass.
    int guard = 0;

    while (!callStack.empty()) {
        if (++guard > 100000) break;

        Frame& frame = callStack.back();

        if (frame.index < static_cast<int>(frame.body->size())) {
            const Instruction& instr = (*frame.body)[frame.index];

            if (instr.type == InstructionType::FOR_LOOP) {
                frame.index++;  // steps past the loop header before it is invalidated
                if (instr.repeats > 0 && !instr.body.empty())
                    callStack.push_back({&instr.body, 0, instr.repeats});
                continue;       // entering a loop costs no tick
            }

            Outcome outcome = tryExecute(instr, core, mem);

            if (outcome == Outcome::FAULTED) {
                // The tick is spent servicing the fault. The instruction pointer
                // stays put, so the instruction restarts on the next tick.
                return;
            }
            if (outcome == Outcome::VIOLATION) {
                finished = true;  // shuts down immediately, like a real segfault
                coreId = -1;
                return;
            }

            frame.index++;
            executedInstructions++;
            return;
        }

        frame.remainingRepeats--;
        if (frame.remainingRepeats > 0)
            frame.index = 0;
        else
            callStack.pop_back();
    }

    finished = true;
}
