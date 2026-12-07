# PriorityLink visualizer (M9)

A Streamlit site for the final demo. It runs the real FreeRTOS build and
reads its JSON log while it runs (1 tick = 1 ms). Nothing is simulated.

## Run it

```bash
make                                   # builds build/prioritylink (Linux / WSL)
pip install -r visualizer/requirements.txt
streamlit run visualizer/app.py        # or: make viz
```

On Windows, build with CMake first (see `launch.txt`); the page looks for
`build/Release/prioritylink.exe`, and another path can be pasted in the
sidebar.

## Pages

**Live demo** (opens first)

1. Press **Start flood**: 1000 Normal messages, one every 4 ms. The
   receiver needs 5 ms per message, so the Normal queue fills up; the
   page shows each queue's messages, the message in service, the
   counters, a backlog chart and the latest events, refreshed 4 times a
   second.
2. A volunteer presses **Send Emergency** at any moment. The page writes
   the trigger file the program polls every 10 ms (`--trigger-file`),
   the program sends the alarm, and the page shows how long it took and
   how many messages it overtook.
3. Switch **Baseline: one shared FIFO** on and run again: the same alarm
   now waits behind every queued message. The page keeps both results in
   a "Results so far" table (about 6 ms vs about 250 ms).

If nobody presses the button, the alarm is sent on its own after the
flood, so the run always ends and its acceptance checks are shown.

**Backup**: **Replay the recorded run** plays `sample_run.jsonl` (a real
run, alarm at t = 2500 ms) in real time if the build cannot run on the
day. `sample_run.txt` is that run's program output.

**Analysis**: a whole run at once: backlog per queue, each message from
SENT to DELIVERED / FAILED, retries, a baseline comparison, the payload
before and after XOR, and the raw log. Can also load any saved
`run.jsonl` (`make demo` writes `build/run.jsonl`).

## Files

| File | Content |
|---|---|
| `app.py` | Entry point and page navigation |
| `live.py` | Live demo page |
| `analysis.py` | Analysis page |
| `sample_run.jsonl`, `sample_run.txt` | Recorded run for the backup replay |
