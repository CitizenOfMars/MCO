#pragma once
#include <string>
#include <memory>
#include "Scheduler.h"

class ConsoleManager {
public:
    ConsoleManager();
    void run();

private:
    enum class State { UNINITIALIZED, MAIN_MENU, PROCESS_SCREEN };

    State state = State::UNINITIALIZED;
    std::unique_ptr<Scheduler> scheduler;
    std::shared_ptr<Process> activeProcess;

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

    void showProcessSmi();
    void printProcessList(std::ostream& out);
};
