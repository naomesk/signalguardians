"""PriorityLink visualizer (module M9).

Runs the real FreeRTOS build (or loads a saved JSON log) and shows what
the kernel did: queue backlog per priority lane, each message's life from
SENT to DELIVERED / FAILED, retries with backoff, and how fast the
Emergency alarm got through. Every number comes from the log's tick
timestamps (1 tick = 1 ms); nothing is simulated here.

    pip install -r visualizer/requirements.txt
    make                                  # builds build/prioritylink
    streamlit run visualizer/app.py
"""

from __future__ import annotations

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
TYPE_NAME = {"E": "Emergency", "S": "System", "N": "Normal"}
TYPE_COLOR = {"Emergency": "#d62728", "System": "#ff7f0e", "Normal": "#1f77b4"}
LANES = ["Emergency", "System", "Normal"]


# --------------------------------------------------------------------------
# Running the FreeRTOS build and reading its log
# --------------------------------------------------------------------------

def default_binary() -> str:
    candidates = [
        ROOT / "build" / "prioritylink",
        ROOT / "build" / "Release" / "prioritylink.exe",
        ROOT / "build" / "Debug" / "prioritylink.exe",
        ROOT / "build" / "prioritylink.exe",
        ROOT / "build-win" / "Release" / "prioritylink.exe",
    ]
    for c in candidates:
        if c.exists():
            return str(c)
    return str(candidates[0 if platform.system() != "Windows" else 1])


def parse_result(stdout: str) -> dict:
    """The `RESULT key=value ...` line printed by the monitor task."""
    for line in stdout.splitlines():
        if line.startswith("RESULT "):
            out = {}
            for kv in line.split()[1:]:
                k, _, v = kv.partition("=")
                try:
                    out[k] = int(v)
                except ValueError:
                    out[k] = v
            return out
    return {}


@st.cache_data(show_spinner=False)
def run_build(binary: str, flood: int, system: int, interval: int,
              em_delay: int, fail: int, baseline: bool) -> tuple[pd.DataFrame, dict, str]:
    with tempfile.TemporaryDirectory() as tmp:
        log = os.path.join(tmp, "run.jsonl")
        cmd = [binary, "--json", "--log", log,
               "--flood", str(flood), "--system", str(system),
               "--flood-interval-ms", str(interval),
               "--emergency-delay-ms", str(em_delay),
               "--fail-percent", str(fail)]
        if baseline:
            cmd.append("--baseline")
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
        with open(log, encoding="utf-8") as f:
            df = read_jsonl(f.read())
    return df, parse_result(proc.stdout), proc.stdout


def read_jsonl(text: str) -> pd.DataFrame:
    rows = [json.loads(l) for l in text.splitlines() if l.strip().startswith("{")]
    df = pd.DataFrame(rows)
    if df.empty:
        return df
    df["lane"] = df["type"].map(TYPE_NAME).fillna("Command")
    df["queued"] = df["qE"] + df["qS"] + df["qN"]
    return df


def lifecycles(df: pd.DataFrame) -> pd.DataFrame:
    """One row per message: first SENT tick to final DELIVERED/FAILED tick."""
    msgs = df[df["lane"] != "Command"]
    rows = []
    for (lane, mid), g in msgs.groupby(["lane", "id"]):
        sent = g.loc[g["ev"] == "SENT", "t"]
        end = g.loc[g["ev"].isin(["DELIVERED", "FAILED"]), ["t", "ev"]]
        if sent.empty:
            continue
        outcome = end["ev"].iloc[-1] if not end.empty else "IN FLIGHT"
        t_end = int(end["t"].iloc[-1]) if not end.empty else int(df["t"].max())
        rows.append({
            "lane": lane, "id": int(mid), "sent": int(sent.iloc[0]),
            "end": t_end, "wait_ms": t_end - int(sent.iloc[0]),
            "retries": int((g["ev"] == "RETRIED").sum()), "outcome": outcome,
        })
    return pd.DataFrame(rows)


