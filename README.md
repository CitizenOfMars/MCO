# CSOPESY Emulator

**Developers:** 
S09 Group 4:
Chan, Sidney S.
Galan, Russell Emmanuel G. 
Ganayo, Reinman Geoffrey A.
Reyes, Lance Andrei T.

## Overview
It is a multi-core CPU scheduling simulation program. It features a text-based console interface that allows users to monitor and manage simulated processes. The emulator supports multi-threading and can simulate both First-Come First-Serve (FCFS) and Round Robin (RR) scheduling algorithms. 

## Configuration (`config.txt`)
The emulator requires a `config.txt` file located in the same directory as the executable to initialize the system parameters. The configuration file supports the following properties:

*   `num-cpu`: The total number of CPU cores available in the simulation.
*   `scheduler`: The scheduling algorithm to use, such as `"rr"` for Round Robin.
*   `quantum-cycles`: The maximum number of ticks a process can run on a core before being preempted in a Round Robin setup.
*   `batch-process-freq`: The frequency (in CPU cycles) at which new background processes are automatically generated.
*   `min-ins`: The minimum instruction count for a generated process.
*   `max-ins`: The maximum instruction count for a generated process.
*   `delay-per-exec`: The artificial delay (in ticks) added between executing individual instructions.

## Compilation & Execution
To compile the project using GCC (MinGW) on Windows, open Command Prompt (CMD) in the project directory and run the following command:

```cmd:
g++ -I include src\*.cpp -o csopesy.exe

run csopesy.exe


## Console Commands
The application features a state-based command interpreter. When first launched, the system is in an UNINITIALIZED state.

## Initialization
*   `initialize` : Loads the config.txt file and transitions the console to the main menu.

*   `exit` : Safely stops the scheduler and closes the emulator.

## Main Menu Commands
*   `screen -s <name>` : Creates a new process with the given name and immediately opens its process screen.

*   `screen -r <name>` : Searches for an existing process by name and opens its process screen.

*   `screen -ls` : Displays a formatted list of all running and finished processes, along with current CPU utilization metrics.

*   `scheduler-start` : Starts the scheduling thread and enables the automatic batch generation of new processes.

*   `scheduler-stop` : Disables the automatic batch generation of processes and pauses the periodic memory snapshot file output. Existing ready-queue and running processes continue until completion.

*   `report-util` : Generates a text report containing the process list and CPU utilization, saving it to csopesy-log.txt.

## Process Screen Commands
When attached to a specific process via screen -s or screen -r, the console state changes to PROCESS_SCREEN.

*   `process-smi` : Prints the internal details of the attached process, including its ID, execution logs, current instruction line, and total lines of code.

*   `exit`: Detaches from the current process and returns the user to the main menu.

## Project Structure
main.cpp: The main entry point that instantiates and runs the ConsoleManager.

ConsoleManager.h / .cpp: Handles the text-based UI, command parsing, ASCII header printing, and application state management.

Scheduler.h / .cpp: Manages the CPU cores, queues (readyQueue), process generation, and executes the scheduling algorithms within a dedicated thread ticking every 1 millisecond.

Process.h / .cpp: Represents a single simulated process, handling its simulated call stack, variable memory, and individual instruction execution.

Instruction.h: Defines the data structures and enumerations (such as ADD, SUBTRACT, PRINT, FOR_LOOP) that make up the simulated instruction sets.

Config.h: Parses the plain-text configuration file into usable integer and string properties.