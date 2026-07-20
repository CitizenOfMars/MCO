#include "Process.h"
#include <sstream>
#include <chrono>
#include <ctime>
#include <iomanip>

static std::string nowTimestamp() {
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
                 std::vector<Instruction> instrs)
    : name(name), id(id), createdAt(ts), instructions(std::move(instrs))
{
    totalInstructions = countInstructions(instructions);
    callStack.push_back({&instructions, 0, 1});
}

bool Process::hasFinished() const { return finished; }
int  Process::getCurrentLine() const { return executedInstructions; }

uint16_t Process::resolveVar(const std::string& var) {
    auto it = variables.find(var);
    return (it != variables.end()) ? it->second : 0;
}

uint16_t Process::clampUint16(int val) {
    if (val < 0) return 0;
    if (val > 65535) return 65535;
    return (uint16_t)val;
}

void Process::executeInstruction(const Instruction& instr, int core) {
    auto formatOperand = [&](const Operand& op) -> std::string {
        if (op.isLiteral)
            return std::to_string(op.literal);
        return op.var + "(" + std::to_string(resolveVar(op.var)) + ")";
    };

    std::string ts = nowTimestamp();
    std::ostringstream msg;
    msg << ts << " Core:" << core << " ";

    switch (instr.type) {
    case InstructionType::PRINT: {
        msg << "\"";
        if (instr.printHasVariable) {
            uint16_t value = resolveVar(instr.printVar);
            msg << instr.printPrefix << value;
        } else if (!instr.printPrefix.empty()) {
            msg << instr.printPrefix << name << "!";
        } else {
            msg << "Hello world from " << name << "!";
        }
        msg << "\"";
        logs.push_back(msg.str());
        break;
    }
    case InstructionType::DECLARE: {
        variables[instr.varName] = instr.value;
        msg << "DECLARE " << instr.varName << " = " << instr.value;
        logs.push_back(msg.str());
        break;
    }
    case InstructionType::ADD: {
    uint16_t lhsValue = instr.lhs.isLiteral ? instr.lhs.literal : resolveVar(instr.lhs.var);
    uint16_t rhsValue = instr.rhs.isLiteral ? instr.rhs.literal : resolveVar(instr.rhs.var);
    uint16_t result = clampUint16((int)lhsValue + (int)rhsValue);

    variables[instr.varName] = result;

    std::string lhsText = instr.lhs.isLiteral
        ? std::to_string(instr.lhs.literal)
        : instr.lhs.var + "(" + std::to_string(lhsValue) + ")";
    std::string rhsText = instr.rhs.isLiteral
        ? std::to_string(instr.rhs.literal)
        : instr.rhs.var + "(" + std::to_string(rhsValue) + ")";

    msg << "ADD " << instr.varName << " = "
        << lhsText << " + " << rhsText << " -> " << result;
    logs.push_back(msg.str());
    break;
    }
    case InstructionType::SUBTRACT: {
    uint16_t lhsValue = instr.lhs.isLiteral ? instr.lhs.literal : resolveVar(instr.lhs.var);
    uint16_t rhsValue = instr.rhs.isLiteral ? instr.rhs.literal : resolveVar(instr.rhs.var);
    uint16_t result = clampUint16((int)lhsValue - (int)rhsValue);

    variables[instr.varName] = result;

    std::string lhsText = instr.lhs.isLiteral
        ? std::to_string(instr.lhs.literal)
        : instr.lhs.var + "(" + std::to_string(lhsValue) + ")";
    std::string rhsText = instr.rhs.isLiteral
        ? std::to_string(instr.rhs.literal)
        : instr.rhs.var + "(" + std::to_string(rhsValue) + ")";

    msg << "SUBTRACT " << instr.varName << " = "
        << lhsText << " - " << rhsText << " -> " << result;
    logs.push_back(msg.str());
    break;
    }
    case InstructionType::SLEEP: {
        sleepTicksLeft = instr.sleepTicks;
        break;
    }
    case InstructionType::FOR_LOOP:
        break; // frames are pushed in executeNextInstruction
    }
}

void Process::executeNextInstruction(int core) {
    if (finished) return;

    if (sleepTicksLeft > 0) {
        sleepTicksLeft--;
        return;
    }

    while (!callStack.empty()) {
        Frame& frame = callStack.back();

        if (frame.index < (int)frame.body->size()) {
            const Instruction& instr = (*frame.body)[frame.index];
            frame.index++;

            if (instr.type == InstructionType::FOR_LOOP) {
                // Loop markers aren't counted by countInstructions, so enter
                // the body without consuming this tick's instruction slot.
                if (instr.repeats > 0 && !instr.body.empty())
                    callStack.push_back({&instr.body, 0, instr.repeats});
                continue;
            }

            executeInstruction(instr, core);
            executedInstructions++;
            return;
        } else {
            frame.remainingRepeats--;
            if (frame.remainingRepeats > 0)
                frame.index = 0;
            else
                callStack.pop_back();
        }
    }

    finished = true;
}
