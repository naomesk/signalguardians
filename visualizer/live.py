"""PriorityLink visualizer, Live demo page (module M9).

Starts the real FreeRTOS build, reads its JSON log while it runs, and
draws the three priority queues filling up under a Normal flood. The
**Send Emergency** button creates the trigger file the program polls
(--trigger-file): the alarm is sent at that moment, and the page shows
how many messages it overtook and its delay in ms, from the log's tick
timestamps. Nothing on this page is simulated.

    make                                   # builds build/prioritylink
    pip install -r visualizer/requirements.txt
    streamlit run visualizer/app.py        # or: make viz

Backup: "Replay the recorded run" plays visualizer/sample_run.jsonl in
real time if the build cannot run on the day.
"""

from __future__ import annotations

import html
import json
import os
import platform
import subprocess
import tempfile
import time
from pathlib import Path

import altair as alt
import pandas as pd
import streamlit as st

ROOT = Path(__file__).resolve().parent.parent
HERE = Path(__file__).resolve().parent
SAMPLE = HERE / "sample_run.jsonl"
SAMPLE_OUT = HERE / "sample_run.txt"

COLOR = {"E": "#e5484d", "S": "#f5a623", "N": "#3e7bfa"}
NAME = {"E": "Emergency", "S": "System", "N": "Normal"}
LANE_CAP = 16          # QUEUE_LANE_CAPACITY in include/config.h
EMERGENCY_ID = 777


# --------------------------------------------------------------------------
# Program control
# --------------------------------------------------------------------------

def default_binary() -> str:
    for c in (ROOT / "build" / "prioritylink",
              ROOT / "build" / "Release" / "prioritylink.exe",
              ROOT / "build" / "Debug" / "prioritylink.exe",
              ROOT / "build" / "prioritylink.exe"):
        if c.exists():
            return str(c)
    return str(ROOT / "build" / ("Release/prioritylink.exe"
                                 if platform.system() == "Windows" else "prioritylink"))


def new_run_state() -> dict:
    return {"rows": [], "offset": 0, "pressed_at": None, "done": False,
            "stdout": "", "started": time.time()}


def start_run(binary: str, flood: int, pace: int, system: int, fail: int,
              baseline: bool) -> None:
    stop_run()
    tmp = Path(tempfile.mkdtemp(prefix="prioritylink_"))
    run = new_run_state()
    run.update({
        "mode": "live", "baseline": baseline, "dir": tmp,
        "log": tmp / "run.jsonl", "out": tmp / "stdout.txt",
        "trigger": tmp / "emergency.trigger",
        "params": dict(flood=flood, pace=pace, system=system, fail=fail),
    })
    cmd = [binary, "--json", "--log", str(run["log"]),
           "--flood", str(flood), "--flood-interval-ms", str(pace),
           "--system", str(system), "--fail-percent", str(fail),
           "--trigger-file", str(run["trigger"])]
    if baseline:
        cmd.append("--baseline")
    run["out_fh"] = open(run["out"], "w", encoding="utf-8")
    run["proc"] = subprocess.Popen(cmd, stdout=run["out_fh"],
                                   stderr=subprocess.STDOUT, cwd=str(tmp))
    st.session_state.run = run


def start_replay(speed: float) -> None:
    stop_run()
    run = new_run_state()
    rows = [json.loads(l) for l in SAMPLE.read_text(encoding="utf-8").splitlines()
            if l.startswith("{")]
    run.update({"mode": "replay", "baseline": False, "all": rows, "speed": speed,
                "params": None})
    st.session_state.run = run


def stop_run() -> None:
    run = st.session_state.get("run")
    if run and run.get("proc") is not None and run["proc"].poll() is None:
        run["proc"].kill()
    if run and run.get("out_fh"):
        run["out_fh"].close()


def press_emergency() -> None:
    run = st.session_state.get("run")
    if not run or run["pressed_at"] is not None:
        return
    run["pressed_at"] = time.time()
    if run["mode"] == "live":
        run["trigger"].write_text("E", encoding="utf-8")


def pull_rows(run: dict) -> None:
    """Append the log lines written since the last refresh."""
    if run["mode"] == "replay":
        now_ms = (time.time() - run["started"]) * 1000.0 * run["speed"]
        rows = run["all"]
        n = len(run["rows"])
        while n < len(rows) and rows[n]["t"] <= now_ms:
            n += 1
        run["rows"] = rows[:n]
        if n == len(rows):
            run["done"] = True
            run["stdout"] = SAMPLE_OUT.read_text(encoding="utf-8") if SAMPLE_OUT.exists() else ""
        return

    finished = run["proc"].poll() is not None
    if run["log"].exists():
        with open(run["log"], "rb") as f:
            f.seek(run["offset"])
            chunk = f.read()
        end = chunk.rfind(b"\n")
        if end >= 0:
            for line in chunk[:end].decode("utf-8", "replace").splitlines():
                if line.startswith("{"):
                    try:
                        run["rows"].append(json.loads(line))
                    except json.JSONDecodeError:
                        pass
            run["offset"] += end + 1
    if finished and not run["done"]:
        run["out_fh"].flush()
        run["stdout"] = run["out"].read_text(encoding="utf-8", errors="replace")
        run["done"] = True


