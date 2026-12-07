# PriorityLink

**Making sure the most critical message always gets through.**

The integrated build of the *PriorityLink* project (Team 3 "Signal
Guardian", OS PBL class, **Project Task 1 — Spacecraft Communication
System**). It grew out of the **m3-security** branch (security module and
PC unit tests) and brings together the whole team's modules — message
types, priority queues, senders, receiver, retry, logger — into one
system on **real FreeRTOS** (the professor's requirement), running on the
official FreeRTOS **POSIX port** so it builds, runs and is tested on a
normal Linux PC.

## What the course assignment asks (Task 1) and where it is implemented

| Assignment requirement | Implementation |
|---|---|
| Separate message types: Normal / System / Emergency, each with a different priority | `include/msg.h`, `src/queues.c` (one queue per type) |
| Task-based structure: sender, receiver, logger, retry tasks via the FreeRTOS task API | `src/senders.c`, `src/receiver.c`, `src/logger.c`, `src/retry.c`, all `xTaskCreate`-based |
| Queue-based communication between tasks; observe queue length and backlog | `src/queues.c` (3 × `xQueueCreate`), queue depths printed on every log line |
| Retry on failed delivery with increasing backoff | `src/retry.c`: 10 → 20 → 40 ms, Emergency retried immediately, `FAILED` after 3 retries |
| Simple encryption in transit (XOR) + timestamped structured logs | `src/security.c` (XOR + CRC-32), `src/logger.c` (text **and** JSON formats) |

OS concepts exercised: **priority scheduling** (6 task priority levels),
**IPC through message queues**, **synchronisation** (direct task
notifications, critical sections), **indefinite postponement avoidance**
(Normal traffic is delayed under overload, never dropped), **integrity
checking** on untrusted data.

## Architecture

```
Emergency sender (prio 5) ──┐
System sender   (prio 4) ──┼─> 3 priority queues ──> Receiver (prio 5)
Normal sender   (prio 2) ──┘   (E > S > N)          │  verify CRC-32, decrypt,
                                                    │  simulate work (5 ms)
                            ┌───────────────────────┤
                            v                       │ delivery fails
                     Logger task (prio 1)           v
                     text / JSON lines         Retry task (prio 3)
                                               10/20/40 ms backoff,
                                               resend into its queue;
                                               FAILED after 3 retries
```

Key design decisions (kept from the original team agreements):

- **Strict priority delivery.** Every send wakes the receiver with a
  direct task notification; the receiver always drains Emergency → System
  → Normal before blocking again. (A FreeRTOS *queue set* was deliberately
  avoided: `xQueueSelectFromSet` returns *a* ready member, not the
  highest-priority one, so it cannot guarantee that Emergency wins.)
- **One canonical `Message_t`** (`include/msg.h`): `id`, `type`, `length`,
  `payload[128]`, `retries`, `timestamp`, `checksum`. `length` is filled
  *before* encryption (encrypted bytes may contain `0x00`).
- **Checksum discipline.** CRC-32 (poly `0xEDB88320`) covers `id`, `type`,
  `length` and the **encrypted** payload — the bytes that actually travel.
  `retries`/`timestamp` are excluded so the retry task and logger can
  update them freely. On checksum failure the receiver **never decrypts**.
- **Re-seal on retry.** The receiver decrypts before deciding; when it
  hands a message back to the retry task, the retry task re-encrypts
  (`Sec_Seal`) before the message travels again.
- **Deterministic failure injection.** A message fails delivery iff
  `Msg_FailClass(id) = (id*61) % 100 < failPercent` — spread evenly over
  any 100 consecutive ids, reproducible across runs and consistent
  between receiver and monitor.
- **XOR is a demo cipher**, not security (stated in the original repo and
  kept true here); CRC-32 detects accidental corruption, not attackers.

Companion documents sit next to this README:

- **`INTEGRATION.md`** — how the team's work was integrated: which branch
  each module comes from and how the open integration points were settled.
- **`ABOUT.txt`** — a plain-text overview of the whole project, with a
  guide to every folder (each folder also carries its own .txt).
- **`launch.txt`** — step-by-step build & test commands for Linux and
  Windows.

## Repository layout

```
prioritylink/
├── Makefile                  # make, make test, make check, make demo
├── include/
│   ├── config.h              # every tunable constant (single source of truth)
│   ├── msg.h                 # the ONE canonical Message_t
│   └── FreeRTOSConfig.h      # config for the FreeRTOS POSIX port, 1 tick = 1 ms
├── src/
│   ├── queues.c/.h           # M2: three priority queues + strict-priority receive
│   ├── security.c/.h         # M3: XOR + CRC-32 + Sec_Seal / Sec_Open
│   ├── senders.c/.h          # M4: sender tasks
│   ├── receiver.c/.h         # M5: receiver task + failure injection
│   ├── retry.c/.h            # M6: retry task + backoff
│   ├── logger.c/.h           # M7: log-queue task, text/JSON, capture hook
│   ├── msg.c, hooks.c
│   └── main.c                # M8: demo scenario, monitor task, self-checks
├── test/
│   ├── test_security.c       # M3 unit tests on a plain PC (no RTOS needed)
│   ├── test_queue.c          # M2 unit tests on the FreeRTOS kernel
│   └── test_retry.c          # M6 unit tests on the FreeRTOS kernel
├── visualizer/               # M9: Streamlit page that runs and plots the build
├── tools/count_events.py     # counts sent / delivered / FAILED in a log
├── docs/index.html           # project site (GitHub Pages)
└── freertos-kernel/          # FreeRTOS kernel + POSIX port
```

## Build and run

Requirements: `gcc`, `make`, POSIX threads (any Linux). A CMake build is
also provided and is the recommended route on Windows. **Step-by-step
commands for testing on Linux and on a Windows PC: see `launch.txt`.**

```bash
make              # builds build/prioritylink and build/test_security
make test         # unit tests: security (PC), queues and retry (FreeRTOS)
make check        # unit tests + 3 integration scenarios, exit code proves it
make compare      # same scenario with one shared FIFO vs the priority lanes
make demo         # default scenario with JSON log -> build/run.jsonl
make viz          # visualizer (pip install -r visualizer/requirements.txt)
```

or, with CMake (Linux, macOS, WSL, Windows):

```bash
cmake -S . -B build && cmake --build build && ctest --test-dir build
```

## Windows support

The project is **dual-platform**. It runs on real FreeRTOS on both sides:

| | Linux / macOS / WSL | Windows |
|---|---|---|
| FreeRTOS port | `portable/ThirdParty/GCC/Posix` | `portable/MSVC-MingW` |
| Build | `make` or CMake | CMake (Visual Studio 2022 or MinGW-w64) or `scripts/build_windows.sh` |
| Verified here | ✅ `make check` + CTest 4/4 | ✅ real `.exe` cross-compiled and executed (Wine), all tests pass |

On a Windows machine:

```bat
cmake -S . -B build                    & rem Visual Studio generator
cmake --build build --config Release
ctest --test-dir build -C Release
```

or with MinGW-w64: `cmake -S . -B build -G "MinGW Makefiles"` then
`cmake --build build && ctest --test-dir build`.

Two portability details are handled in the code: monotonic time comes
from `QueryPerformanceCounter` on Windows (`clock_gettime` elsewhere,
`src/msg.c`), and the run terminates with `exit()` on Windows because the
MSVC-MingW port cannot join its task threads (`vPortEndScheduler` only
clears a flag) — see `prvEndRun()` in `src/main.c`. The Windows port
requires a multi-core machine.

**Proof for the Windows build**: the `.exe` binaries were produced by
`scripts/build_windows.sh` (`zig cc -target x86_64-windows-gnu`, MinGW
runtime — a plain `x86_64-w64-mingw32-gcc` gives the same result) and
executed: unit tests `ALL TESTS PASSED`, then the three integration
scenarios (default / zero-failure / total-failure) all
`ALL CHECKS PASSED`, exit code 0 everywhere. Sample output:

```
Sent: 111  Delivered: 89  Failed after 3 retries: 22  Retry events: 66  Checksum errors: 0
Emergency id=777: sent t=104ms, delivered t=110ms (delivery delay 6ms) - overtook 17 queued Normal messages
  [PASS] No message lost or duplicated
  ...
ALL CHECKS PASSED (0 check(s) failed)
```

The application is configurable:

```bash
./build/prioritylink [--flood N] [--flood-interval-ms MS] [--system N]
                     [--emergency-delay-ms MS] [--fail-percent P]
                     [--baseline] [--json] [--log FILE]
                     [--trigger-file FILE]
```

`--trigger-file FILE` (live demo) makes the command task wait for FILE to
appear and send the Emergency at that moment; if it never appears, the
alarm goes out 200 ms after the flood so the run always completes.

`--baseline` replaces the three priority lanes with one shared FIFO of
the same total capacity (48 messages). It exists only to measure what the
priority design buys; every run also prints one `RESULT ...` line that
`make compare` and the visualizer read.

## FreeRTOS optimization, measured

This is an operating-systems project: the work is in using FreeRTOS well
for this scenario, then proving the gain. The mechanisms:

| FreeRTOS mechanism | How PriorityLink uses it |
|---|---|
| Fixed-priority preemptive scheduler | Receiver and Emergency sender at 5, System 4, Retry 3, Normal 2, Logger 1 |
| One queue per priority (`xQueueCreate` x3) | Ordering is decided in one place (`Queues_ReceiveHighest`), Emergency first |
| Critical section | The three lane depths are read and the message taken atomically, so a higher-priority message cannot slip in between |
| Direct task notification | Every send wakes the receiver at once, on any lane, with no polling and no queue set |
| Bounded memory | Fixed queues of 16 per lane, fixed retry table of 16, `heap_4`; Normal traffic is delayed when its lane is full, never dropped |
| Non-blocking logging | Tasks post events to a log queue; one priority-1 task does the slow I/O |
| 1 kHz tick | 1 tick = 1 ms, so every timestamp in the logs is in milliseconds |

**Baseline vs PriorityLink**: `make compare`, scenario 100 Normal (one
every 2 ms) + 10 System + 1 Emergency at t=100 ms, no failure injection,
10 runs each on the POSIX port:

| | One shared FIFO (baseline) | Three priority lanes (PriorityLink) |
|---|---|---|
| Emergency delivery delay | **190 ms** (187-192) | **5 ms** (5-6) |
| Messages queued when the alarm was sent | 37 | 16 (all Normal, overtaken) |
| Max System wait | 245 ms | 10 ms |
| Max Normal wait | 253 ms | 127 ms |
| Delivered | 111 / 111 | 111 / 111 |

The Emergency delay with priority lanes is bounded by the message the
receiver is already processing (5 ms of simulated work): FreeRTOS
preempts tasks, but one message's processing is not interrupted.

## Visualizer (M9): live demo site

`make viz` (after `pip install -r visualizer/requirements.txt`) opens a
Streamlit site. The **Live demo** page starts `build/prioritylink`, draws
the three queues filling up under a Normal flood while it runs, and has a
**Send Emergency** button for the audience: the program polls a trigger
file (`--trigger-file`) and sends the alarm at that moment, and the page
shows its delay and how many messages it overtook. Run it once more with
**Baseline: one shared FIFO** for the side-by-side result. A recorded run
can be replayed as a backup, and the **Analysis** page charts a whole
run. See `visualizer/README.md`.

## Proof that it works

`make check` runs everything below and exits 0 only when **all** checks pass.

**0. Queue and retry unit tests (FreeRTOS kernel)**:

- `test_queue` (M2): strict E > S > N order whatever the send order, FIFO
  inside a lane, full lane refused, depths, empty queues, an Emergency
  sent while the receiver is blocked wakes it at once (0 ms), baseline
  FIFO order — `ALL QUEUE TESTS PASSED`.
- `test_retry` (M6, Roshan's test on the integrated interfaces): resends
  after 10 / 20 / 40 ms, retry counter 1..3, no 4th resend, one
  `FAILED` event, Emergency resent after 0 ms — `ALL RETRY TESTS PASSED`.

**1. Security unit tests (PC, no RTOS)** — `ALL TESTS PASSED`:

- 1000 random `Sec_Seal` → `Sec_Open` round-trips restore the payload;
- flipping 1 bit in payload / id / type / length ⇒ `SEC_BAD_CHECKSUM`,
  payload left untouched;
- changing `retries`/`timestamp` does not break verification;
- NULL / oversize arguments rejected;
- CRC-32 matches the standard check value (`CRC32("123456789") = 0xCBF43926`).

**2. Integration — default scenario** (100 Normal flood at 2 ms, 10 System,
1 Emergency at t=100 ms, 20 % failure injection):

```
Sent: 111  Delivered: 89  Failed after 3 retries: 22  Retry events: 66  Checksum errors: 0
Emergency id=777: sent t=100ms, delivered t=106ms (delivery delay 6ms) - overtook 13 queued Normal messages
Max end-to-end wait: Normal 152ms, System 10ms, Emergency 6ms
  [PASS] No message lost or duplicated - 89 delivered + 22 failed = 111, expected 111
  [PASS] Failure injection behaved as configured
  [PASS] Retry count = 3 per failed message
  [PASS] No checksum corruption in transit
  [PASS] Emergency delivered before every Normal sent after it
  [PASS] Emergency jumped the Normal line
ALL CHECKS PASSED (0 check(s) failed)
```

The Emergency alarm overtakes the whole Normal backlog in 6 ms while
Normal messages wait up to 152 ms — exactly the behaviour the project is
about. The 22 permanently failed messages are the ids the failure
injection designates; each was retried exactly 3 times (10/20/40 ms) and
then logged `FAILED`.

**3. Integration — zero failures** (`--fail-percent 0`): all 111 messages
delivered, none lost, emergency still first.

**4. Integration — total channel failure** (`--fail-percent 100`, 16
messages = retry-table capacity): every message retried exactly 3 times
(48 `RETRIED` events) then logged `FAILED`; nothing lost, nothing
delivered, no deadlock.

**5. Stress** — 5 consecutive runs of a bigger flood (300 Normal + 20
System + 1 Emergency = 321 messages): 5/5 `ALL CHECKS PASSED`, exit 0.

Log excerpt around the Emergency jump (text mode):

```
[   101] [N] [RECEIVED   ] id=13      retries=0 qE=0 qS=0 qN=15
[   101] [?] [CMD        ] id=4294967295 retries=0 qE=0 qS=0 qN=15
[   101] [E] [SENT       ] id=777     retries=0 qE=0 qS=0 qN=15   <- alarm mid-flood
[   106] [E] [RECEIVED   ] id=777     retries=0 qE=0 qS=2 qN=16   <- picked FIRST
[   111] [E] [DELIVERED  ] id=777     retries=0 qE=0 qS=2 qN=16
```

JSON mode (one object per line, for external tools): run with
`--json`, e.g. `./build/prioritylink --json --log build/run.jsonl`.

## Relationship to the team repository

The integrated modules come from the team's branches, and each file notes
its origin in a short header comment:

- `src/security.c/h` — the m3-security module, unchanged;
- `src/retry.c/h` — Roshan's retry task and backoff, on the shared
  queue/security interfaces;
- `src/msg.c/h` — Duy's message creation and priority mapping, on the
  shared `Message_t`;
- `src/queues.c/h` — Woudneh's three-lane queue design with
  strict-priority selection, plus the baseline FIFO mode and the fix
  found by `test_queue` (a blocking receive now wakes on any lane);
- `test/test_retry.c`, `tools/count_events.py` — Roshan's retry test and
  log counter, on the integrated interfaces;
- `src/logger.c/h` — Alvin's logger (the `logger H` / `logger c` files on
  main), renamed and completed;
- `visualizer/` — M9, first version.

`INTEGRATION.md` lists the full mapping and the agreed decisions applied
while integrating. The team's agreed conventions are kept throughout:
128-byte payloads, queues of 16, XOR key in `config.h`,
`Sec_Seal`/`Sec_Open` as the only security entry points. The whole
pipeline runs end to end on real FreeRTOS, with `make check` proving
the acceptance rules.

## Known limitations

- XOR + CRC-32 is a **teaching** protection scheme: it demonstrates
  integrity checking, not confidentiality or tamper resistance.
- Runs on the FreeRTOS POSIX/Windows simulation ports (tasks = host
  threads); timings reflect the simulated 1 ms tick, not a hard
  real-time target.
- Failure injection is deterministic by design (id-based), which is what
  makes the acceptance checks provable.
