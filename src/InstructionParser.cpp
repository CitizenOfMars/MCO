#include "InstructionParser.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace {

constexpr int MAX_FOR_DEPTH = 3;

std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

bool isIdentifier(const std::string& s) {
    if (s.empty()) return false;
    if (!std::isalpha(static_cast<unsigned char>(s[0])) && s[0] != '_') return false;
    for (char c : s)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') return false;
    return true;
}

bool parseDecimal(const std::string& s, long& out) {
    if (s.empty()) return false;
    size_t i = 0;
    bool negative = false;
    if (s[0] == '-' || s[0] == '+') { negative = (s[0] == '-'); i = 1; }
    if (i >= s.size()) return false;
    long value = 0;
    for (; i < s.size(); i++) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
        value = value * 10 + (s[i] - '0');
        if (value > 100000000L) value = 100000000L;  // saturate; clamped by caller
    }
    out = negative ? -value : value;
    return true;
}

// Addresses are hexadecimal per the spec, with or without an 0x prefix.
bool parseHexAddress(const std::string& s, uint32_t& out) {
    std::string body = s;
    if (body.size() > 2 && body[0] == '0' && (body[1] == 'x' || body[1] == 'X'))
        body = body.substr(2);
    if (body.empty() || body.size() > 8) return false;
    uint32_t value = 0;
    for (char c : body) {
        int digit;
        if (std::isdigit(static_cast<unsigned char>(c))) digit = c - '0';
        else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
        else return false;
        value = value * 16 + static_cast<uint32_t>(digit);
    }
    out = value;
    return true;
}

uint16_t clampToUint16(long value) {
    if (value < 0) return 0;
    if (value > 65535) return 65535;
    return static_cast<uint16_t>(value);
}

// Removes one layer of parentheses when they wrap the whole remainder.
std::string stripOuterParens(const std::string& s) {
    std::string t = trim(s);
    if (t.size() < 2 || t.front() != '(' || t.back() != ')') return t;

    int depth = 0;
    bool inString = false;
    for (size_t i = 0; i < t.size(); i++) {
        char c = t[i];
        if (inString) {
            if (c == '\\' && i + 1 < t.size()) { i++; continue; }
            if (c == '"') inString = false;
            continue;
        }
        if (c == '"') { inString = true; continue; }
        if (c == '(') depth++;
        else if (c == ')') {
            depth--;
            // The opening paren closes before the end, so it wraps only part.
            if (depth == 0 && i != t.size() - 1) return t;
        }
    }
    return trim(t.substr(1, t.size() - 2));
}

// Reads a "..." literal starting at s[pos], handling \" and \\ escapes.
bool readStringLiteral(const std::string& s, size_t& pos, std::string& out) {
    if (pos >= s.size() || s[pos] != '"') return false;
    pos++;
    out.clear();
    while (pos < s.size()) {
        char c = s[pos];
        if (c == '\\' && pos + 1 < s.size()) {
            char next = s[pos + 1];
            if (next == '"' || next == '\\') { out.push_back(next); pos += 2; continue; }
        }
        if (c == '"') { pos++; return true; }
        out.push_back(c);
        pos++;
    }
    return false;  // unterminated
}

std::vector<std::string> tokenize(const std::string& s) {
    std::string normalized = s;
    for (char& c : normalized)
        if (c == ',') c = ' ';
    std::vector<std::string> tokens;
    std::istringstream ss(normalized);
    std::string tok;
    while (ss >> tok) tokens.push_back(tok);
    return tokens;
}

bool parseOperand(const std::string& token, Operand& out, std::string& error) {
    long value = 0;
    if (parseDecimal(token, value)) {
        out.isLiteral = true;
        out.literal = clampToUint16(value);
        return true;
    }
    if (isIdentifier(token)) {
        out.isLiteral = false;
        out.var = token;
        return true;
    }
    error = "bad operand '" + token + "'";
    return false;
}

bool parseStatement(const std::string& raw, Instruction& out, int depth,
                    std::string& error);

bool parseFor(const std::string& remainder, Instruction& out, int depth,
              std::string& error) {
    if (depth >= MAX_FOR_DEPTH) {
        error = "FOR nested deeper than " + std::to_string(MAX_FOR_DEPTH);
        return false;
    }

    std::string body = stripOuterParens(remainder);
    if (body.empty() || body.front() != '[') {
        error = "FOR expects a bracketed instruction list";
        return false;
    }

    int bracket = 0;
    size_t close = std::string::npos;
    bool inString = false;
    for (size_t i = 0; i < body.size(); i++) {
        char c = body[i];
        if (inString) {
            if (c == '\\' && i + 1 < body.size()) { i++; continue; }
            if (c == '"') inString = false;
            continue;
        }
        if (c == '"') { inString = true; continue; }
        if (c == '[') bracket++;
        else if (c == ']') {
            bracket--;
            if (bracket == 0) { close = i; break; }
        }
    }
    if (close == std::string::npos) {
        error = "FOR is missing a closing ']'";
        return false;
    }

    std::string inner = body.substr(1, close - 1);
    std::string tail = trim(body.substr(close + 1));
    if (!tail.empty() && tail.front() == ',') tail = trim(tail.substr(1));

    long repeats = 0;
    if (!parseDecimal(tail, repeats) || repeats < 1) {
        error = "FOR expects a positive repeat count";
        return false;
    }

    for (const auto& statement : InstructionParser::split(inner)) {
        Instruction child;
        if (!parseStatement(statement, child, depth + 1, error)) return false;
        out.body.push_back(std::move(child));
    }
    if (out.body.empty()) {
        error = "FOR body is empty";
        return false;
    }

    out.type = InstructionType::FOR_LOOP;
    out.repeats = static_cast<int>(repeats);
    return true;
}