# --------------------------------------------------------------------------
# State derived from the events
# --------------------------------------------------------------------------

def derive(rows: list[dict], baseline: bool) -> dict:
    """Rebuild queue contents, the message in service and the counters."""
    lanes = {"E": [], "S": [], "N": [], "FIFO": []}
    # The receiver (priority 5) can preempt the retry task between its
    # send and its RETRIED log line, so RECEIVED may come first: remember
    # it and skip the late append.
    early = set()
    in_service = None
    c = {"SENT": 0, "DELIVERED": 0, "RETRIED": 0, "FAILED": 0}
    em = {}
    for r in rows:
        ev, ty, mid = r["ev"], r["type"], r["id"]
        if ev in c:
            c[ev] += 1
        key = "FIFO" if baseline else ty
        if ev in ("SENT", "RETRIED") and ty in COLOR:
            if (ty, mid) in early:
                early.discard((ty, mid))
            else:
                lanes[key].append((ty, mid))
        elif ev == "RECEIVED":
            q = lanes[key]
            for i, (t2, m2) in enumerate(q):
                if m2 == mid and t2 == ty:
                    del q[i]
                    break
            else:
                early.add((ty, mid))
            in_service = (ty, mid)
        elif ev in ("DELIVERED", "RETRY_SCHEDULED", "CHECKSUM_BAD"):
            if in_service == (ty, mid):
                in_service = None
        if ty == "E" and mid == EMERGENCY_ID:
            if ev == "SENT":
                em.update(sent=r["t"], ahead=r["qE"] + r["qS"] + r["qN"],
                          normal_ahead=r["qN"])
            elif ev == "RECEIVED" and "received" not in em:
                em.update(received=r["t"], left_behind=r["qN"] if not baseline else 0)
            elif ev == "DELIVERED":
                em["delivered"] = r["t"]
    last = rows[-1] if rows else {"t": 0, "qE": 0, "qS": 0, "qN": 0}
    return {"lanes": lanes, "in_service": in_service, "count": c, "em": em,
            "t": last["t"], "depth": (last["qE"], last["qS"], last["qN"])}


# --------------------------------------------------------------------------
# Drawing
# --------------------------------------------------------------------------

CSS = """
<style>
.pl-lane{display:flex;align-items:center;gap:12px;margin:6px 0}
.pl-name{width:96px;font-weight:600;font-size:15px}
.pl-slots{display:flex;flex-wrap:wrap;gap:3px;flex:1;min-height:30px;padding:6px;
  border-radius:8px;background:rgba(127,127,127,.10)}
.pl-chip{width:22px;height:22px;border-radius:5px;display:inline-block;
  font-size:10px;color:#fff;text-align:center;line-height:22px;font-weight:700}
.pl-chip.E{width:auto;padding:0 8px;box-shadow:0 0 0 3px rgba(229,72,77,.35)}
.pl-count{width:70px;text-align:right;font-variant-numeric:tabular-nums}
.pl-rx{display:flex;align-items:center;gap:12px;margin-top:14px}
.pl-box{padding:8px 14px;border-radius:8px;border:2px solid rgba(127,127,127,.35);
  min-width:140px;text-align:center;font-weight:600}
.pl-arrow{font-size:20px;opacity:.6}
.pl-hero{border-radius:12px;padding:18px 22px;margin:4px 0 10px;color:#fff}
.pl-hero h2{margin:0;font-size:30px;color:#fff}
.pl-hero p{margin:4px 0 0;font-size:16px;color:#fff;opacity:.95}
</style>
"""


def chip(ty: str, mid: int) -> str:
    label = "EMERGENCY" if ty == "E" else ""
    return (f'<span class="pl-chip {ty}" style="background:{COLOR[ty]}" '
            f'title="{NAME[ty]} id={mid}">{label}</span>')


