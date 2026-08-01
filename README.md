# CSOPESY Emulator

**Developers:**
S09 Group 4:
Chan, Sidney S.
Galan, Russell Emmanuel G.
Ganayo, Reinman Geoffrey A.
Reyes, Lance Andrei T.

## Overview

A multi-core CPU scheduling and memory-management simulation with a text-based
console. It supports First-Come First-Serve and Round Robin scheduling, and a
**demand-paging** memory manager backed by a real backing-store file.

Everything is driven by `config.txt` — no memory size, frame count, CPU count or
scheduler choice is hardcoded. Changing behaviour never requires recompiling.

## Compilation & Execution

The entry point is `src/main.cpp`.

```bash
g++ -std=c++17 -Iinclude src/*.cpp -o csopesy
```

On Windows with MinGW:

```cmd
g++ -std=c++17 -I include src\*.cpp -o csopesy.exe
```

Run the binary from the directory containing `config.txt`.

## Configuration (`config.txt`)

Space-separated `key value` pairs, one per line. `initialize` validates every
parameter and reports **all** problems at once rather than failing on the first.

### Scheduler parameters

| Parameter | Range | Description |
|---|---|---|
| `num-cpu` | [1, 128] | Number of CPU cores. |
| `scheduler` | `fcfs` or `rr` | Scheduling algorithm. |
| `quantum-cycles` | [1, 2^32] | Round-robin time slice. Ignored under FCFS. |
| `batch-process-freq` | [1, 2^32] | CPU cycles between `scheduler-start` process generations. |
| `min-ins` / `max-ins` | [1, 2^32] | Instruction count range per generated process. |
| `delay-per-exec` | [0, 2^32] | Busy-wait delay in cycles between instructions. 0 executes one per cycle. |

### Memory parameters

All four must be **powers of two within [2^6, 2^16]** (64–65536 bytes).

| Parameter | Description |
|---|---|
| `max-overall-mem` | Total physical memory in bytes. |
| `mem-per-frame` | Bytes per frame, which is also bytes per page. Frame count is `max-overall-mem / mem-per-frame`. |
| `min-mem-per-proc` | Smallest memory size rolled for a `scheduler-start` process. |
| `max-mem-per-proc` | Largest such size. A process of `M` bytes occupies `ceil(M / mem-per-frame)` pages. |

## Memory model

Physical memory is carved into fixed-size frames. Each process gets its own
virtual address space of exactly the size it was created with:

```
0x0000 ┌──────────────────────────┐
       │ symbol table (64 bytes)  │  up to 32 uint16 variables
0x0040 ├──────────────────────────┤
       │ data region              │  addressable by READ / WRITE
memSize└──────────────────────────┘
```

Pages start in the backing store marked invalid. A page only occupies a frame
once the process references it **while running on a CPU worker** — referencing a
non-resident page raises a page fault, which is serviced by loading the page into
a free frame, evicting a **FIFO** victim to the backing store when none is free.
The faulting instruction is then restarted, and keeps restarting until every page
it needs is valid.

Addressing is emulated and is not a 1:1 map of the host's RAM. An access outside
a process's own space is an access violation and shuts the process down.

The backing store is the plain-text file `csopesy-backing-store.txt`, readable at
any time while the emulator runs.

## Console Commands

The console starts in an `UNINITIALIZED` state; no command except `initialize`
(and `exit`) is recognised until it succeeds.

### Initialization

* `initialize` — loads and validates `config.txt`, then starts the scheduler.
* `exit` — stops the scheduler and closes the emulator.

### Main menu

* `screen -s <name> <memory size>` — creates a process with that memory allocation
  and opens its screen. Sizes outside [64, 65536] or not a power of two print
  `invalid memory allocation`.
* `screen -c <name> <memory size> "<instructions>"` — creates a process from 1–50
  semicolon-separated instructions. Anything else prints `invalid command`.
* `screen -r <name>` — reopens a process. Prints `Process <name> not found.` if it
  is unknown or has finished. If it died from an access violation, prints
  `Process <name> shut down due to memory access violation error that occurred at
  <HH:MM:SS>. <address> invalid.`
* `screen -ls` — CPU utilisation plus running, finished and violation-terminated
  processes.
* `scheduler-start` / `scheduler-stop` — toggle batch process generation.
* `report-util` — writes the `screen -ls` report to `csopesy-log.txt`.
* `process-smi` — `nvidia-smi`-style summary: CPU utilisation, total/used memory,
  and the memory each running process occupies.
* `vmstat` — total/used/free memory, idle/active/total CPU ticks, and cumulative
  pages paged in and out.
* `clear` — redraws the header.

### Process screen

* `process-smi` — that process's ID, memory, variable count, logs and progress.
* `exit` — returns to the main menu.

## Instruction Set

| Instruction | Form | Notes |
|---|---|---|
| `PRINT` | `PRINT("text")`, `PRINT("text" + var)`, `PRINT(var)` | |
| `DECLARE` | `DECLARE <var> <value>` | Ignored once 32 variables exist. |
| `ADD` | `ADD <dest> <op1> <op2>` | Operands are variables or literals. |
| `SUBTRACT` | `SUBTRACT <dest> <op1> <op2>` | Results clamp to [0, 65535]. |
| `SLEEP` | `SLEEP <ticks>` | |
| `FOR` | `FOR([<instructions>], <repeats>)` | Nests up to 3 deep. |
| `READ` | `READ <var> <hex address>` | Uninitialized memory reads as 0. |
| `WRITE` | `WRITE <hex address> <value or var>` | Stores a uint16 in 2 bytes. |

Addresses are hexadecimal (`0x500`). The parenthesised forms used in the spec's
prose (`READ(varC, 0x500)`) are accepted too, as are unescaped inner quotes.

## Project Structure

* `main.cpp` — entry point.
* `ConsoleManager.h/.cpp` — command parsing, console state, all rendering.
* `Scheduler.h/.cpp` — cores, ready queue, tick loop, process generation.
  Cores are simulated slots inside one tick thread, so memory allocation and
  page-fault handling happen only while a process holds a CPU worker.
* `Process.h/.cpp` — PCB, symbol table, and the restartable instruction
  interpreter.
* `MemoryManager.h/.cpp` — frame table, page tables, FIFO replacement, counters.
* `BackingStore.h/.cpp` — `csopesy-backing-store.txt`.
* `IMemoryAllocator.h` — memory back-end interface.
* `InstructionParser.h/.cpp` — parses the `screen -c` instruction string.
* `Instruction.h` — instruction representation.
* `Config.h/.cpp` — config parsing and validation.

See `TESTING.md` for a command-by-command demonstration script.
