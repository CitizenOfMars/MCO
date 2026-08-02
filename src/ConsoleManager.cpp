#include "ConsoleManager.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <vector>

#include "InstructionParser.h"

namespace {

std::string hexAddress(uint32_t addr) {
    std::ostringstream ss;
    ss << "0x" << std::hex << std::uppercase << addr;
    return ss.str();
}

// The instruction string reaches us as raw console text, so the inner quotes of
// a PRINT literal may still carry the backslashes the spec writes them with.
// Collapsing them here means the parser only ever sees plain quotes.
std::string unescapeQuotes(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 1 < s.size() && (s[i + 1] == '"' || s[i + 1] == '\\')) {
            out.push_back(s[++i]);
            continue;
        }
        out.push_back(s[i]);
    }
    return out;
}

}  // namespace

ConsoleManager::ConsoleManager() {}

// ── ASCII header ─────────────────────────────────────────────────────────────
void ConsoleManager::printHeader() {
    clearScreen();
    std::cout << R"(
  ____  ____      U  ___ u  ____   U _____ u ____      __   __
U /"___|/ __"| u   \/"_ \/U|  _"\ u\| ___"|// __"| u   \ \ / /
\| | u <\___ \/    | | | |\| |_) |/ |  _|" <\___ \/     \ V /
 | |/__ u___) |.-,_| |_| | |  __/   | |___  u___) |    U_|"|_u
  \____||____/>>\_)-\___/  |_|      |_____| |____/>>     |_|
 _// \\  )(  (__)   \\    ||>>_    <<   >>  )(  (__).-,//|(_
(__)(__)(__)        (__)  (__)__)  (__) (__)(__)     \_) (__)
--------------------------------------
Welcome to CSOPESY Emulator!

Developers: Chan-Galan-Ganayo-Reyes
Group 4

--------------------------------------
)";
}

void ConsoleManager::printPrompt() {
    std::cout << "root:\\> ";
}

void ConsoleManager::clearScreen() {
#ifdef _WIN32
    std::system("cls");
#else
    std::cout << "\x1B[2J\x1B[H";
#endif
}

// ── main loop ─────────────────────────────────────────────────────────────────
void ConsoleManager::run() {
    printHeader();
    std::string line;
    while (true) {
        printPrompt();
        if (!std::getline(std::cin, line)) break;

        // trim trailing whitespace
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.pop_back();

        if (line.empty()) continue;

        if (state == State::PROCESS_SCREEN)
            handleProcessScreen(line);
        else
            handleMainMenu(line);
    }
}

// ── main menu ─────────────────────────────────────────────────────────────────
void ConsoleManager::handleMainMenu(const std::string& input) {
    if (input == "exit") {
        if (scheduler) {
            scheduler->stopGenerating();
            scheduler->flushBackingStore();
            scheduler->stop();
        }
        std::cout << "Goodbye!\n";
        exit(0);
    }

    if (input == "initialize") {
        cmdInitialize();
        return;
    }

    if (state == State::UNINITIALIZED) {
        std::cout << "Please run 'initialize' first.\n";
        return;
    }

    if (input.rfind("screen", 0) == 0) {
        cmdScreen(input.substr(6));  // pass everything after "screen"
        return;
    }

    if (input == "scheduler-start") { cmdSchedulerStart(); return; }
    if (input == "scheduler-stop")  { cmdSchedulerStop();  return; }
    if (input == "report-util")     { cmdReportUtil();     return; }
    if (input == "process-smi")     { cmdProcessSmi();     return; }
    if (input == "vmstat")          { cmdVmstat();         return; }
    if (input == "clear")           { printHeader();       return; }

    std::cout << "Unknown command: " << input << "\n";
}

// ── process screen ────────────────────────────────────────────────────────────
void ConsoleManager::handleProcessScreen(const std::string& input) {
    if (input == "exit") {
        state = State::MAIN_MENU;
        activeProcessName.clear();
        printHeader();
        return;
    }
    if (input == "process-smi") {
        showProcessDetail();
        return;
    }
    if (input == "clear") {
        clearScreen();
        showProcessDetail();
        return;
    }
    std::cout << "Unknown command: " << input << "\n";
}