def lanes_html(d: dict, baseline: bool) -> str:
    out = [CSS]
    if baseline:
        q = d["lanes"]["FIFO"]
        out.append('<div class="pl-lane"><div class="pl-name">Shared FIFO</div>'
                   f'<div class="pl-slots">{"".join(chip(t, m) for t, m in q[:60])}</div>'
                   f'<div class="pl-count">{d["depth"][2]} / 48</div></div>')
    else:
        for ty, depth in zip("ESN", d["depth"]):
            q = d["lanes"][ty]
            out.append(f'<div class="pl-lane"><div class="pl-name" style="color:{COLOR[ty]}">'
                       f'{NAME[ty]}</div><div class="pl-slots">'
                       f'{"".join(chip(t, m) for t, m in q[:LANE_CAP + 4])}</div>'
                       f'<div class="pl-count">{depth} / {LANE_CAP}</div></div>')
    svc = d["in_service"]
    svc_html = (f'{chip(*svc)} {NAME[svc[0]]} #{svc[1]}' if svc else "idle")
    out.append('<div class="pl-rx"><div class="pl-name">Receiver</div>'
               f'<div class="pl-arrow">&#8594;</div><div class="pl-box">{svc_html}</div>'
               '<div style="opacity:.7">priority 5 task: verify CRC-32, decrypt, deliver</div></div>')
    return "".join(out)


def hero_html(d: dict, run: dict) -> str:
    em = d["em"]
    if "delivered" in em:
        delay = em["delivered"] - em["sent"]
        ahead = em["ahead"]
        if run["baseline"]:
            sub = f"It waited behind {ahead} messages in the shared FIFO."
        else:
            sub = (f"{ahead} messages were already waiting. It went straight to the front "
                   f"and was delivered before {em.get('left_behind', 0)} queued Normal messages.")
        return (f'<div class="pl-hero" style="background:{COLOR["E"]}">'
                f'<h2>Emergency delivered in {delay} ms</h2><p>{html.escape(sub)}</p></div>')
    if "sent" in em:
        return (f'<div class="pl-hero" style="background:#b54548"><h2>Emergency in flight</h2>'
                f'<p>Sent at t = {em["sent"]} ms with {em["ahead"]} messages waiting.</p></div>')
    if run["pressed_at"] is not None:
        return ('<div class="pl-hero" style="background:#6b6f76"><h2>Emergency requested</h2>'
                '<p>The command task picks it up within 10 ms.</p></div>')
    return ('<div class="pl-hero" style="background:#2d3748"><h2>Normal flood running</h2>'
            '<p>Press Send Emergency at any moment.</p></div>')


