# MO2 Manual Test Script

A scene-by-scene script for the demonstration video. Every scene lists the
`config.txt` to use, the exact commands to type, and what to point at on screen.

## Before you record

**Set `delay-per-exec` high enough to watch.** With `delay-per-exec 0` a six
instruction process finishes in about six milliseconds — it will be gone before
you can type `screen -r`, and `screen -r` on a finished process correctly prints
`Process <name> not found.` The scripts below use `delay-per-exec 100`
(≈101 ms per instruction) wherever a process needs to stay alive on camera.

Build and run from the directory holding `config.txt`:

```bash
g++ -std=c++17 -Iinclude src/*.cpp -o csopesy && ./csopesy
```

---

## Scene 1 — `initialize` gates everything, and validates

Temporarily break `config.txt` to show validation:

```
num-cpu 200
scheduler "sjf"
quantum-cycles 0
batch-process-freq 1
min-ins 500
max-ins 10
delay-per-exec 0
max-overall-mem 1000
mem-per-frame 32
min-mem-per-proc 8192
max-mem-per-proc 1024
```

Type, in order:

```
screen -ls
vmstat
process-smi
initialize
screen -ls
```

**Point at:** the first three print `Please run 'initialize' first.` `initialize`
lists all seven bad parameters at once and refuses to start, so the fourth
command is still gated.

---

## Scene 2 — Baseline config, per-process memory validation

Restore `config.txt`:

```
num-cpu 4
scheduler "rr"
quantum-cycles 5
batch-process-freq 100
min-ins 20
max-ins 40
delay-per-exec 100
max-overall-mem 16384
mem-per-frame 256
min-mem-per-proc 64
max-mem-per-proc 4096
```

```
initialize
screen -s badproc 100
screen -s badproc 32
screen -s badproc 131072
screen -s goodproc 256
exit
```

**Point at:** `initialize` echoes 64 frames of 256 bytes. The three bad sizes each
print `invalid memory allocation` — 100 is not a power of two, 32 is below 2^6,
131072 is above 2^16. Only `goodproc` is created, and its screen shows
`Memory: 256 bytes allocated`.

---

## Scene 3 — `screen -c`, the spec's own example

```
screen -c process2 4096 "DECLARE varA 10; DECLARE varB 5; ADD varA varA varB; WRITE 0x500 varA; READ varC 0x500; PRINT(\"Result: \" + varC)"
screen -r process2
```

Wait for it to finish on screen, then:

```
process-smi
```

**Point at:** the log shows `ADD varA = varA(10) + varB(5) -> 15`, then
`WRITE [0x500] <- varA(15)`, then `READ varC <- [0x500] = 15`, then
`"Result: 15"`.

> **Note on memory size.** The spec's sample omits the size, but its command
> signature requires it. `4096` is used here deliberately: address `0x500` is
> 1280, so a 256-byte process would put that address outside its own space and
> the write would be an access violation instead (that is Scene 5). The size is
> optional — `screen -c process2 "..."` also works and rolls a size from
> `min-mem-per-proc`/`max-mem-per-proc`.

Then `exit` back to the main menu, and:

```
vmstat
```

**Point at:** `num paged in` is 2 — one page for the symbol table holding
`varA`/`varB`/`varC`, one for the page containing `0x500`.

---

## Scene 4 — `invalid command`

```
screen -c bad1 256 "FLY varA 3"
screen -c bad2 256 "DECLARE a 1; DECLARE b 2; ...(51 total)..."
```

For the second, paste 51 semicolon-separated instructions. **Point at:** both
print `invalid command` — one for an unparseable instruction, one for exceeding
the 1–50 range.

---

## Scene 5 — Memory access violation (required)

```
screen -c oops 256 "DECLARE a 7; WRITE 0x1000 a; PRINT(\"never runs\" + a)"
```

Wait about a second, then:

```
screen -r oops
screen -ls
```

**Point at:** `0x1000` is 4096, well outside the process's 256 bytes, so
`screen -r` prints exactly:

```
Process oops shut down due to memory access violation error that occurred at HH:MM:SS. 0x1000 invalid.
```

