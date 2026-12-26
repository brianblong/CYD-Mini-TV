"use strict";
const form = document.querySelector("#message-form");
if (form) {
  const pad = document.querySelector("#pad"), screen = pad.getContext("2d");
  const words = document.querySelector("#words"), problem = document.querySelector("#words-problem");
  const picker = document.querySelector("#message-picture"), sendButton = document.querySelector("#send-message");
  const undoButton = document.querySelector("#undo"), clearButton = document.querySelector("#clear");
  const sendStatus = document.querySelector("#send-status"), nameInput = document.querySelector("#sender-name");
  const history = document.querySelector("#message-history"), historyStatus = document.querySelector("#history-status");
  const colors = [...document.querySelectorAll("#inks button")].map(button => button.dataset.color || null);
  const PAPER = "#fff7df", WIDTH = 320, HEIGHT = 240, SCALE = pad.width / WIDTH;
  const lineLayer = document.createElement("canvas");
  lineLayer.width = pad.width; lineLayer.height = pad.height;
  const ink = lineLayer.getContext("2d");
  const lace = new Image();
  lace.onload = draw;
  lace.src = form.dataset.lace;
  document.querySelectorAll(".needs-script").forEach(element => { element.hidden = false; });

  // Points use the TV's own 320 x 240 grid, so the server draws the same card.
  let lines = [], picture = null, line = null, pointer = null, color = 0, width = 6;
  let past = [], wordsImage = null, wordsTicket = 0, wordsTimer, sending = false, sendId = newId();
  function newId() {
    return [...crypto.getRandomValues(new Uint8Array(16))].map(byte => byte.toString(16).padStart(2, "0")).join("");
  }

  function draw() {
    screen.fillStyle = picture ? "#000" : PAPER;
    screen.fillRect(0, 0, pad.width, pad.height);
    if (picture) {
      const { image } = picture;
      const scale = Math.min(pad.width / image.naturalWidth, pad.height / image.naturalHeight);
      const w = image.naturalWidth * scale, h = image.naturalHeight * scale;
      if (image.naturalHeight > image.naturalWidth && lace.complete && lace.naturalWidth) screen.drawImage(lace, 0, 0, pad.width, pad.height);
      screen.drawImage(image, (pad.width - w) / 2, (pad.height - h) / 2, w, h);
    }
    ink.clearRect(0, 0, pad.width, pad.height);
    ink.lineCap = ink.lineJoin = "round";
    for (const { color, width, points } of lines) {
      ink.globalCompositeOperation = colors[color] ? "source-over" : "destination-out";
      ink.strokeStyle = colors[color] || "#000";
      ink.lineWidth = width * SCALE;
      ink.beginPath();
      trace(points.map(([x, y]) => [(x + .5) * SCALE, (y + .5) * SCALE]));
      ink.stroke();
    }
    screen.drawImage(lineLayer, 0, 0);
    if (wordsImage) screen.drawImage(wordsImage, 0, 0, pad.width, pad.height);
  }

  // Round gentle bends and keep sharp corners. smooth() in cards.py uses the same steps.
  function trace(all) {
    const points = all.filter(([x, y], index) => !index || x !== all[index - 1][0] || y !== all[index - 1][1]);
    const toward = ([ax, ay], [bx, by]) => { const length = Math.hypot(bx - ax, by - ay); return [(bx - ax) / length, (by - ay) / length]; };
    const directions = points.slice(1).map((point, index) => toward(points[index], point));
    const bends = points.map((_, index) => {
      const before = directions[index - 1], after = directions[index];
      return before && after && before[0] * after[0] + before[1] * after[1] > .77 ? toward(points[index - 1], points[index + 1]) : null;
    });
    ink.moveTo(...points[0]);
    if (points.length === 1) ink.lineTo(points[0][0] + .1, points[0][1]);
    directions.forEach((direction, index) => {
      const [ax, ay] = points[index], [bx, by] = points[index + 1], third = Math.hypot(bx - ax, by - ay) / 3;
      const leave = bends[index] || direction, arrive = bends[index + 1] || direction;
      ink.bezierCurveTo(ax + leave[0] * third, ay + leave[1] * third, bx - arrive[0] * third, by - arrive[1] * third, bx, by);
    });
  }

  // The server draws the words, so emoji and line breaks look here as they will on the TV.
  function checkWords(delay = 250) {
    clearTimeout(wordsTimer);
    const ticket = ++wordsTicket;
    if (!words.value.trim()) { wordsImage = null; problem.textContent = ""; draw(); return; }
    wordsTimer = setTimeout(async () => {
      const body = new FormData();
      body.append("csrf", form.elements.csrf.value);
      body.append("text", words.value);
      body.append("alone", lines.length || picture ? "0" : "1");
      try {
        const result = await post(form.dataset.wordsUrl, body, 15000);
        const image = new Image();
        image.src = result.image;
        await image.decode();
        if (ticket !== wordsTicket) return;
        wordsImage = image;
        problem.textContent = "";
      } catch (error) {
        if (ticket !== wordsTicket) return;
        wordsImage = null;
        problem.textContent = error.message;
      }
      draw();
    }, delay);
  }

  async function post(url, body, timeout) {
    let response;
    try {
      response = await fetch(url, { method: "POST", body, headers: { Accept: "application/json" }, signal: AbortSignal.timeout(timeout) });
    } catch (_) { throw new Error("Connection interrupted. Try again."); }
    if (response.redirected) throw new Error("Your session ended. Open this page in a new tab and sign in, then reload.");
    if (response.status === 204) return {};
    if (!(response.headers.get("content-type") || "").includes("application/json")) throw new Error("The server could not accept that. Reload the page and try again.");
    const result = await response.json();
    if (!response.ok) throw new Error(result.error || "Something went wrong. Try again.");
    return result;
  }

  function changed({ layout = true } = {}) {
    sendId = newId();
    undoButton.disabled = !past.length;
    clearButton.disabled = !(lines.length || picture || words.value);
    if (layout) checkWords(0);
    draw();
  }
  function remember() { past.push({ lines: [...lines], picture, text: null }); }

  function encode() {
    const bytes = [];
    for (const { color, width, points } of lines) {
      bytes.push(color, width, points.length >> 8, points.length & 255);
      for (const [x, y] of points) bytes.push(x >> 8, x & 255, y);
    }
    return new Uint8Array(bytes);
  }

  // Drop points that barely bend the line, to keep drawings small.
  function simplify(points) {
    if (points.length < 3) return points;
    const keep = new Set([0, points.length - 1]), parts = [[0, points.length - 1]];
    while (parts.length) {
      const [first, last] = parts.pop(), [ax, ay] = points[first], [bx, by] = points[last];
      const dx = bx - ax, dy = by - ay, length = dx * dx + dy * dy;
      let worst = .4, index = 0;
      for (let i = first + 1; i < last; i++) {
        const [x, y] = points[i], t = length ? Math.max(0, Math.min(1, ((x - ax) * dx + (y - ay) * dy) / length)) : 0;
        const distance = Math.hypot(x - ax - t * dx, y - ay - t * dy);
        if (distance > worst) { worst = distance; index = i; }
      }
      if (index) { keep.add(index); parts.push([first, index], [index, last]); }
    }
    return points.filter((_, index) => keep.has(index));
  }

  function position(event) {
    const box = pad.getBoundingClientRect();
    const limit = (value, most) => Math.max(0, Math.min(most, value - .5));
    return [limit((event.clientX - box.left) * WIDTH / box.width, WIDTH - 1), limit((event.clientY - box.top) * HEIGHT / box.height, HEIGHT - 1)];
  }
  pad.addEventListener("pointerdown", event => {
    if (pointer !== null || event.button || sending) return;
    pad.setPointerCapture(event.pointerId);
    pointer = event.pointerId;
    remember();
    line = { color, width, points: [position(event)] };
    lines = [...lines, line];
    draw();
  });
  pad.addEventListener("pointermove", event => {
    if (event.pointerId !== pointer) return;
    const events = event.getCoalescedEvents?.() || [];
    for (const each of events.length ? events : [event]) line.points.push(position(each));
    draw();
  });
  function endLine(event) {
    if (event.pointerId !== pointer) return;
    pointer = null;
    line.points = simplify(line.points).map(point => point.map(Math.round));
    line = null;
    if (encode().length > Number(form.dataset.strokeBytes)) {
      lines = past.pop().lines;
      sendStatus.textContent = "This drawing is full. Undo some lines to add more.";
    } else sendStatus.textContent = "";
    changed();
  }
  pad.addEventListener("pointerup", endLine);
  pad.addEventListener("pointercancel", endLine);

  function press(button) {
    for (const other of button.parentNode.children) other.setAttribute("aria-pressed", String(other === button));
  }
  document.querySelectorAll("#inks button").forEach(button => { button.onclick = () => { color = Number(button.dataset.ink); press(button); }; });
  document.querySelectorAll("#pens button").forEach(button => { button.onclick = () => { width = Number(button.dataset.width); press(button); }; });
  undoButton.onclick = () => {
    const previous = past.pop();
    if (!previous) return;
    ({ lines, picture } = previous);
    if (previous.text !== null) words.value = previous.text;
    sendStatus.textContent = "";
    changed();
  };
  clearButton.onclick = () => {
    remember();
    past.at(-1).text = words.value;
    lines = []; picture = null; words.value = "";
    changed();
  };
  words.addEventListener("input", () => { changed({ layout: false }); checkWords(); });
  picker.addEventListener("change", () => {
    const file = picker.files[0];
    picker.value = "";  // The same file can be chosen again after an undo.
    if (!file) return;
    if (file.size > 19 * 1024 * 1024) { sendStatus.textContent = "Choose a picture smaller than 19 MB."; return; }
    const image = new Image(), url = URL.createObjectURL(file);
    image.onload = () => { remember(); picture = { file, image }; sendStatus.textContent = ""; changed(); };
    image.onerror = () => { URL.revokeObjectURL(url); sendStatus.textContent = "Use a JPG, PNG or WebP picture."; };
    image.src = url;
  });

  // The name is only remembered in this browser. Everyone shares one password.
  const nameEntry = document.querySelector("#name-entry"), nameShown = document.querySelector("#name-shown");
  function showName() {
    const saved = nameInput.value.trim();
    nameEntry.hidden = Boolean(saved);
    nameShown.hidden = !saved;
    nameShown.querySelector("strong").textContent = saved;
  }
  try { nameInput.value = localStorage.getItem("mini-tv-name") || ""; } catch (_) { /* Storage is blocked. */ }
  showName();
  nameShown.querySelector("button").onclick = () => { nameEntry.hidden = false; nameShown.hidden = true; nameInput.focus(); };

  form.addEventListener("submit", async event => {
    event.preventDefault();
    if (sending || pointer !== null) return;
    if (!lines.some(each => colors[each.color]) && !picture && !words.value.trim()) { sendStatus.textContent = "Add words, a drawing or a picture first."; return; }
    if (problem.textContent) { words.focus(); return; }
    const body = new FormData();
    body.append("csrf", form.elements.csrf.value);
    body.append("send_id", sendId);  // Unchanged on a retry, so a lost reply can't send twice.
    body.append("name", nameInput.value);
    body.append("to", form.elements.to.value);
    body.append("text", words.value);
    if (lines.length) body.append("strokes", new Blob([encode()]), "strokes");
    if (picture) body.append("picture", picture.file, picture.file.name);
    sending = true;
    sendButton.disabled = words.readOnly = true;
    undoButton.disabled = clearButton.disabled = picker.disabled = true;
    sendStatus.textContent = "Sending…";
    try {
      const result = await post(form.action, body, 120000);
      sendStatus.textContent = result.message;
      try { localStorage.setItem("mini-tv-name", nameInput.value.trim()); } catch (_) { /* Storage is blocked. */ }
      showName();
      lines = []; past = []; picture = null; words.value = "";
      if (!colors[color]) document.querySelector("#inks button").click();  // An eraser is no use on a blank card.
      changed();
      refreshHistory(true);
    } catch (error) { sendStatus.textContent = error.message; }
    finally {
      sending = false;
      sendButton.disabled = words.readOnly = picker.disabled = false;
      undoButton.disabled = !past.length;
      clearButton.disabled = !(lines.length || picture || words.value);
    }
  });
  form.elements.to.addEventListener("change", () => { sendId = newId(); });
  nameInput.addEventListener("input", () => { sendId = newId(); });
  window.addEventListener("beforeunload", event => {
    if (lines.length || picture || words.value.trim()) { event.preventDefault(); event.returnValue = ""; }
  });

  // History
  const fresh = new Set();
  let lastHistory = history.innerHTML, refreshing = false;
  function describeHistory() {
    const today = new Date().toDateString(), yesterday = new Date(Date.now() - 864e5).toDateString();
    history.querySelectorAll("time").forEach(element => {
      const date = new Date(element.dateTime), day = date.toDateString();
      const label = day === today ? "Today" : day === yesterday ? "Yesterday" : date.toLocaleDateString([], { month: "short", day: "numeric", year: "numeric" });
      element.textContent = `${label}, ${date.toLocaleTimeString([], { hour: "numeric", minute: "2-digit" })}`;
    });
    let unseen = 0;
    history.querySelectorAll("[data-message]").forEach(card => {
      const id = Number(card.dataset.message), mark = card.querySelector(".new-mark");
      if (!mark.hidden) { unseen = Math.max(unseen, id); fresh.add(id); }
      mark.hidden = !fresh.has(id);  // Keep the mark until this page is closed.
    });
    if (unseen && !document.hidden) {
      const body = new FormData();
      body.append("csrf", form.elements.csrf.value);
      body.append("newest", unseen);
      post(form.dataset.seenUrl, body, 15000).catch(() => {});
    }
  }
  async function refreshHistory(force = false) {
    if (refreshing || document.hidden || (!force && history.contains(document.activeElement))) return;
    refreshing = true;
    try {
      const response = await fetch(location.href, { cache: "no-store", signal: AbortSignal.timeout(15000) });
      if (!response.ok || response.redirected) return;
      const next = new DOMParser().parseFromString(await response.text(), "text/html").querySelector("#message-history");
      if (!next || next.innerHTML === lastHistory) return;
      lastHistory = next.innerHTML;
      history.innerHTML = lastHistory;
      describeHistory();
    } catch (_) { /* The next refresh tries again. */ }
    finally { refreshing = false; }
  }
  history.addEventListener("submit", async event => {
    event.preventDefault();
    const target = event.target, button = target.querySelector("button");
    if (target.dataset.confirm && !confirm(target.dataset.confirm)) return;
    button.disabled = true;
    try { historyStatus.textContent = (await post(target.action, new FormData(target), 30000)).message; }
    catch (error) { historyStatus.textContent = error.message; button.disabled = false; }
    refreshHistory(true);
  });
  document.querySelector("#replies-form").addEventListener("submit", async event => {
    event.preventDefault();
    const target = event.target, status = target.querySelector("[role=status]");
    try { status.textContent = (await post(target.action, new FormData(target), 30000)).message; }
    catch (error) { status.textContent = error.message; }
  });
  describeHistory();
  setInterval(refreshHistory, 15000);
  document.addEventListener("visibilitychange", () => { if (!document.hidden) { describeHistory(); refreshHistory(); } });
  changed();
}
