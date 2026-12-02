#!/usr/bin/env bash
cd "$(dirname "$0")/.." || exit 1
source scripts/lib/gate-lib.sh
gate_begin "Breath Gate"
gate_case S0 "One sample and an expiring permit" bash tests/target/s0_skeleton.sh
gate_todo T1 "Window edges and interlocks"
gate_todo T2 "Patient dose inside and outside"
gate_todo T3 "Permit expires after sender loss"
gate_todo T4 "Window and duty on 200 traces"
gate_todo T5 "Fault holds and journal"
gate_todo T6 "Dose with prediction on held out patients"
gate_todo T7 "Controller timing report"
gate_todo T8 "Console pages in a hidden browser"
gate_end
