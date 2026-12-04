"use strict";

const elements = Object.fromEntries(
    [...document.querySelectorAll("[id]")].map(element => [element.id, element])
);
const holdReasons = [
    "None", "Stale reading", "Outside gate window", "Cough or jump",
    "Irregular breath", "Baseline drift", "Predictor disagrees",
    "Process lost", "Operator hold"
];
const percent = new Intl.NumberFormat("en", { maximumFractionDigits: 1 });
const positionText = new Intl.NumberFormat("en", { maximumFractionDigits: 2 });
const pollMs = 200;
const breathSpanNs = 25_000_000_000n;
// Chart geometry in the units of the SVG view box (see therapist.html).
const chart = { left: 64, width: 1120, top: 14, height: 160, beamTop: 188, beamHeight: 18 };
const sampleGapNs = BigInt(3 * pollMs) * 1_000_000n;
let breathPoints = [];
let beamOffSince;
let firstBeamTransition;
let previousSampleCount;
let refreshing = false;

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
    const y = on => on ? 16 : height - 16;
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
    ctx.strokeStyle = getComputedStyle(document.documentElement).getPropertyValue("--accent").trim();
    ctx.lineWidth = 4;
    ctx.stroke();
    const count = rows.length === 1 ? "1 transition" : `${rows.length} transitions`;
    const last = rows.at(-1);
    const reason = holdReasons[last.reason] ?? "Unknown reason";
    show("trace-summary", `${count} · Last recorded: ${last.on ? "ON" : `OFF · ${reason}`}`);
}

function setAttributes(element, values) {
    for (const [name, value] of Object.entries(values)) element.setAttribute(name, value);
}

function showBeamHistory(journal, state, start, end, x) {
    const lane = elements["breath-beam"];
    lane.replaceChildren();
    if (!journal) {
        beamOffSince = firstBeamTransition = undefined;
        return;
    }
    const first = journal.length ? BigInt(journal[0].timeNs) : undefined;
    if (firstBeamTransition !== undefined && firstBeamTransition !== first)
        beamOffSince = undefined;
    firstBeamTransition = first;
    if (first === undefined) {
        if (state.beamOn) return;
        beamOffSince ??= end;
    }
    const knownStart = beamOffSince ?? first;
    let from = knownStart > start ? knownStart : start;
    let on = false;

    function drawUntil(time) {
        if (time <= from) return;
        const rect = document.createElementNS(lane.namespaceURI, "rect");
        setAttributes(rect, {
            x: x(from), y: chart.beamTop, width: x(time) - x(from), height: chart.beamHeight,
            class: on ? "beam-on" : "beam-off"
        });
        lane.append(rect);
        from = time;
    }

    for (const row of journal) {
        const time = BigInt(row.timeNs);
        if (time > end) break;
        drawUntil(time);
        on = row.on;
    }
    drawUntil(end);
}

function showBreath(state, journal) {
    if (!elements.breath) return;
    const band = elements["breath-band"];
    const line = elements["breath-line"];
    const latest = elements["breath-latest"];
    const highLabel = elements["breath-high"];
    const lowLabel = elements["breath-low"];
    if (!state || state.observedNs === "0") {
        breathPoints = [];
        beamOffSince = firstBeamTransition = undefined;
        band.setAttribute("height", 0);
        line.setAttribute("d", "");
        latest.setAttribute("visibility", "hidden");
        latest.removeAttribute("data-capture-ns");
        highLabel.textContent = lowLabel.textContent = "";
        elements["breath-beam"].replaceChildren();
        show("breath-summary", "Waiting for controller state");
        return;
    }

    const end = BigInt(state.observedNs);
    const start = end - breathSpanNs;
    const count = BigInt(state.samples);
    if (count < previousSampleCount) {
        breathPoints = [];
        beamOffSince = firstBeamTransition = undefined;
    }
    previousSampleCount = count;

    const capture = BigInt(state.lastCaptureNs);
    if (capture && capture >= start && capture <= end && capture !== breathPoints.at(-1)?.time) {
        breathPoints.push({ time: capture, mm: state.lastSampleMm });
    }
    breathPoints = breathPoints.filter(point => point.time >= start);
    const positions = breathPoints.map(point => point.mm);
    const low = Math.min(state.lowMm, ...positions);
    const high = Math.max(state.highMm, ...positions);
    const padding = Math.max(0.5, (high - low) * 0.1);
    const x = time => chart.left + Number(time - start) / Number(breathSpanNs) * chart.width;
    const y = mm => chart.top + (high + padding - mm) / (high - low + 2 * padding) * chart.height;
    const highY = y(state.highMm);
    const lowY = y(state.lowMm);
    setAttributes(band, { y: highY, height: lowY - highY });
    setAttributes(highLabel, { y: highY + 3 });
    setAttributes(lowLabel, { y: Math.max(lowY, highY + 12) + 3 });
    highLabel.textContent = positionText.format(state.highMm);
    lowLabel.textContent = state.lowMm === state.highMm ? "" : positionText.format(state.lowMm);

    line.setAttribute("d", breathPoints.map((point, index) => {
        const connected = index > 0 && point.time - breathPoints[index - 1].time <= sampleGapNs;
        return `${connected ? "L" : "M"} ${x(point.time)} ${y(point.mm)}`;
    }).join(" "));
    const last = breathPoints.at(-1);
    if (last) {
        setAttributes(latest, {
            cx: x(last.time), cy: y(last.mm), visibility: "visible", "data-capture-ns": last.time
        });
        show("breath-summary", `Last reading: ${positionText.format(last.mm)} mm`);
    } else {
        latest.setAttribute("visibility", "hidden");
        latest.removeAttribute("data-capture-ns");
        show("breath-summary", capture ? "No samples in the last 25 seconds" : "Waiting for a sample");
    }
    showBeamHistory(journal, state, start, end, x);
}

async function refresh() {
    if (refreshing) return;
    refreshing = true;
    let data;
    try {
        const response = await fetch("/state", { signal: AbortSignal.timeout(1500) });
        if (response.ok) data = await response.json();
    } catch {
        data = null;
    } finally {
        refreshing = false;
    }
    showState(data?.state);
    showTrace(data?.journal);
    showBreath(data?.state, data?.journal);
}

refresh();
setInterval(refresh, pollMs);
