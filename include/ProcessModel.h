#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "IMemoryAllocator.h"
#include "Instruction.h"

class Process {
public:
    // The symbol-table segment is a fixed 64 bytes at the base of the process's
    // address space, holding at most 32 uint16 variables. Once it is full,
    // further variable-declaring instructions are silently ignored.
    static constexpr uint32_t SYMBOL_TABLE_BASE  = 0;
    static constexpr uint32_t SYMBOL_TABLE_BYTES = 64;
    static constexpr int      MAX_VARIABLES      = 32;

    std::string name;
    int id;
    std::string createdAt;       // human-readable timestamp
    int totalInstructions;
    int coreId = -1;             // -1 = not on any core
    bool finished = false;

    // Set when the process referenced memory outside its dedicated space.
    bool        violated = false;
    uint32_t    violationAddress = 0;
    std::string violationTime;   // HH:MM:SS

    size_t memSize = 0;          // this process's dedicated memory, in bytes

    std::vector<std::string> logs;
    int executedInstructions = 0;

    Process(const std::string& name, int id, const std::string& timestamp,
            std::vector<Instruction> instructions, size_t memSize);

    // Advances the process by one CPU tick. A tick spent servicing a page fault
    // does not advance the instruction pointer: the instruction is restarted,
    // and keeps being restarted until every page it needs is valid.
    void executeNextInstruction(int core, IMemoryAllocator& mem);

    bool hasFinished() const;
    int  getCurrentLine() const;
    int  variableCount() const { return nextSlot; }

    static int countInstructions(const std::vector<Instruction>& instrs);

private:
    struct Frame {
        const std::vector<Instruction>* body;
        int index;
        int remainingRepeats;
    };

    enum class Step    { OK, FAULT, VIOLATION };
    enum class Outcome { COMPLETED, FAULTED, VIOLATION };

    std::vector<Instruction> instructions;
    std::vector<Frame> callStack;

    // name -> slot in the symbol-table segment; slot n lives at vaddr 2n.
    std::unordered_map<std::string, int> varSlot;
    int nextSlot = 0;
    int sleepTicksLeft = 0;

    // Resumable state for the instruction currently being attempted. Operand
    // values already fetched are cached here, so a restart after a page fault
    // never needs two pages resident at once — which is what keeps even a
    // one-frame configuration making forward progress.
    struct ExecState {
        int phase = 0;      // which operand/step of the instruction
        int bytePhase = 0;  // which byte of the uint16 currently in flight
        uint16_t partial = 0;
        uint16_t v0 = 0, v1 = 0;
    } exec;

    Outcome tryExecute(const Instruction& instr, int core, IMemoryAllocator& mem);

    // Each of these may return FAULT, in which case the caller gives up the
    // tick and resumes at exactly the same byte on the next one.
    Step fetchWord(IMemoryAllocator& mem, uint32_t addr, uint16_t& out);
    Step storeWord(IMemoryAllocator& mem, uint32_t addr, uint16_t value);
    Step readVariable(IMemoryAllocator& mem, const std::string& var, uint16_t& out);
    Step resolveOperand(IMemoryAllocator& mem, const Operand& op, uint16_t& out);

    bool     hasVariable(const std::string& var) const;
    uint32_t variableAddress(const std::string& var) const;
    bool     ensureVariable(const std::string& var);  // false = symbol table full

    void recordViolation(uint32_t addr);
    void resetExecState();

    static uint16_t clampUint16(long value);
    std::string describeOperand(const Operand& op, uint16_t value) const;
};
