"""PriorityLink visualizer (module M9): entry point.

    make                                   # builds build/prioritylink
    pip install -r visualizer/requirements.txt
    streamlit run visualizer/app.py        # or: make viz

Pages:
  Live demo  - runs the FreeRTOS build, live queues, Send Emergency button
  Analysis   - charts of a whole run, baseline comparison, encryption view
"""
from pathlib import Path

import streamlit as st

HERE = Path(__file__).resolve().parent

st.set_page_config(page_title="PriorityLink", layout="wide")
st.navigation([
    st.Page(HERE / "live.py", title="Live demo", default=True),
    st.Page(HERE / "analysis.py", title="Analysis"),
]).run()