def emergency_stats(df: pd.DataFrame) -> dict:
    em = df[df["lane"] == "Emergency"]
    sent = em.loc[em["ev"] == "SENT"]
    done = em.loc[em["ev"] == "DELIVERED"]
    if sent.empty:
        return {}
    out = {"sent": int(sent["t"].iloc[0]), "ahead": int(sent["queued"].iloc[0])}
    if not done.empty:
        out["delivered"] = int(done["t"].iloc[0])
        out["delay"] = out["delivered"] - out["sent"]
    return out


def hex_to_text(px: str) -> str:
    try:
        return bytes.fromhex(px).decode("utf-8", errors="replace")
    except ValueError:
        return ""


# --------------------------------------------------------------------------
# Charts
# --------------------------------------------------------------------------

def depth_chart(df: pd.DataFrame, em: dict, upto: int | None = None) -> alt.Chart:
    d = df[["t", "qE", "qS", "qN"]].rename(
        columns={"qE": "Emergency", "qS": "System", "qN": "Normal"})
    d = d.groupby("t").last().reset_index()
    if upto is not None:
        d = d[d["t"] <= upto]
    long = d.melt("t", var_name="lane", value_name="depth")
    base = alt.Chart(long).mark_line(interpolate="step-after").encode(
        x=alt.X("t:Q", title="time (ms = ticks)"),
        y=alt.Y("depth:Q", title="messages waiting"),
        color=alt.Color("lane:N", scale=alt.Scale(domain=LANES,
                        range=[TYPE_COLOR[l] for l in LANES])),
        tooltip=["t", "lane", "depth"])
    layers = [base]
    if em.get("sent") is not None and (upto is None or em["sent"] <= upto):
        rule = pd.DataFrame([{"t": em["sent"], "label": "Emergency sent"}])
        layers.append(alt.Chart(rule).mark_rule(color=TYPE_COLOR["Emergency"],
                      strokeDash=[4, 3]).encode(x="t:Q", tooltip=["label", "t"]))
    return alt.layer(*layers).properties(height=260)


def timeline_chart(life: pd.DataFrame) -> alt.Chart:
    life = life.sort_values(["sent", "lane"]).reset_index(drop=True)
    life["row"] = life.index
    life = life.copy()
    bars = alt.Chart(life).mark_bar(height=3).encode(
        x=alt.X("sent:Q", title="time (ms)"), x2="end:Q",
        y=alt.Y("row:O", axis=None, title="messages (in send order)"),
        color=alt.Color("lane:N", scale=alt.Scale(domain=LANES,
                        range=[TYPE_COLOR[l] for l in LANES])),
        opacity=alt.condition(alt.datum.outcome == "FAILED", alt.value(0.35), alt.value(1)),
        tooltip=["lane", "id", "sent", "end", "wait_ms", "retries", "outcome"])
    em = life[life["lane"] == "Emergency"]
    marks = alt.Chart(em).mark_point(shape="triangle-right", size=160, filled=True,
                                     color=TYPE_COLOR["Emergency"]).encode(
        x="end:Q", y="row:O", tooltip=["lane", "id", "sent", "end", "wait_ms"])
    return alt.layer(bars, marks).properties(height=320)


def lane_snapshot(df: pd.DataFrame, tick: int) -> alt.Chart:
    row = df[df["t"] <= tick].tail(1)
    vals = ({"Emergency": 0, "System": 0, "Normal": 0} if row.empty else
            {"Emergency": int(row["qE"].iloc[0]), "System": int(row["qS"].iloc[0]),
             "Normal": int(row["qN"].iloc[0])})
    d = pd.DataFrame({"lane": LANES, "depth": [vals[l] for l in LANES]})
    return alt.Chart(d).mark_bar().encode(
        y=alt.Y("lane:N", sort=LANES, title=None),
        x=alt.X("depth:Q", scale=alt.Scale(domain=[0, max(48, int(df["queued"].max()))]),
                title="messages waiting"),
        color=alt.Color("lane:N", legend=None, scale=alt.Scale(
            domain=LANES, range=[TYPE_COLOR[l] for l in LANES])),
        tooltip=["lane", "depth"]).properties(height=140)


# --------------------------------------------------------------------------
# Page
# --------------------------------------------------------------------------

