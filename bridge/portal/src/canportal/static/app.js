const $ = (id) => document.getElementById(id);
const number = new Intl.NumberFormat("de-DE");
const HIGHLIGHT_MS = 800;
const PORTAL_SILENT_MS = 2000;

let state = null;
let lastMessage = 0;

/** Creates an element. Everything from the bus or from files only ever becomes text. */
function el(tag, props = {}, ...children) {
    const node = Object.assign(document.createElement(tag), props);
    node.append(...children);
    return node;
}

const hexId = (entry) => entry.id.toString(16).toUpperCase().padStart(entry.ext ? 8 : 3, "0");
const pairs = (data) => (data.match(/../g) ?? []).map((byte) => byte.toUpperCase());

function setText(node, text) {
    if (node.textContent !== text) node.textContent = text;
}

/** Rebuilds a list only if its content changed, otherwise buttons would lose the focus. */
function fill(node, key, build) {
    const text = JSON.stringify(key);
    if (node.dataset.key === text) return;
    node.dataset.key = text;
    node.replaceChildren(...build());
}

async function api(method, path, body) {
    let response;
    try {
        response = await fetch(path, {
            method,
            body: body instanceof Blob || body === undefined ? body : JSON.stringify(body),
        });
    } catch {
        throw new Error("Der Portal-Dienst antwortet nicht");
    }
    if (response.status === 401) {
        location.href = "/login";
        throw new Error("Bitte neu anmelden");
    }
    if (!response.ok) {
        const text = await response.text();
        let message = `Fehler ${response.status}, Einzelheiten stehen im Protokoll des Dienstes`;
        try {
            message = JSON.parse(text).error;
        } catch {
            if (response.status < 500) message = text;
        }
        throw new Error(message);
    }
    return response.json();
}

/** Runs an action and shows its error next to the control. */
async function attempt(errorId, action) {
    setText($(errorId), "");
    try {
        await action();
        return true;
    } catch (error) {
        setText($(errorId), error.message);
        return false;
    }
}

function confirmed(title, text, yes) {
    const dialog = $("confirm");
    setText($("confirm-title"), title);
    setText($("confirm-text"), text);
    setText($("confirm-yes"), yes);
    dialog.returnValue = "";
    dialog.showModal();
    return new Promise((resolve) => {
        dialog.addEventListener("close", () => resolve(dialog.returnValue === "yes"), { once: true });
    });
}

// ------------------------------------------------------------------ table --

const rows = new Map();
let tableId = null;
let newest = 0;

const sortKey = (row) => (row.ext ? 2 ** 29 : 0) + row.id;

function updateTable(message) {
    if (message.full || message.table !== tableId) {
        rows.clear();
        $("rows").replaceChildren();
        tableId = message.table;
        newest = 0;
    }
    const now = performance.now();
    for (const data of message.rows) {
        const key = sortKey(data);
        let row = rows.get(key);
        if (!row) {
            row = createRow(key);
            rows.set(key, row);
        }
        updateRow(row, data, now);
        newest = Math.max(newest, data.time);
    }
    for (const row of rows.values()) {
        for (const byte of row.bytes) {
            if (byte.until && byte.until < now) {
                byte.until = 0;
                byte.node.classList.remove("changed");
            }
        }
        // Silent for much longer than usual
        const limit = Math.max(2, 5 * (row.data.period ?? 0));
        row.node.classList.toggle("stale", newest - row.data.time > limit || (!state.connected && !state.replay.name));
    }
    applyFilter();
}

function createRow(key) {
    const cell = (className) => {
        const td = el("td", { className });
        td.setAttribute("role", "cell");
        return td;
    };
    const cells = {
        id: cell("id"),
        data: cell("bytes"),
        meaning: cell("meaning"),
        period: cell("num period"),
        count: cell("num count"),
    };
    const node = el("tr", {}, ...Object.values(cells));
    node.setAttribute("role", "row");
    const next = [...rows.entries()].filter(([k]) => k > key).sort(([a], [b]) => a - b)[0];
    $("rows").insertBefore(node, next ? next[1].node : null);
    return { node, cells, bytes: [], data: null };
}

