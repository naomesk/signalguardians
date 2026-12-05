# PriorityLink — integration notes

How the team's work came together into this build. This folder started
from the **m3-security** branch (Denis: security module + PC unit tests)
and grew into the full integrated system by bringing in each colleague's
module from the other branches.

## What came from which branch

| Module | Owner | Work integrated | Where it lives now |
|---|---|---|---|
| M1 Message types | Le Huu Duy | Message struct, creator-based creation, priority mapping (`duy-message`) | `include/msg.h`, `src/msg.c` |
| M2 Priority queues | Woudneh Naomi Eskinder | Three-lane queue design, strict-priority selection from a critical-section snapshot (`duy-message`, `message_queue.c` + `scheduling.c`) | `src/queues.c/h` |
| M3 Security | Denis Mathis Ghislain | XOR + CRC-32, `Sec_Seal` / `Sec_Open`, PC unit tests (`m3-security`, unchanged) | `src/security.c/h`, `test/test_security.c` |
| M4 Senders | Harneet Kaur | Sender tasks, burst generator, demo command task | `src/senders.c/h` |
| M5 Receiver | Harneet Kaur | Receiver task, checksum verification, failure injection | `src/receiver.c/h` |
| M6 Retry | Yadav Roshan Kumar | Slot table, 10/20/40 ms backoff, Emergency retried at once (`main`, `retry.c`) | `src/retry.c/h` |
| M7 Logger | team (based on the logger stub on `main`) | Event codes and log-line format | `src/logger.c/h` |
| M8 Integration | team | Demo scenario, monitor, acceptance checks, build system | `src/main.c`, `Makefile`, `CMakeLists.txt` |

Each integrated file notes its origin in a short header comment. Where a
colleague's code had to be touched to fit the shared interfaces, the
change is small and listed below.

## Agreed decisions applied during integration

The points below come from `TEAM_AGREEMENTS.txt` and the team's
integration notes, and are now settled in the code:

1. **One canonical `Message_t`** (`include/msg.h`): Duy's struct, extended
   with the fields the logger and M3 need — `length`, `retries`,
   `timestamp`, `checksum`. The placeholder `msg.h` of m3-security is
   gone; enum names follow the agreed `MSG_NORMAL / MSG_SYSTEM /
   MSG_EMERGENCY`.
2. **Length before encryption**: the creation API fills `length` before
   `Sec_Seal`, because encrypted bytes can contain `0x00`
   (agreement #2). The security API is unchanged:
   `Sec_Seal(&msg)` / `Sec_Open(&msg)`.
3. **One `config.h`** (`include/config.h`): Roshan's retry constants
   moved in next to the security constants. Payload capacity is
   `MSG_PAYLOAD_MAX` = 128, following the `message.h` design.
4. **Retry module on the shared interfaces**: `Queue_Send` became
   `Queues_Send` (M2), and a message handed back by the receiver is
   re-sealed (`Sec_Seal`) before it travels again, since the receiver had
   decrypted its copy.
5. **Logger defined**: `Log_Event(EventType_t, msg)` plus the event codes
   from the stub, the agreed `[tick] [TYPE] [EVENT] …` text line, and one
   JSON object per line with `--json` for external tools.
6. **M4/M5 written** to complete the pipeline, with a deterministic
   failure injection (`(id*61) % 100`) so the acceptance checks are
   reproducible.
7. **One build entry point**: `make` (FreeRTOS POSIX port, Linux/WSL) and
   CMake (MSVC-MingW port, Windows).

## Design points kept from the team agreements

- Only `Sec_Seal` / `Sec_Open` cross module boundaries; XOR stays
  internal to `security.c`.
- CRC-32 covers `id`, `type`, `length` and the **encrypted** payload (the
  bytes that travel); `retries`/`timestamp` are excluded so the retry
  task and the logger can update them without re-sealing.
- On a bad checksum the receiver never decrypts.
- Strict priority delivery: the receiver always drains
  Emergency → System → Normal. A queue set was deliberately avoided —
  `xQueueSelectFromSet` returns *a* ready queue, not the highest-priority
  one.
- Normal traffic is delayed under overload, never dropped.

## Proof that the integrated build works

- `make test` — security/checksum unit tests on a plain PC,
  `ALL TESTS PASSED`.
- `make check` — three integration scenarios (20 %, 0 % and 100 % failure
  injection), each ending with `ALL CHECKS PASSED` and exit code 0:
  no message lost or duplicated, exactly 3 retries per failed message, no
  checksum corruption, Emergency always delivered first.
- `make demo` — JSON log (`build/run.jsonl`, one object per line, with
  each payload's bytes as sealed/decrypted) for offline analysis.