`screen -ls` lists it under **Terminated by memory access violation**, and the
`PRINT` after the bad `WRITE` never ran — the process shut down immediately.

---

## Scene 6 — Symbol table caps at 32 variables

```
screen -c symtest 256 "DECLARE v1 1; DECLARE v2 2; ... DECLARE v40 40; PRINT(\"v5=\" + v5); PRINT(\"v40=\" + v40)"
screen -r symtest
```

(Forty `DECLARE`s plus two `PRINT`s — 42 instructions, within the 50 limit.)

**Point at:** the header reads `Variables: 32 / 32`. The log's last `DECLARE` is
`v32`; `v33` through `v40` were silently ignored, no error. So `v5=5` but
`v40=0` — an undeclared variable reads as zero.

---

## Scene 7 — `process-smi` and `vmstat` while the scheduler runs

```
initialize
scheduler-start
process-smi
vmstat
screen -ls
scheduler-stop
vmstat
```

**Point at:** both commands work while the scheduler is running. `process-smi`
shows CPU utilisation, used/total memory and each process's resident memory.
`vmstat` shows the eight required fields, and `idle + active` equals
`total cpu ticks`.

---

## Scene 8 — Page-fault storm (required)

Set `config.txt` to starve the system — **two frames total**:

```
num-cpu 4
scheduler "rr"
quantum-cycles 5
batch-process-freq 20
min-ins 50
max-ins 100
delay-per-exec 0
max-overall-mem 128
mem-per-frame 64
min-mem-per-proc 1024
max-mem-per-proc 4096
```

```
initialize
scheduler-start
vmstat
vmstat
process-smi
screen -ls
```

**Point at:** `max-overall-mem 128 / mem-per-frame 64` is only two frames, while
processes are 1024–4096 bytes — up to 64 pages each. Run `vmstat` a few times: 
`num paged in` and `num paged out` climb by thousands between invocations. Memory
sits pegged at `128B / 128B`, `process-smi` shows only two processes holding
frames at a time, and `screen -ls` shows processes crawling (e.g. `2 / 157`).
This is textbook thrashing: the system spends nearly every tick paging.

Contrast by raising `max-overall-mem` to `1024` (16 frames) and re-running — 
processes now complete steadily and `num paged out` stays low.

---

## Scene 9 — Backing store is readable while running

With Scene 8 still running, in a second terminal:

```bash
head -20 csopesy-backing-store.txt
wc -l csopesy-backing-store.txt
```

**Point at:** `csopesy-backing-store.txt` exists, is plain text, names the process
and page index for every evicted page, and grows while the emulator runs. It is
not buffered until exit.

---

## Scene 10 — MO1 features still work

```
initialize
scheduler-start
screen -ls
scheduler-stop
report-util
screen -s manual1 512
exit
screen -r manual1
screen -r nosuchprocess
clear
exit
```

**Point at:** `screen -ls` buckets running and finished processes with CPU
utilisation; `report-util` writes `csopesy-log.txt`; `screen -r nosuchprocess`
prints `Process nosuchprocess not found.`; `clear` redraws the header.

Then switch `scheduler "rr"` to `scheduler "fcfs"` in `config.txt`, re-run
`initialize`, and repeat `scheduler-start` / `screen -ls` to show FCFS running
processes to completion without preemption. Raise `delay-per-exec` and show
`screen -ls` progressing more slowly to demonstrate the busy-wait delay.

---

## Quick regression checklist

| Requirement | Scene |
|---|---|
| `process-smi` main-menu command | 7 |
| `vmstat` with all 8 fields | 3, 7, 8 |
| Demand paging + page faults | 3, 8 |
| FIFO page replacement / eviction | 8 |
| `csopesy-backing-store.txt` readable live | 9 |
| `screen -s <name> <size>` + `invalid memory allocation` | 2 |
| `READ` / `WRITE` | 3 |
| 64-byte / 32-variable symbol table | 6 |
| Access violation + `screen -r` message | 5 |
| `screen -c` with 1–50 instructions | 3, 4 |
| `initialize` gating and validation | 1 |
| All MO1 features | 10 |