// ── commands ──────────────────────────────────────────────────────────────────
void ConsoleManager::cmdInitialize() {
    Config cfg;
    std::vector<std::string> errors;

    if (!cfg.load("config.txt", errors)) {
        std::cout << "Failed to load config.txt:\n";
        for (const auto& e : errors) std::cout << "  - " << e << "\n";
        return;
    }

    // Report every bad parameter at once so one run of `initialize` tells the
    // user everything wrong with their config.txt.
    if (!cfg.validate(errors)) {
        std::cout << "config.txt has invalid parameters:\n";
        for (const auto& e : errors) std::cout << "  - " << e << "\n";
        std::cout << "Fix config.txt and run 'initialize' again.\n";
        return;
    }

    // Stop previous scheduler if re-initializing
    if (scheduler) {
        scheduler->stopGenerating();
        scheduler->stop();
    }

    scheduler = std::make_unique<Scheduler>(cfg);
    scheduler->start();
    state = State::MAIN_MENU;

    std::cout << "Initialized.\n";
    std::cout << "  CPUs: " << cfg.numCpu << "   scheduler: " << cfg.scheduler;
    if (cfg.scheduler == "rr") std::cout << "   quantum: " << cfg.quantumCycles;
    std::cout << "\n";
    std::cout << "  Memory: " << cfg.maxOverallMem << " bytes in " << cfg.frameCount()
              << " frames of " << cfg.memPerFrame << " bytes\n";
    std::cout << "  Process memory: " << cfg.minMemPerProc << " - " << cfg.maxMemPerProc
              << " bytes\n";
}

void ConsoleManager::cmdScreen(const std::string& args) {
    std::istringstream ss(args);
    std::string flag;
    ss >> flag;

    if (flag == "-s")       screenCreate(args);
    else if (flag == "-c")  screenCustom(args);
    else if (flag == "-r")  screenAttach(args);
    else if (flag == "-ls") cmdScreenLs();
    else {
        std::cout << "Usage: screen -s <name> <memory size>\n"
                  << "       screen -c <name> <memory size> \"<instructions>\"\n"
                  << "       screen -r <name>\n"
                  << "       screen -ls\n";
    }
}

bool ConsoleManager::parseMemorySize(const std::string& token, size_t& out) {
    if (token.empty()) return false;
    long long value = 0;
    try {
        size_t consumed = 0;
        value = std::stoll(token, &consumed);
        if (consumed != token.size()) return false;
    } catch (...) {
        return false;
    }
    if (!Config::isValidMemSize(value)) return false;
    out = static_cast<size_t>(value);
    return true;
}

void ConsoleManager::screenCreate(const std::string& args) {
    std::istringstream ss(args);
    std::string flag, name, memToken;
    ss >> flag >> name >> memToken;

    if (name.empty()) {
        std::cout << "Usage: screen -s <name> <memory size>\n";
        return;
    }

    size_t memSize = 0;
    if (memToken.empty()) {
        memSize = scheduler->rollMemorySize();  // tolerate the MO1 form
    } else if (!parseMemorySize(memToken, memSize)) {
        std::cout << "invalid memory allocation\n";
        return;
    }

    auto proc = scheduler->createProcess(name, memSize);
    if (!proc) {
        std::cout << "Process " << name << " already exists.\n";
        return;
    }

    activeProcessName = name;
    state = State::PROCESS_SCREEN;
    clearScreen();
    std::cout << "\n";
    showProcessDetail();
}

void ConsoleManager::screenCustom(const std::string& args) {
    // args looks like: ` -c <name> [<memory size>] "<instructions>"`
    size_t firstQuote = args.find('"');
    size_t lastQuote  = args.rfind('"');

    std::string head =
        (firstQuote == std::string::npos) ? args : args.substr(0, firstQuote);
    std::istringstream hs(head);
    std::string flag, name, memToken;
    hs >> flag >> name >> memToken;

    if (name.empty()) {
        std::cout << "Usage: screen -c <name> <memory size> \"<instructions>\"\n";
        return;
    }

    size_t memSize = 0;
    if (memToken.empty()) {
        // The spec's sample usage omits the size even though the signature has
        // it, so both forms are accepted; without one, roll like scheduler-start.
        memSize = scheduler->rollMemorySize();
    } else if (!parseMemorySize(memToken, memSize)) {
        std::cout << "invalid memory allocation\n";
        return;
    }

    if (firstQuote == std::string::npos || lastQuote == firstQuote) {
        std::cout << "invalid command\n";
        return;
    }

    std::string program =
        unescapeQuotes(args.substr(firstQuote + 1, lastQuote - firstQuote - 1));

    // 1-50 instructions, counted as semicolon-separated top-level statements.
    size_t statementCount = InstructionParser::split(program).size();
    if (statementCount < 1 || statementCount > 50) {
        std::cout << "invalid command\n";
        return;
    }

    std::vector<Instruction> instructions;
    std::string error;
    if (!InstructionParser::parseProgram(program, instructions, error)) {
        std::cout << "invalid command\n";
        return;
    }

    auto proc = scheduler->createProcess(name, memSize, std::move(instructions));
    if (!proc) {
        std::cout << "Process " << name << " already exists.\n";
        return;
    }

    std::cout << "Created process " << name << " with " << memSize << " bytes and "
              << statementCount << " instruction(s).\n";
}