function updateRow(row, data, now) {
    const { cells } = row;
    if (!row.data || row.data.tx !== data.tx) {
        cells.id.replaceChildren(hexId(data));
        if (data.tx) cells.id.append(el("span", { className: "sent", textContent: "gesendet" }));
    }
    const bytes = data.rtr ? ["Anforderung"] : pairs(data.data);
    if (bytes.length !== row.bytes.length || row.data?.rtr !== data.rtr) {
        row.bytes = bytes.map(() => ({ node: el("span"), until: 0 }));
        cells.data.replaceChildren(...row.bytes.map((byte) => byte.node));
    }
    bytes.forEach((text, i) => {
        const byte = row.bytes[i];
        setText(byte.node, text);
        if (data.changed & (1 << i)) {
            byte.until = now + HIGHLIGHT_MS;
            byte.node.classList.add("changed");
        }
    });
    fill(cells.meaning, [data.name, data.signals], () => [
        ...(data.name ? [el("strong", { textContent: data.name })] : []),
        ...data.signals.map(([name, value, unit]) =>
            el("span", {}, `${name} `, el("b", { textContent: `${value} ${unit}`.trim() })),
        ),
    ]);
    setText(cells.period, data.period === null ? "einmalig" : `${number.format(Math.round(data.period * 1000))} ms`);
    setText(cells.count, `${number.format(data.count)}×`);
    row.data = data;
}

function applyFilter() {
    const wanted = $("filter").value.trim().toLowerCase().replace(/^0x/, "");
    let visible = 0;
    for (const { node, data } of rows.values()) {
        const match = hexId(data).toLowerCase().includes(wanted) || (data.name ?? "").toLowerCase().includes(wanted);
        node.hidden = !match;
        visible += match;
    }
    let text = "";
    if (!visible) {
        if (rows.size) text = "Kein Rahmen passt zum Filter.";
        else if (state?.connected || state?.replay.name) text = "Noch kein Rahmen empfangen.";
        else text = "Kein Gerät verbunden.";
    }
    setText($("empty"), text);
}

// ------------------------------------------------------------------ state --

const LINK_LOSSES = [
    ["controller", "Verloren im CAN-Controller", "mindestens "],
    ["firmware", "Verloren im Gerät", ""],
    ["link", "Verloren auf der Strecke", ""],
];

function badge(node, text, kind) {
    node.hidden = !text;
    setText(node, text);
    node.className = `badge ${kind}`;
}

function updateState() {
    const { connected, device, status, losses, replay, recording } = state;
    const lost = losses.controller + losses.firmware + losses.link;
    const writable = status?.state === "WRITE";

    const linkName = device?.simulated ? "Simulator" : state.link;
    badge($("connection"), connected ? `Verbunden: ${linkName}` : "Nicht verbunden", connected ? "good" : "bad");
    badge(
        $("lost"),
        `${number.format(lost)} verloren${losses.interruptions ? `, ${losses.interruptions} Abbrüche` : ""}`.replace(", 1 Abbrüche", ", 1 Abbruch"),
        lost || losses.interruptions ? "bad" : "neutral",
    );
    if (writable) badge($("lock-state"), `Schreiben frei, noch ${Math.ceil(status.remaining_ms / 1000)} s`, "warn");
    else if (status?.state === "FAULT") badge($("lock-state"), "Störung am CAN-Controller", "bad");
    else badge($("lock-state"), connected ? "Nur lesen" : "", "neutral");
    $("lock").hidden = !writable;

    $("banner-device").hidden = connected;
    setText($("banner-device"), `Kein Gerät verbunden: ${state.problem || "Verbindung wird aufgebaut"}.${rows.size && !replay.name ? " Die Tabelle zeigt den letzten Stand." : ""}`);
    $("banner-simulation").hidden = !state.simulated;
    $("banner-replay").hidden = !replay.name;
    if (replay.name) {
        const simulated = replay.name.includes("SIMULATION") ? " Sie stammt aus der Simulation." : "";
        const progress = replay.error || (replay.running ? "läuft" : "ist zu Ende");
        setText($("replay-text"), `Aufzeichnung, kein Live-Bild: ${replay.name} (${progress}).${simulated}`);
    }
    $("table-full").hidden = !state.table_full;

    fillFacts(connected, device, status, losses);
    updateWriting(connected, status, writable);

    $("record").disabled = !connected && !recording.name;
    setText($("record"), recording.name ? "Aufzeichnung beenden" : "Aufzeichnung starten");
    setText($("record-state"), recording.name ? `Läuft: ${number.format(recording.count)} Rahmen in ${recording.name}` : "");
    if (recording.error) setText($("record-error"), recording.error);
}