bool parsePrint(const std::string& remainder, Instruction& out, std::string& error) {
    std::string body = stripOuterParens(remainder);
    if (body.empty()) {
        error = "PRINT expects an argument";
        return false;
    }

    out.type = InstructionType::PRINT;
    out.printAppendName = false;

    if (body.front() == '"') {
        size_t pos = 0;
        std::string literal;
        if (!readStringLiteral(body, pos, literal)) {
            error = "PRINT has an unterminated string literal";
            return false;
        }
        out.printPrefix = literal;

        std::string rest = trim(body.substr(pos));
        if (rest.empty()) {
            out.printHasVariable = false;
            return true;
        }
        if (rest.front() != '+') {
            error = "PRINT expects '+' between a string and a variable";
            return false;
        }
        rest = trim(rest.substr(1));
        if (!isIdentifier(rest)) {
            error = "PRINT expects a variable after '+'";
            return false;
        }
        out.printHasVariable = true;
        out.printVar = rest;
        return true;
    }

    if (!isIdentifier(body)) {
        error = "PRINT expects a string literal or a variable";
        return false;
    }
    out.printPrefix.clear();
    out.printHasVariable = true;
    out.printVar = body;
    return true;
}

bool parseStatement(const std::string& raw, Instruction& out, int depth,
                    std::string& error) {
    std::string statement = trim(raw);
    if (statement.empty()) {
        error = "empty instruction";
        return false;
    }

    size_t split = statement.find_first_of(" \t(");
    std::string keyword = upper(statement.substr(0, split));
    std::string remainder =
        (split == std::string::npos) ? "" : trim(statement.substr(split));

    if (keyword == "PRINT") return parsePrint(remainder, out, error);
    if (keyword == "FOR")   return parseFor(remainder, out, depth, error);

    std::vector<std::string> tokens = tokenize(stripOuterParens(remainder));

    if (keyword == "DECLARE") {
        long value = 0;
        if (tokens.size() != 2 || !isIdentifier(tokens[0]) ||
            !parseDecimal(tokens[1], value)) {
            error = "DECLARE expects <var> <value>";
            return false;
        }
        out.type = InstructionType::DECLARE;
        out.varName = tokens[0];
        out.value = clampToUint16(value);
        return true;
    }

    if (keyword == "ADD" || keyword == "SUBTRACT") {
        if (tokens.size() != 3 || !isIdentifier(tokens[0])) {
            error = keyword + " expects <dest> <op1> <op2>";
            return false;
        }
        out.type = (keyword == "ADD") ? InstructionType::ADD : InstructionType::SUBTRACT;
        out.varName = tokens[0];
        if (!parseOperand(tokens[1], out.lhs, error)) return false;
        if (!parseOperand(tokens[2], out.rhs, error)) return false;
        return true;
    }

    if (keyword == "SLEEP") {
        long ticks = 0;
        if (tokens.size() != 1 || !parseDecimal(tokens[0], ticks) || ticks < 0 ||
            ticks > 255) {
            error = "SLEEP expects a tick count in [0, 255]";
            return false;
        }
        out.type = InstructionType::SLEEP;
        out.sleepTicks = static_cast<uint8_t>(ticks);
        return true;
    }

    if (keyword == "READ") {
        uint32_t address = 0;
        if (tokens.size() != 2 || !isIdentifier(tokens[0]) ||
            !parseHexAddress(tokens[1], address)) {
            error = "READ expects <var> <hex address>";
            return false;
        }
        out.type = InstructionType::READ;
        out.varName = tokens[0];
        out.address = address;
        return true;
    }

    if (keyword == "WRITE") {
        uint32_t address = 0;
        if (tokens.size() != 2 || !parseHexAddress(tokens[0], address)) {
            error = "WRITE expects <hex address> <value or var>";
            return false;
        }
        out.type = InstructionType::WRITE;
        out.address = address;
        if (!parseOperand(tokens[1], out.lhs, error)) return false;
        return true;
    }

    error = "unknown instruction '" + keyword + "'";
    return false;
}

}  // namespace

namespace InstructionParser {

std::vector<std::string> split(const std::string& text) {
    std::vector<std::string> parts;
    std::string current;
    int depth = 0;
    bool inString = false;

    for (size_t i = 0; i < text.size(); i++) {
        char c = text[i];

        if (inString) {
            if (c == '\\' && i + 1 < text.size()) {
                current.push_back(c);
                current.push_back(text[++i]);
                continue;
            }
            if (c == '"') inString = false;
            current.push_back(c);
            continue;
        }

        if (c == '"') { inString = true; current.push_back(c); continue; }
        if (c == '(' || c == '[') depth++;
        if (c == ')' || c == ']') depth--;

        if (c == ';' && depth <= 0) {
            if (!trim(current).empty()) parts.push_back(trim(current));
            current.clear();
            continue;
        }
        current.push_back(c);
    }
    if (!trim(current).empty()) parts.push_back(trim(current));

    return parts;
}

bool parseProgram(const std::string& text, std::vector<Instruction>& out,
                  std::string& error) {
    for (const auto& statement : split(text)) {
        Instruction instr;
        if (!parseStatement(statement, instr, 0, error)) return false;
        out.push_back(std::move(instr));
    }
    if (out.empty()) {
        error = "no instructions";
        return false;
    }
    return true;
}

}  // namespace InstructionParser
