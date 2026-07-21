#include "ConsoleManager.h"
#include <cstdlib>
#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <thread>
#include <chrono>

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
    if (state == State::PROCESS_SCREEN && activeProcess)
        std::cout << "root:\\> ";
    else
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
            while (scheduler->hasPendingWork())
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            scheduler->stop();
            scheduler->clearAllProcesses();
            scheduler.reset();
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
        cmdScreen(input.substr(6)); // pass everything after "screen"
        return;
    }

    if (input == "scheduler-start") { cmdSchedulerStart(); return; }
    if (input == "scheduler-stop")  { cmdSchedulerStop();  return; }
    if (input == "report-util")     { cmdReportUtil();     return; }

    std::cout << "Unknown command: " << input << "\n";
}

// ── process screen ────────────────────────────────────────────────────────────
void ConsoleManager::handleProcessScreen(const std::string& input) {
    if (input == "exit") {
        state = State::MAIN_MENU;
        activeProcess = nullptr;
        // clear screen simulation — just print header again
        printHeader();
        return;
    }
    if (input == "process-smi") {
        showProcessSmi();
        return;
    }
    std::cout << "Unknown command: " << input << "\n";
}

// ── commands ──────────────────────────────────────────────────────────────────
void ConsoleManager::cmdInitialize() {
    Config cfg;
    if (!cfg.load()) {
        std::cout << "Failed to load config.txt\n";
        return;
    }

    // Stop previous scheduler if re-initializing
    if (scheduler) {
        scheduler->stopGenerating();
        scheduler->stop();
    }

    scheduler = std::make_unique<Scheduler>(cfg);
    state = State::MAIN_MENU;
    std::cout << "Initialized.\n";
}

void ConsoleManager::cmdScreen(const std::string& args) {
    // args is everything after "screen", e.g. " -s name" or " -ls"
    std::istringstream ss(args);
    std::string flag;
    ss >> flag;

    if (flag == "-s") {
        std::string name;
        ss >> name;
        if (name.empty()) { std::cout << "Usage: screen -s <name>\n"; return; }
        auto proc = scheduler->createProcess(name);
        activeProcess = proc;
        state = State::PROCESS_SCREEN;
        clearScreen();
        std::cout << "\n";
        showProcessSmi();
    } else if (flag == "-r") {
        std::string name;
        ss >> name;
        if (name.empty()) { std::cout << "Usage: screen -r <name>\n"; return; }
        auto proc = scheduler->findProcess(name);
        if (!proc) {
            std::cout << "Process " << name << " not found.\n";
            return;
        }
        activeProcess = proc;
        state = State::PROCESS_SCREEN;
        clearScreen();
        std::cout << "\n";
        showProcessSmi();
    } else if (flag == "-ls") {
        cmdScreenLs();
    } else {
        std::cout << "Usage: screen -s <name> | screen -r <name> | screen -ls\n";
    }
}

void ConsoleManager::cmdScreenLs() {
    printProcessList(std::cout);
}

void ConsoleManager::cmdSchedulerStart() {
    if (!scheduler) { std::cout << "Not initialized.\n"; return; }
    scheduler->start();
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
    std::ofstream file("csopesy-log.txt");
    if (!file.is_open()) { std::cout << "Failed to write csopesy-log.txt\n"; return; }
    printProcessList(file);
    file.close();
    std::cout << "Report generated at C:/csopesy-log.txt\n";
}

// ── process-smi ───────────────────────────────────────────────────────────────
void ConsoleManager::showProcessSmi() {
    if (!activeProcess) return;

    // Take a snapshot of the process state under lock
    std::shared_ptr<Process> p = activeProcess;
    std::string name, createdAt;
    int id, currentLine, total;
    bool done;
    std::vector<std::string> logs;

    {
        std::lock_guard<std::mutex> lock(scheduler->mtx);
        name        = p->name;
        id          = p->id;
        createdAt   = p->createdAt;
        currentLine = p->getCurrentLine();
        total       = p->totalInstructions;
        done        = p->hasFinished();
        logs        = p->logs;
    }

    std::cout << "Process name: " << name << "\n";
    std::cout << "ID: " << id << "\n";
    std::cout << "Logs:\n";
    for (auto& log : logs)
        std::cout << log << "\n";
    std::cout << "\n";
    if (done) {
        std::cout << "Finished!\n";
    } else {
        std::cout << "Current instruction line: " << currentLine << "\n";
        std::cout << "Lines of code: " << total << "\n";
    }
}

// ── process list (shared by screen-ls and report-util) ───────────────────────
void ConsoleManager::printProcessList(std::ostream& out) {
    auto snap = scheduler->getSnapshot();

    std::string startedAt = scheduler->getSessionStartedAt();
    std::string endedAt = scheduler->getSessionEndedAt();
    if (!startedAt.empty()) {
        out << "Scheduler started at: " << startedAt << "\n";
        if (!endedAt.empty())
            out << "Scheduler ended at: " << endedAt << "\n";
        out << "--------------------------------------\n";
    }

    // Calculate utilization
    int busyCores = 0;
    for (int id : snap.coreAssignments) if (id != -1) busyCores++;
    int pct = (snap.numCores > 0) ? (busyCores * 100 / snap.numCores) : 0;

    out << "CPU utilization: " << pct << "%\n";
    out << "Cores used: " << busyCores << "\n";
    out << "Cores available: " << (snap.numCores - busyCores) << "\n";
    out << "--------------------------------------\n";

    // Bucket processes: on-core, in-queue, finished
    std::vector<std::pair<std::shared_ptr<Process>, int>> onCore; // {proc, coreId}
    std::vector<std::shared_ptr<Process>> finished;
    for (auto& p : snap.allProcesses) {
        if (p->hasFinished()) {
            finished.push_back(p);
            continue;
        }
        int core = -1;
        for (int i = 0; i < snap.numCores; i++)
            if (snap.coreAssignments[i] == p->id) { core = i; break; }
        if (core != -1)
            onCore.push_back({p, core});
        // ready-queue processes are not shown in Running (no core assigned yet)
    }

    out << "Running processes:\n";
    for (auto& [p, core] : onCore) {
        out << std::left << std::setw(12) << p->name
            << " " << p->createdAt
            << "    Core: " << core
            << "    " << p->getCurrentLine() << " / " << p->totalInstructions
            << "    Mem: " << p->memoryStart << "-" << (p->memoryStart + p->memorySize)
            << "\n";
    }

    if (!snap.readyQueue.empty()) {
        out << "\nReady queue:\n";
        for (auto& p : snap.readyQueue) {
            out << std::left << std::setw(12) << p->name
                << " " << p->createdAt
                << "    " << p->getCurrentLine() << " / " << p->totalInstructions
                << "    Mem: " << (p->inMemory ? std::to_string(p->memoryStart) + "-" + std::to_string(p->memoryStart + p->memorySize) : "waiting")
                << "\n";
        }
    }

    out << "\nFinished processes:\n";
    for (auto& p : finished) {
        out << std::left << std::setw(12) << p->name
            << " " << p->createdAt
            << "    Finished"
            << "    " << p->totalInstructions << " / " << p->totalInstructions
            << "\n";
    }
    out << "--------------------------------------\n";
}