st.set_page_config(page_title="PriorityLink visualizer", layout="wide")
st.title("PriorityLink: FreeRTOS message priority, live")
st.caption("Team 3 Signal Guardian. Every value below is read from the "
           "FreeRTOS log (1 tick = 1 ms).")

with st.sidebar:
    st.header("Source")
    source = st.radio("Data", ["Run the FreeRTOS build", "Load a JSON log"],
                      label_visibility="collapsed")
    if source == "Run the FreeRTOS build":
        binary = st.text_input("Build to run", default_binary())
        st.header("Scenario")
        flood = st.slider("Normal messages (flood)", 10, 1000, 100, 10)
        interval = st.slider("Flood pace (ms between Normal)", 1, 10, 2)
        system = st.slider("System messages", 0, 50, 10)
        em_delay = st.slider("Emergency sent at (ms)", 10, 1000, 100, 10,
                             help="When the audience 'presses the button'.")
        fail = st.slider("Failure injection (%)", 0, 100, 20, 5)
        baseline = st.toggle("Baseline: one shared FIFO (no priority lanes)")
        go = st.button("Run", type="primary", width="stretch")
    else:
        up = st.file_uploader("run.jsonl (from `make demo` or --json --log)",
                              type=["jsonl", "json", "txt"])

if source == "Run the FreeRTOS build":
    if go:
        st.session_state["params"] = (binary, flood, system, interval,
                                      em_delay, fail, baseline)
    params = st.session_state.get("params")
    if params is None:
        st.info("Choose a scenario in the sidebar and press **Run**. "
                "Build the program first with `make` (Linux/WSL) or CMake (Windows).")
        st.stop()
    if not Path(params[0]).exists():
        st.error(f"Build not found: {params[0]}. Run `make` in the repository root first.")
        st.stop()
    with st.spinner("FreeRTOS is running the scenario..."):
        df, result, stdout = run_build(*params)
    mode = "Baseline FIFO" if params[6] else "Priority lanes"
else:
    if up is None:
        st.info("Upload a JSON log, or switch to *Run the FreeRTOS build*.")
        st.stop()
    df = read_jsonl(up.getvalue().decode("utf-8"))
    result, stdout = {}, ""
    mode = "Loaded log"

if df.empty:
    st.error("The log is empty.")
    st.stop()

life = lifecycles(df)
em = emergency_stats(df)

tab_live, tab_overview, tab_compare, tab_security, tab_raw = st.tabs(
    ["Replay", "Overview", "Baseline vs PriorityLink", "Encryption", "Log"])