function fillFacts(connected, device, status, losses) {
    const facts = connected
        ? [
              ["Firmware", device.firmware],
              ["Bitrate", `${number.format(device.bitrate / 1000)} kBit/s`],
              ["Rahmen je Sekunde", number.format(state.rate)],
              ["Zustand am Bus", status.bus, status.bus !== "aktiv"],
              ["Fehlerzähler senden / empfangen", `${status.tec} / ${status.rec}`],
              ["Gesendet / fehlgeschlagen", `${number.format(status.tx_ok)} / ${number.format(status.tx_err)}`, status.tx_err > 0],
          ]
        : [];
    facts.push(["Empfangen", number.format(state.received)]);
    for (const [key, label, prefix] of LINK_LOSSES) {
        facts.push([label, (losses[key] ? prefix : "") + number.format(losses[key]), losses[key] > 0]);
    }
    facts.push(["Verbindungsabbrüche", number.format(losses.interruptions), losses.interruptions > 0]);
    fill($("facts"), facts, () =>
        facts.flatMap(([label, value, bad]) => [
            el("dt", { textContent: label }),
            el("dd", { textContent: value, className: bad ? "bad" : "" }),
        ]),
    );
}

function updateWriting(connected, status, writable) {
    let hint = "Kein Gerät verbunden.";
    if (writable) hint = "Schreiben ist frei. Zum Ändern der Liste erst sperren.";
    else if (connected) hint = `Gesperrt (${status.reason}). Die Sperre sitzt im Gerät und gilt nach jedem Start.`;
    setText($("write-hint"), hint);

    const listLocked = !connected || writable;
    for (const control of $("allow-form").elements) control.disabled = listLocked;
    for (const control of $("arm-form").elements) control.disabled = listLocked || !state.allow.length;
    for (const control of $("send-form").elements) control.disabled = !writable;

    fill($("allow"), [state.allow, listLocked, connected], () =>
        state.allow.length
            ? state.allow.map((entry) => {
                  const remove = el("button", { type: "button", textContent: "Entfernen", disabled: listLocked });
                  remove.setAttribute("aria-label", `${hexId(entry)} entfernen`);
                  remove.addEventListener("click", () =>
                      attempt("allow-error", () => saveAllow(state.allow.filter((other) => other !== entry && sortKey(other) !== sortKey(entry)))),
                  );
                  return el("li", {}, el("span", {}, el("strong", { className: "mono", textContent: hexId(entry) }), `, höchstens ${entry.rate} je Sekunde`), remove);
              })
            : connected ? [el("li", {}, el("span", { textContent: "Leer. Ohne Eintrag lässt sich nichts senden." }))] : [],
    );

    const target = $("send-form").elements.target;
    const chosen = target.value;
    fill(target, state.allow.map(sortKey), () =>
        state.allow.map((entry) => el("option", { value: String(sortKey(entry)), textContent: hexId(entry) })),
    );
    if ([...target.options].some((option) => option.value === chosen)) target.value = chosen;

    fill($("cyclic"), state.cyclic, () =>
        state.cyclic.map((entry) => {
            const stop = el("button", { type: "button", textContent: "Anhalten" });
            stop.addEventListener("click", () =>
                attempt("send-error", () => api("POST", "/api/cyclic/stop", { id: entry.id, ext: entry.ext })),
            );
            return el(
                "li", {},
                el("span", {}, el("strong", { className: "mono", textContent: hexId(entry) }), ` alle ${entry.period_ms} ms`,
                    el("small", { className: "mono", textContent: pairs(entry.data).join(" ") || "ohne Daten" })),
                stop,
            );
        }),
    );
    if (state.cyclic_error !== updateWriting.lastError) {
        updateWriting.lastError = state.cyclic_error;
        setText($("send-error"), state.cyclic_error);
        if (state.cyclic_error) setText($("send-ok"), "");
    }
}

// ---------------------------------------------------------------- writing --

function saveAllow(entries) {
    return api("POST", "/api/allow", { entries });
}

