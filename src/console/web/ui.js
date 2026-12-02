"use strict";

const elements = Object.fromEntries(
    [...document.querySelectorAll("[id]")].map(element => [element.id, element])
);
const holdReasons = [
    "None", "Stale sample", "Outside gate window", "Cough or jump",
    "Irregular breath", "Baseline drift", "Predictor disagrees",
    "Process lost", "Operator hold"
];
const percent = new Intl.NumberFormat("en", { maximumFractionDigits: 4 });

function show(id, value) {
    if (elements[id]) elements[id].textContent = value ?? "Unavailable";
}

function windowLabel(state) {
    if (!state) return null;
    if (state.mode === 1) {
        return `${percent.format(state.phaseFromPpm / 10000)}% to ${percent.format(state.phaseToPpm / 10000)}% of breath`;
    }
    return `${state.lowMm} to ${state.highMm} mm`.replaceAll("-", "−");
}

function showState(state) {
    if (elements.lamp) {
        const lamp = state ? (state.beamOn ? "ON" : "OFF") : "unknown";
        if (elements.lamp.dataset.state !== lamp.toLowerCase()) {
            show("lamp", `Beam ${lamp}`);
            elements.lamp.dataset.state = lamp.toLowerCase();
        }
    }
    show("reason", state ? (holdReasons[state.holdReason] ?? "Unknown reason")
                         : "Waiting for controller state");
    show("mode", state ? (state.mode === 1 ? "Phase" : "Amplitude") : null);
    show("window", windowLabel(state));
    for (const id of ["samples", "accepted", "held", "stale"]) show(id, state?.[id]);
    show("duty", state ? `${percent.format(state.dutyPpm / 10000)}%` : null);
}

function showTrace(rows) {
    const canvas = elements.trace;
    if (!canvas) return;
    const ctx = canvas.getContext("2d");
    const { width, height } = canvas;
    ctx.clearRect(0, 0, width, height);
    if (!rows?.length) {
        show("trace-summary", rows ? "No transitions recorded" : "Journal unavailable");
        return;
    }
    const start = BigInt(rows[0].timeNs);
    const span = Number(BigInt(rows.at(-1).timeNs) - start);
    const y = on => on ? 18 : height - 18;
    const x = time => span > 0 ? 12 + Number(BigInt(time) - start) / span * (width - 24)
                               : width / 2;
    ctx.beginPath();
    let on = !rows[0].on;
    ctx.moveTo(x(rows[0].timeNs), y(on));
    for (const row of rows) {
        const position = x(row.timeNs);
        ctx.lineTo(position, y(on));
        ctx.lineTo(position, y(row.on));
        on = row.on;
    }
    ctx.strokeStyle = "#9cf6ca";
    ctx.lineWidth = 3;
    ctx.stroke();
    const count = rows.length === 1 ? "1 transition" : `${rows.length} transitions`;
    const last = rows.at(-1);
    const reason = holdReasons[last.reason] ?? "Unknown reason";
    show("trace-summary", `${count} · Last recorded: ${last.on ? "ON" : `OFF · ${reason}`}`);
}

async function refresh() {
    let data;
    try {
        const response = await fetch("/state", { signal: AbortSignal.timeout(1500) });
        if (response.ok) data = await response.json();
    } catch {
        data = null;
    }
    showState(data?.state);
    showTrace(data?.journal);
    setTimeout(refresh, 200);
}

refresh();