# ---- Replay ---------------------------------------------------------------
with tab_live:
    t_max = int(df["t"].max())
    c1, c2 = st.columns([3, 1])
    with c2:
        speed = st.select_slider("Replay speed", [0.25, 0.5, 1.0, 2.0, 4.0], value=1.0)
        play = st.button("Play", width="stretch")
    with c1:
        start = min(t_max, em.get("sent", t_max) + 1)
        tick = st.slider("Tick (ms)", 0, t_max, start,
                         help="Opens just after the Emergency was sent.")
    snap = st.empty()
    feed = st.empty()

    def draw(t: int) -> None:
        with snap.container():
            a, b = st.columns([1, 2])
            a.altair_chart(lane_snapshot(df, t), width="stretch")
            b.altair_chart(depth_chart(df, em, upto=t), width="stretch")
        recent = df[df["t"] <= t].tail(12)[["t", "lane", "ev", "id", "r", "qE", "qS", "qN"]]
        feed.dataframe(recent.iloc[::-1], hide_index=True, width="stretch")

    if play:
        step = max(1, t_max // 120)
        for t in range(0, t_max + step, step):
            draw(min(t, t_max))
            time.sleep(0.05 / speed)
    else:
        draw(tick)

# ---- Overview -------------------------------------------------------------
with tab_overview:
    st.subheader(mode)
    k = st.columns(5)
    k[0].metric("Emergency delay", f"{em['delay']} ms" if "delay" in em else "n/a")
    k[1].metric("Queued ahead of it", em.get("ahead", "n/a"))
    k[2].metric("Delivered", int((life["outcome"] == "DELIVERED").sum()))
    k[3].metric("Failed after 3 retries", int((life["outcome"] == "FAILED").sum()))
    k[4].metric("Retry attempts", int((df["ev"] == "RETRIED").sum()))

    st.markdown("**Backlog per priority lane**")
    st.altair_chart(depth_chart(df, em), width="stretch")

    st.markdown("**Each message from SENT to DELIVERED / FAILED** "
                "(faded = failed after 3 retries)")
    st.altair_chart(timeline_chart(life), width="stretch")

    st.markdown("**Wait time by lane**")
    w = life.groupby("lane")["wait_ms"].agg(["count", "mean", "max"]).round(1)
    st.dataframe(w.reindex([l for l in LANES if l in w.index]), width="stretch")

    retried = life[life["retries"] > 0].sort_values("sent")
    if not retried.empty:
        st.markdown("**Retries** (backoff 10, 20, 40 ms; Emergency retried at once)")
        st.dataframe(retried[["lane", "id", "sent", "end", "retries", "outcome"]],
                     hide_index=True, width="stretch")

    if stdout:
        with st.expander("Program output (acceptance checks)"):
            st.code(stdout)

# ---- Compare --------------------------------------------------------------
with tab_compare:
    st.markdown("Runs the **same scenario twice** with no failure injection: "
                "once with one shared FIFO, once with PriorityLink's three lanes.")
    if source != "Run the FreeRTOS build":
        st.info("Comparison needs the build: switch the source to *Run the FreeRTOS build*.")
    elif st.button("Run comparison"):
        b, f, s, i, e, _, _ = st.session_state["params"]
        rows, frames = [], {}
        for name, base in [("Baseline FIFO", True), ("PriorityLink", False)]:
            d, r, _ = run_build(b, f, s, i, e, 0, base)
            frames[name] = d
            es = emergency_stats(d)
            lf = lifecycles(d)
            rows.append({"design": name,
                         "Emergency delay (ms)": es.get("delay"),
                         "queued ahead": es.get("ahead"),
                         "max Normal wait (ms)": int(lf.loc[lf.lane == "Normal", "wait_ms"].max()),
                         "max System wait (ms)": int(lf.loc[lf.lane == "System", "wait_ms"].max())
                         if (lf.lane == "System").any() else None})
        res = pd.DataFrame(rows)
        st.dataframe(res, hide_index=True, width="stretch")
        st.altair_chart(alt.Chart(res).mark_bar().encode(
            x=alt.X("Emergency delay (ms):Q"), y=alt.Y("design:N", title=None),
            color=alt.Color("design:N", legend=None,
                            scale=alt.Scale(range=["#7f7f7f", "#d62728"]))
        ).properties(height=120), width="stretch")
        c1, c2 = st.columns(2)
        for col, name in zip((c1, c2), frames):
            col.markdown(f"**{name}**")
            col.altair_chart(depth_chart(frames[name], emergency_stats(frames[name])),
                             width="stretch")

# ---- Encryption -----------------------------------------------------------
with tab_security:
    st.markdown("Payload bytes as logged: **sealed** (XOR-encrypted) when sent, "
                "**decrypted** at delivery after the CRC-32 check.")
    ids = sorted(life["id"].tolist())
    pick = st.selectbox("Message id", ids, index=ids.index(777) if 777 in ids else 0)
    m = df[(df["id"] == pick) & df["ev"].isin(["SENT", "DELIVERED"])]
    for _, r in m.iterrows():
        st.markdown(f"**{r['ev']}** at t={r['t']} ms")
        st.code(f"hex : {r['px']}\ntext: {hex_to_text(r['px'])}")

# ---- Raw log --------------------------------------------------------------
with tab_raw:
    evs = st.multiselect("Events", sorted(df["ev"].unique()), default=sorted(df["ev"].unique()))
    st.dataframe(df[df["ev"].isin(evs)].drop(columns=["px"]), hide_index=True,
                 width="stretch")
    st.download_button("Download this log (JSONL)",
                       df.drop(columns=["lane", "queued"]).to_json(orient="records", lines=True),
                       "run.jsonl")