$("allow-form").addEventListener("submit", (event) => {
    event.preventDefault();
    const { id, ext, rate } = event.target.elements;
    const entry = { id: parseInt(id.value, 16), ext: ext.checked, rate: Number(rate.value) };
    attempt("allow-error", async () => {
        if (entry.id > (entry.ext ? 0x1fffffff : 0x7ff)) {
            throw new Error(entry.ext ? "Eine 29-Bit-ID geht bis 1FFFFFFF" : "Eine 11-Bit-ID geht bis 7FF. Für längere IDs 29-Bit-ID ankreuzen");
        }
        await saveAllow([...state.allow.filter((other) => sortKey(other) !== sortKey(entry)), entry]);
        event.target.reset();
        rate.value = entry.rate;
    });
});

$("arm-form").addEventListener("submit", async (event) => {
    event.preventDefault();
    const { seconds, silent } = event.target.elements;
    const ids = state.allow.map(hexId).join(", ");
    const duration = seconds.selectedOptions[0].textContent;
    const warning = silent.checked ? "\n\nDie Prüfung auf Verkehr am Bus ist abgeschaltet. Nur für den Labortisch." : "";
    const yes = await confirmed(
        "Schreiben freischalten?",
        `Das Gerät nimmt dann aktiv am Bus teil und darf ${duration} lang diese IDs senden: ${ids}.${warning}`,
        "Freischalten",
    );
    if (yes) {
        await attempt("arm-error", () =>
            api("POST", "/api/arm", { seconds: Number(seconds.value), silent_bus: silent.checked }));
    }
});

$("lock").addEventListener("click", () => attempt("arm-error", () => api("POST", "/api/lock")));

$("send-form").addEventListener("submit", async (event) => {
    event.preventDefault();
    const { target, data, period } = event.target.elements;
    const entry = state.allow.find((other) => String(sortKey(other)) === target.value);
    if (!entry) return;
    const frame = { id: entry.id, ext: entry.ext, data: data.value.replace(/\s/g, "") };
    const cyclic = event.submitter?.name === "cyclic";
    setText($("send-ok"), "");
    const done = await attempt("send-error", () =>
        cyclic
            ? api("POST", "/api/cyclic", { ...frame, period_ms: Number(period.value) })
            : api("POST", "/api/send", frame));
    if (done && !cyclic) setText($("send-ok"), `${hexId(entry)} vom Gerät angenommen`);
});

const EVENTS = {
    allow: "Liste gesetzt",
    arm: "Freischalten angefordert",
    lock: "Gesperrt",
    request: "Senden angefordert",
    refused: "Abgelehnt",
    on_bus: "Auf dem Bus",
};

async function updateLog() {
    if (!$("log").open || !lastMessage) return;
    const entries = await api("GET", "/api/writes").catch(() => null);
    if (!entries) return;
    fill($("log-rows"), entries, () =>
        entries.length
            ? entries.map((entry) => {
                  const time = new Date(entry.time * 1000).toLocaleTimeString("de-DE", { hour: "2-digit", minute: "2-digit", second: "2-digit", fractionalSecondDigits: 3 });
                  const frame = entry.id === undefined ? "" : ` ${hexId(entry)} ${pairs(entry.data).join(" ")}`;
                  const reason = entry.reason ? ` (${entry.reason})` : "";
                  return el("li", { textContent: `${time} ${EVENTS[entry.event] ?? entry.event}${frame}${reason}` });
              })
            : [el("li", { textContent: "Noch nichts geschrieben." })],
    );
}
$("log").addEventListener("toggle", updateLog);
setInterval(updateLog, 1000);

// ------------------------------------------------------------- recordings --

async function updateRecordings() {
    const entries = await api("GET", "/api/recordings");
    fill($("recordings"), entries, () => entries.map(recordingItem));
}

