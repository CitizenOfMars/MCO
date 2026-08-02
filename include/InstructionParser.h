#pragma once
#include <string>
#include <vector>

#include "Instruction.h"

// Parses the instruction string supplied to `screen -c`.
//
// Accepts both the bare form used in the spec's examples (`READ varC 0x500`)
// and the parenthesised form used in its prose (`READ(varC, 0x500)`), and
// tolerates the inner quotes of a PRINT literal being escaped or not.
namespace InstructionParser {

// Splits a semicolon-separated program into top-level statements. Semicolons
// inside brackets, parentheses or a string literal do not separate.
std::vector<std::string> split(const std::string& text);

// Parses every statement. Returns false and fills `error` on the first problem.
bool parseProgram(const std::string& text, std::vector<Instruction>& out,
                  std::string& error);

}  // namespace InstructionParser
