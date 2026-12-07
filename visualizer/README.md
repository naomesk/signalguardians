# PriorityLink visualizer (M9)

A Streamlit page that runs the real FreeRTOS build and shows what the
kernel did, from the JSON log only (1 tick = 1 ms). Nothing is simulated.

## Run it

```bash
make                                   # builds build/prioritylink (Linux / WSL)
pip install -r visualizer/requirements.txt
streamlit run visualizer/app.py        # or: make viz
```

On Windows, build with CMake first (see `launch.txt`); the page looks for
`build/Release/prioritylink.exe`, and you can paste another path in the
sidebar.

## What it shows

| Tab | Content |
|---|---|
| Replay | Lane depths at any tick, a Play button, and the last events |
| Overview | Emergency delay, messages queued ahead of it, delivered / failed / retries, backlog per lane, every message from SENT to DELIVERED or FAILED, retry table |
| Baseline vs PriorityLink | Runs the same scenario with one shared FIFO (`--baseline`) and with the three lanes, side by side |
| Encryption | One message's payload bytes: XOR-sealed when sent, plaintext at delivery |
| Log | The raw events, filterable, downloadable |

For the live demo, the sidebar's **Emergency sent at (ms)** slider is the
audience's button; **Load a JSON log** replays a saved run (`make demo`
writes `build/run.jsonl`) if the build cannot run on the day.

## Status

First working version. Still to do: a live stream while the program runs
(today the run finishes in about a second, then the page replays it), and
a trigger file so the Emergency can be sent mid-run.