function recordingItem(entry) {
    const lost = entry.lost ? entry.lost.controller + entry.lost.firmware + entry.lost.link : null;
    const notes = [];
    if (entry.complete) notes.push(`${number.format(entry.frames)} Rahmen`);
    if (!entry.active) notes.push(`${number.format(Math.ceil(entry.size / 1024))} KB`);
    if (entry.simulated) notes.push("Simulation");
    const item = el("li", {}, el("span", {}, entry.name, el("small", { textContent: notes.join(", ") })));
    const problems = [];
    if (lost) problems.push(`${number.format(lost)} Rahmen verloren`);
    if (entry.lost?.interruptions) problems.push("Verbindung unterbrochen");
    if (!entry.complete && !entry.active) problems.push("nicht sauber beendet, Verluste unbekannt");
    if (problems.length) item.firstChild.append(el("small", { className: "bad", textContent: problems.join(", ") }));
    if (entry.active) {
        item.append(el("span", { textContent: "läuft" }));
        return item;
    }
    const path = `/api/recordings/${encodeURIComponent(entry.name)}`;
    const play = el("button", { textContent: "Abspielen" });
    play.addEventListener("click", async () => {
        if (await attempt("record-error", () => api("POST", `${path}/replay`, { speed: 1 }))) scrollTo({ top: 0 });
    });
    const remove = el("button", { textContent: "Löschen" });
    remove.addEventListener("click", async () => {
        if (await confirmed("Aufzeichnung löschen?", `${entry.name} wird endgültig gelöscht.`, "Löschen")) {
            await attempt("record-error", async () => {
                await api("DELETE", path);
                await updateRecordings();
            });
        }
    });
    item.append(play, el("a", { href: path, textContent: "Laden" }), remove);
    return item;
}

$("record").addEventListener("click", () =>
    attempt("record-error", () => api("POST", `/api/recordings/${state.recording.name ? "stop" : "start"}`)));
$("replay-stop").addEventListener("click", () => attempt("record-error", () => api("POST", "/api/replay/stop")));

// -------------------------------------------------------------------- DBC --

async function updateDbc() {
    const names = await api("GET", "/api/dbc");
    const select = $("dbc");
    fill(select, names, () => [
        el("option", { value: "", textContent: names.length ? "Keine" : "Keine Datei vorhanden" }),
        ...names.map((name) => el("option", { value: name, textContent: name })),
    ]);
    select.value = state?.dbc ?? "";
    $("dbc-delete").disabled = !state?.dbc;
}

$("dbc").addEventListener("change", (event) =>
    attempt("dbc-error", () => api("POST", "/api/dbc/select", { name: event.target.value || null })));
$("dbc-file").addEventListener("change", async (event) => {
    const [file] = event.target.files;
    if (!file) return;
    await attempt("dbc-error", async () => {
        await api("PUT", `/api/dbc/${encodeURIComponent(file.name)}`, file);
        await updateDbc();
    });
    event.target.value = "";
});
$("dbc-delete").addEventListener("click", async () => {
    const name = state.dbc;
    if (await confirmed("DBC-Datei löschen?", `${name} wird endgültig gelöscht.`, "Löschen")) {
        await attempt("dbc-error", async () => {
            await api("DELETE", `/api/dbc/${encodeURIComponent(name)}`);
            await updateDbc();
        });
    }
});

// ------------------------------------------------------------- connection --

let shownRecording;
let shownDbc;

function onMessage(event) {
    const message = JSON.parse(event.data);
    state = message.state;
    lastMessage = performance.now();
    $("banner-portal").hidden = true;
    updateState();
    updateTable(message);
    if (state.recording.name !== shownRecording) {
        shownRecording = state.recording.name;
        attempt("record-error", updateRecordings);
    }
    if (state.dbc !== shownDbc) {
        shownDbc = state.dbc;
        attempt("dbc-error", updateDbc);
    }
}

function connect() {
    const socket = new WebSocket(`${location.protocol === "https:" ? "wss" : "ws"}://${location.host}/ws`);
    socket.addEventListener("message", onMessage);
    socket.addEventListener("close", async () => {
        // Tells an ended session from a service that is not running
        await api("GET", "/api/dbc").catch(() => {});
        setTimeout(connect, 1000);
    });
}

setInterval(() => {
    if (performance.now() - lastMessage < PORTAL_SILENT_MS) return;
    // Old values must not look current, and nothing can be operated
    lastMessage = 0;
    $("banner-portal").hidden = false;
    badge($("connection"), "Portal getrennt", "bad");
    badge($("lock-state"), "", "neutral");
    $("lock").hidden = true;
    for (const form of ["allow-form", "arm-form", "send-form"]) {
        for (const control of $(form).elements) control.disabled = true;
    }
}, 500);

$("filter").addEventListener("input", applyFilter);
connect();