void ConsoleManager::screenAttach(const std::string& args) {
    std::istringstream ss(args);
    std::string flag, name;
    ss >> flag >> name;

    if (name.empty()) {
        std::cout << "Usage: screen -r <name>\n";
        return;
    }

    Scheduler::ProcInfo info;
    std::vector<std::string> logs;
    if (!scheduler->getProcessDetail(name, info, logs)) {
        std::cout << "Process " << name << " not found.\n";
        return;
    }

    if (info.violated) {
        std::cout << "Process " << name
                  << " shut down due to memory access violation error that occurred at "
                  << info.violationTime << ". " << hexAddress(info.violationAddress)
                  << " invalid.\n";
        return;
    }

    if (info.finished) {
        std::cout << "Process " << name << " not found.\n";
        return;
    }

    activeProcessName = name;
    state = State::PROCESS_SCREEN;
    clearScreen();
    std::cout << "\n";
    showProcessDetail();
}

void ConsoleManager::cmdScreenLs() {
    printProcessList(std::cout);
}

void ConsoleManager::cmdSchedulerStart() {
    if (!scheduler) { std::cout << "Not initialized.\n"; return; }
    scheduler->startGenerating();
    std::cout << "Scheduler started.\n";
}

void ConsoleManager::cmdSchedulerStop() {
    if (!scheduler) { std::cout << "Not initialized.\n"; return; }
    scheduler->stopGenerating();
    std::cout << "Scheduler stopped.\n";
}

void ConsoleManager::cmdReportUtil() {
    if (!scheduler) { std::cout << "Not initialized.\n"; return; }
    scheduler->flushBackingStore();

    std::ofstream file("csopesy-log.txt");
    if (!file.is_open()) { std::cout << "Failed to write csopesy-log.txt\n"; return; }
    printProcessList(file);
    file.close();
    std::cout << "Report generated at csopesy-log.txt\n";
}

// ── process-smi (main menu) ───────────────────────────────────────────────────
void ConsoleManager::cmdProcessSmi() {
    if (!scheduler) { std::cout << "Not initialized.\n"; return; }
    scheduler->flushBackingStore();
    auto snap = scheduler->getSnapshot();

    int cpuUtil = (snap.numCores > 0) ? (snap.busyCores * 100 / snap.numCores) : 0;
    int memUtil = (snap.totalMemory > 0)
                      ? static_cast<int>(snap.usedMemory * 100 / snap.totalMemory)
                      : 0;

    std::cout << "-----------------------------------------------\n";
    std::cout << "| PROCESS-SMI V01.00    Driver Version: 01.00 |\n";
    std::cout << "-----------------------------------------------\n";
    std::cout << "CPU-Util: " << cpuUtil << "%\n";
    std::cout << "Memory Usage: " << snap.usedMemory << "B / " << snap.totalMemory << "B\n";
    std::cout << "Memory Util: " << memUtil << "%\n";
    std::cout << "\n";
    std::cout << "===============================================\n";
    std::cout << "Running processes and memory usage:\n";
    std::cout << "-----------------------------------------------\n";

    bool any = false;
    for (const auto& p : snap.procs) {
        // A process occupies memory only through the frames it currently holds;
        // that is the figure that sums to the used-memory total above.
        if (p.finished || p.residentBytes == 0) continue;
        std::cout << std::left << std::setw(30) << p.name << std::right << std::setw(10)
                  << (std::to_string(p.residentBytes) + "B") << "\n";
        any = true;
    }
    if (!any) std::cout << "(none)\n";

    std::cout << "-----------------------------------------------\n";
}

