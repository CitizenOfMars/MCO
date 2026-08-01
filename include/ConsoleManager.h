#pragma once
#include <memory>
#include <ostream>
#include <string>

#include "Scheduler.h"

class ConsoleManager {
public:
    ConsoleManager();
    void run();

private:
    enum class State { UNINITIALIZED, MAIN_MENU, PROCESS_SCREEN };

    State state = State::UNINITIALIZED;
    std::unique_ptr<Scheduler> scheduler;
    std::string activeProcessName;

    void printHeader();
    void printPrompt();
    void clearScreen();

    // Command handlers
    void handleMainMenu(const std::string& input);
    void handleProcessScreen(const std::string& input);

    void cmdInitialize();
    void cmdScreen(const std::string& args);
    void cmdScreenLs();
    void cmdSchedulerStart();
    void cmdSchedulerStop();
    void cmdReportUtil();

    void screenCreate(const std::string& args);  // screen -s
    void screenCustom(const std::string& args);  // screen -c
    void screenAttach(const std::string& args);  // screen -r

    void cmdProcessSmi();      // main menu: system-wide memory summary
    void cmdVmstat();          // main menu: detailed memory and tick counters
    void showProcessDetail();  // process screen: the per-process view

    void printProcessList(std::ostream& out);

    // True only for a power of two within [2^6, 2^16].
    bool parseMemorySize(const std::string& token, size_t& out);
};
