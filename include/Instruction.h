#pragma once
#include <cstdint>
#include <string>
#include <vector>

enum class InstructionType : uint8_t {
    PRINT,
    DECLARE,
    ADD,
    SUBTRACT,
    SLEEP,
    FOR_LOOP,
    READ,
    WRITE
};

// Operand for ADD/SUBTRACT/WRITE: either a variable name or a literal value
struct Operand {
    bool isLiteral = false;
    uint16_t literal = 0;
    std::string var;
};

struct Instruction {
    InstructionType type = InstructionType::PRINT;

    // PRINT
    std::string printPrefix;
    bool printHasVariable = false;
    bool printAppendName  = false;  // scheduler-generated "Hello world from <name>!"
    std::string printVar;

    // DECLARE
    std::string varName;    // shared: declareVar / resultVar / READ destination
    uint16_t value = 0;     // shared: declareValue

    // ADD / SUBTRACT (lhs, rhs); WRITE uses lhs as its source operand
    Operand lhs, rhs;

    // READ / WRITE target, a hexadecimal address in the process's own space
    uint32_t address = 0;

    // SLEEP
    uint8_t sleepTicks = 0;

    // FOR_LOOP
    std::vector<Instruction> body;
    int repeats = 0;
};