// ── vmstat (main menu) ────────────────────────────────────────────────────────
void ConsoleManager::cmdVmstat() {
    if (!scheduler) { std::cout << "Not initialized.\n"; return; }
    scheduler->flushBackingStore();
    auto snap = scheduler->getSnapshot();

    auto row = [](unsigned long long value, const char* label) {
        std::cout << std::right << std::setw(18) << value << "   " << label << "\n";
    };

    std::cout << "-----------------------------------------------\n";
    row(snap.totalMemory, "total memory (bytes)");
    row(snap.usedMemory,  "used memory (bytes)");
    row(snap.freeMemory,  "free memory (bytes)");
    row(snap.idleTicks,   "idle cpu ticks");
    row(snap.activeTicks, "active cpu ticks");
    row(snap.idleTicks + snap.activeTicks, "total cpu ticks");
    row(snap.pagedIn,     "num paged in");
    row(snap.pagedOut,    "num paged out");
    std::cout << "-----------------------------------------------\n";
}

// ── per-process view (process screen) ─────────────────────────────────────────
void ConsoleManager::showProcessDetail() {
    if (!scheduler || activeProcessName.empty()) return;

    Scheduler::ProcInfo info;
    std::vector<std::string> logs;
    if (!scheduler->getProcessDetail(activeProcessName, info, logs)) {
        std::cout << "Process " << activeProcessName << " not found.\n";
        return;
    }

    std::cout << "Process name: " << info.name << "\n";
    std::cout << "ID: " << info.id << "\n";
    std::cout << "Memory: " << info.memSize << " bytes allocated, " << info.residentBytes
              << " bytes resident\n";
    std::cout << "Variables: " << info.variableCount << " / " << Process::MAX_VARIABLES
              << "\n";
    std::cout << "Logs:\n";
    for (const auto& log : logs) std::cout << log << "\n";
    std::cout << "\n";

    if (info.violated) {
        std::cout << "Process " << info.name
                  << " shut down due to memory access violation error that occurred at "
                  << info.violationTime << ". " << hexAddress(info.violationAddress)
                  << " invalid.\n";
    } else if (info.finished) {
        std::cout << "Finished!\n";
    } else {
        std::cout << "Current instruction line: " << info.currentLine << "\n";
        std::cout << "Lines of code: " << info.totalLines << "\n";
    }
}

// ── process list (shared by screen -ls and report-util) ───────────────────────
void ConsoleManager::printProcessList(std::ostream& out) {
    auto snap = scheduler->getSnapshot();

    int pct = (snap.numCores > 0) ? (snap.busyCores * 100 / snap.numCores) : 0;

    out << "CPU utilization: " << pct << "%\n";
    out << "Cores used: " << snap.busyCores << "\n";
    out << "Cores available: " << (snap.numCores - snap.busyCores) << "\n";
    out << "Memory: " << snap.usedMemory << "B / " << snap.totalMemory << "B used\n";
    out << "--------------------------------------\n";

    out << "Running processes:\n";
    for (const auto& p : snap.procs) {
        if (p.finished || p.coreId < 0) continue;
        out << std::left << std::setw(12) << p.name << " " << p.createdAt
            << "    Core: " << p.coreId
            << "    " << p.currentLine << " / " << p.totalLines
            << "    " << p.memSize << "B\n";
    }

    out << "\nFinished processes:\n";
    for (const auto& p : snap.procs) {
        if (!p.finished || p.violated) continue;
        out << std::left << std::setw(12) << p.name << " " << p.createdAt
            << "    Finished"
            << "    " << p.totalLines << " / " << p.totalLines
            << "    " << p.memSize << "B\n";
    }

    bool anyViolated = false;
    for (const auto& p : snap.procs) if (p.violated) { anyViolated = true; break; }
    if (anyViolated) {
        out << "\nTerminated by memory access violation:\n";
        for (const auto& p : snap.procs) {
            if (!p.violated) continue;
            out << std::left << std::setw(12) << p.name << " " << p.createdAt
                << "    at " << p.violationTime
                << "    " << hexAddress(p.violationAddress) << " invalid\n";
        }
    }

    out << "--------------------------------------\n";
}
