#pragma once
#include <string>
#include <vector>
#include <cstdint>

enum class InstructionType : uint8_t {
    PRINT,
    DECLARE,
    ADD,
    SUBTRACT,
    SLEEP,
    FOR_LOOP
};

// Operand for ADD/SUBTRACT: either a variable name or a literal value
struct Operand {
    bool isLiteral = false;
    uint16_t literal = 0;
    std::string var;
};

struct Instruction {
    InstructionType type;

    // PRINT
    std::string printPrefix;
    bool printHasVariable = false;
    std::string printVar;

    // DECLARE
    std::string varName;    // shared: declareVar / resultVar
    uint16_t value = 0;     // shared: declareValue

    // ADD / SUBTRACT
    Operand lhs, rhs;

    // SLEEP
    uint8_t sleepTicks = 0;

    // FOR_LOOP
    std::vector<Instruction> body;
    int repeats = 0;
};