def depth_chart(rows: list[dict], d: dict, baseline: bool) -> alt.Chart:
    df = pd.DataFrame(rows, columns=["t", "qE", "qS", "qN"])
    df = df.groupby("t").last().reset_index()
    if len(df) > 2500:                     # keep redraws fast on long runs
        df = df.iloc[:: len(df) // 2500 + 1]
    names = ({"qN": "Shared FIFO"} if baseline else
             {"qE": "Emergency", "qS": "System", "qN": "Normal"})
    long = df.melt("t", value_vars=list(names), var_name="q", value_name="depth")
    long["queue"] = long["q"].map(names)
    dom = list(names.values())
    rng = (["#7f7f7f"] if baseline else [COLOR["E"], COLOR["S"], COLOR["N"]])
    lines = alt.Chart(long).mark_line(interpolate="step-after").encode(
        x=alt.X("t:Q", title="time (ms)"),
        y=alt.Y("depth:Q", title="waiting"),
        color=alt.Color("queue:N", scale=alt.Scale(domain=dom, range=rng),
                        legend=alt.Legend(orient="top", title=None)))
    layers = [lines]
    if "sent" in d["em"]:
        layers.append(alt.Chart(pd.DataFrame([{"t": d["em"]["sent"]}])).mark_rule(
            color=COLOR["E"], strokeWidth=2).encode(x="t:Q"))
    return alt.layer(*layers).properties(height=190)


def ticker(rows: list[dict]) -> str:
    lines = []
    for r in rows[-9:][::-1]:
        ty = r["type"]
        color = COLOR.get(ty, "#888")
        name = NAME.get(ty, "Command")
        idt = "" if ty == "?" else f" #{r['id']}"
        retry = f" (retry {r['r']})" if r["r"] else ""
        lines.append(f'<div style="font-family:monospace;font-size:13px">'
                     f'<span style="opacity:.6">{r["t"]:>6} ms</span> '
                     f'<b style="color:{color}">{name}{idt}</b> {r["ev"]}{retry}</div>')
    return "".join(lines)


def parse_result(text: str) -> dict:
    for line in text.splitlines():
        if line.startswith("RESULT "):
            out = {}
            for kv in line.split()[1:]:
                k, _, v = kv.partition("=")
                out[k] = int(v) if v.lstrip("-").isdigit() else v
            return out
    return {}


# --------------------------------------------------------------------------
# Page
# --------------------------------------------------------------------------

st.title("PriorityLink live demo")
st.caption("A real FreeRTOS program, running now. Every number comes from its log "
           "(1 tick = 1 ms).")

with st.sidebar:
    st.header("Run")
    binary = st.text_input("Program", default_binary())
    flood = st.slider("Normal messages", 100, 2000, 1000, 100)
    pace = st.slider("One Normal every (ms)", 1, 10, 4,
                     help="The receiver needs 5 ms per message, so below 5 ms a backlog builds.")
    system = st.slider("System messages", 0, 50, 10)
    fail = st.slider("Failure injection (%)", 0, 100, 20, 5)
    baseline = st.toggle("Baseline: one shared FIFO", help="Turns the priority queues off, "
                         "to show what happens without them.")
    can_run = Path(binary).exists()
    if st.button("Start flood", type="primary", width="stretch", disabled=not can_run):
        start_run(binary, flood, pace, system, fail, baseline)
    if not can_run:
        st.warning("Program not found. Run `make` (or the CMake build) first.")
    st.divider()
    st.subheader("Backup")
    speed = st.select_slider("Replay speed", [0.5, 1.0, 2.0], 1.0)
    if st.button("Replay the recorded run", width="stretch", disabled=not SAMPLE.exists()):
        start_replay(speed)
    if st.button("Stop", width="stretch"):
        stop_run()
        st.session_state.pop("run", None)

if "history" not in st.session_state:
    st.session_state.history = {}

if "run" not in st.session_state:
    st.info("Press **Start flood** in the sidebar. While the flood runs, press **Send Emergency**.")
    st.markdown("For the comparison, run once with the priority queues and once with "
                "**Baseline: one shared FIFO** switched on: the page keeps both results.")
    st.stop()


@st.fragment(run_every=0.25)
def live_view() -> None:
    run = st.session_state.get("run")
    if run is None:
        return
    pull_rows(run)
    d = derive(run["rows"], run["baseline"])

    left, right = st.columns([3, 1])
    with right:
        pressed = run["pressed_at"] is not None or "sent" in d["em"]
        label = "Emergency sent" if pressed else "SEND EMERGENCY"
        disabled = pressed or run["mode"] == "replay" or run["done"]
        st.button(label, type="primary", width="stretch", disabled=disabled,
                  on_click=press_emergency, key="em_button")
        if run["mode"] == "replay":
            st.caption("Recorded run: the Emergency was sent at t = 2500 ms.")
        c = d["count"]
        st.metric("Time", f"{d['t']} ms")
        m1, m2 = st.columns(2)
        m1.metric("Sent", c["SENT"])
        m2.metric("Delivered", c["DELIVERED"])
        m3, m4 = st.columns(2)
        m3.metric("Retries", c["RETRIED"])
        m4.metric("Failed", c["FAILED"])
    with left:
        mode = "Baseline: one shared FIFO" if run["baseline"] else "PriorityLink: three priority queues"
        st.markdown(f"**{mode}**" + ("  (recorded run)" if run["mode"] == "replay" else ""))
        st.markdown(hero_html(d, run), unsafe_allow_html=True)
        st.markdown(lanes_html(d, run["baseline"]), unsafe_allow_html=True)

    a, b = st.columns([3, 2])
    if run["rows"]:
        a.altair_chart(depth_chart(run["rows"], d, run["baseline"]), width="stretch")
        b.markdown(ticker(run["rows"]), unsafe_allow_html=True)

    if run["done"]:
        res = parse_result(run["stdout"])
        if res and run["mode"] == "live":
            st.session_state.history[res.get("mode", "?")] = res
        st.success("Run finished. "
                   + ("ALL CHECKS PASSED" if "ALL CHECKS PASSED" in run["stdout"]
                      else "See the program output below."))
        hist = st.session_state.history
        if hist:
            rows = []
            for key, name in (("baseline", "One shared FIFO"), ("priority", "PriorityLink")):
                if key in hist:
                    h = hist[key]
                    rows.append({"design": name,
                                 "Emergency delay (ms)": h.get("emergency_delay_ms"),
                                 "messages waiting when sent": h.get("queued_ahead"),
                                 "longest System wait (ms)": h.get("max_wait_system_ms"),
                                 "longest Normal wait (ms)": h.get("max_wait_normal_ms"),
                                 "delivered": h.get("delivered"), "failed": h.get("failed")})
            st.markdown("**Results so far**")
            st.dataframe(pd.DataFrame(rows), hide_index=True, width="stretch")
            if len(rows) == 1:
                st.caption("Switch **Baseline** on (or off) and start again to compare.")
        with st.expander("Program output: acceptance checks"):
            st.code(run["stdout"] or "(no output)")
        st.caption("For charts of a whole run and the encryption view, open **Analysis** in the sidebar.")


live_view()
