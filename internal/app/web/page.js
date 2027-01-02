// The page follows the program: once a second it asks where things are, and shows that one screen. All texts are in
// texts.en.json; **two stars** make bold.
"use strict";

let T, info = { system: "", version: "", address: "" }, state = null, shown = "", ended = false, lost = 0;
let parts = {}; // of the live screen: what changes without drawing it again
const main = document.getElementById("screen");

// ---- small helpers

function rich(text) { // text with **bold**, never HTML
  return text.split("**").map((t, i) => { if (i % 2 === 0) return t; const b = document.createElement("b"); b.textContent = t; return b; });
}
function el(tag, attrs = {}, ...children) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (k.startsWith("on")) e.addEventListener(k.slice(2), v);
    else if (v === true) e.setAttribute(k, "");
    else if (v !== false && v !== undefined && v !== null) e.setAttribute(k, v);
  }
  e.append(...children.flat(Infinity).filter((c) => c !== null && c !== undefined && c !== false));
  return e;
}
const fill = (s, v) => s.replace(/\{(\w+)\}/g, (m, k) => (k in v ? v[k] : m));
const p = (text, cls) => el("p", { class: cls }, rich(text));
const ol = (list) => el("ol", { class: "steps" }, list.map((t) => el("li", {}, rich(t))));
const button = (label, click, cls = "btn") => el("button", { type: "button", class: cls, onclick: click }, label);
const link = (label, url, cls = "btn main") => el("a", { class: cls, href: url, target: "_blank", rel: "noopener noreferrer" }, label);

async function api(path, body) {
  const r = await fetch("api/" + path, body === undefined ? {} : { method: "POST", headers: { "X-Webcam": "1" }, body: JSON.stringify(body) });
  if (!r.ok) throw new Error(r.status);
  return r;
}
const order = (what, value = 0) => api("do", { what, value }).then(look, () => {});

function screen(id, ...children) {
  const again = shown === id;
  shown = id;
  parts = {};
  main.replaceChildren(...children.flat(Infinity).filter(Boolean));
  main.id = "screen";
  main.dataset.screen = id;
  if (!again) { main.focus({ preventScroll: true }); scrollTo(0, 0); }
}

// ---- the way to the picture: what is done, and what we wait for

const WAY = ["connect", "ml", "movie", "picture"];
const PLACE = { connect: 0, ml: 1, movie: 2, choose: 3, setting: 3, starting: 3 };

function way(step) {
  const at = PLACE[step];
  return el("ul", { class: "work", "aria-label": fill(T.step, { n: at + 1, of: WAY.length }) },
    WAY.map((k, i) => el("li", { class: i < at ? "ok" : i === at ? "run" : "" }, T.steps[k])));
}

function guide(id, step, t, picture, ...more) {
  screen(id, el("div", { class: "split" },
    el("div", {},
      p(fill(T.step, { n: PLACE[step] + 1, of: WAY.length }), "lead"),
      el("h1", {}, t.title),
      t.text && p(t.text),
      t.steps && ol(t.steps),
      more),
    el("div", {}, picture && el("div", { class: "pic" }), way(step), step !== "choose" && p(T.looking, "dim small"))));
  if (picture) main.querySelector(".pic").innerHTML = PICTURES[picture]; // our own drawings
}

// ---- choices

const KB = [[594, 365], [1050, 635], [2230, 1395]]; // a detailed picture of each size and quality, measured
const USB2 = 35000; // KB a second
const possible = (size, quality) => Math.floor(USB2 / KB[size][quality]);

function rates() {
  const c = state.cam;
  const slow = c.fps && c.fps <= 30 ? Math.round(c.fps) : c.ntsc ? 30 : 25;
  return [slow, c.ntsc ? 60 : 50];
}

// one row of choices; on click the order goes out
function options(what, title, names, notes, value, off) {
  const pick = (v) => { if (v !== value) order(what, v); };
  return el("fieldset", { class: "opts" }, el("legend", {}, title),
    el("div", { role: "radiogroup", "aria-label": title }, names.map((n, i) =>
      el("button", { type: "button", role: "radio", "aria-checked": String(i === value), disabled: off && i !== value, onclick: () => pick(i) },
        el("b", {}, n), notes[i] && el("span", {}, notes[i])))));
}

function choices() {
  const s = state.prefs, c = state.cam, r = rates();
  const usb2 = c.usb === 2, want = r[s.fast ? 1 : 0];
  const canRate = c.canRate || !c.fps || state.step === "choose";
  const actual = c.fps > 30 ? 1 : 0;
  const list = [
    options("size", T.size.title, T.size.names, T.size.notes, s.size),
    options("fast", T.rate.title, r.map(String), [T.rate.slow, T.rate.fast], canRate ? (s.fast ? 1 : 0) : actual, !canRate),
  ];
  if (!canRate) list.push(p(c.rec ? T.rate.rec : T.rate.fixed, "dim small"));
  list.push(options("quality", T.quality.title, T.quality.names, T.quality.notes, s.quality));
  const n = possible(s.size, s.quality);
  if (usb2 && n < (canRate ? want : c.fps) - 2) list.push(p(fill(T.usb2, { n }), "warn"));
  return list;
}

// ---- the screens

function draw() {
  const s = state, w = s.why;
  switch (s.step) {
    case "connect": {
      const t = T.connect[w] || T.connect.none;
      const more = [];
      if (w === "permission") {
        if (s.can) more.push(el("div", { class: "row" }, button(t.button, (e) => { e.target.disabled = true; order("allow"); }, "btn main")));
        else more.push(p(t.byhand), el("code", { class: "line" }, t.rule));
      }
      if (t.tips) more.push(el("div", { class: "tips" }, el("h2", {}, t.tips.title), el("ul", { class: "needs" }, t.tips.list.map((x) => el("li", {}, rich(x))))));
      return guide("connect-" + w, "connect", t, "connect", more);
    }
    case "ml": {
      const t = T.ml[w] || T.ml.none;
      const more = [];
      if (w === "off") more.push(el("div", { class: "row" }, button(t.button, (e) => { e.target.disabled = true; order("enable"); }, "btn main")));
      if (t.after) more.push(p(t.after));
      if (t.link) more.push(el("div", { class: "row" }, link(t.link, T.links.tool)));
      return guide("ml-" + w, "ml", t, { off: "usbcam", byhand: "modules" }[w] || "power", more);
    }
    case "movie":
      return guide("movie", "movie", T.movie, "dial");
    case "setting":
      return guide("setting-" + w, "setting", T.setting[w], ["raw", "opengate", "dci"].includes(w) ? "trash" : "menu");
    case "choose":
      return guide("choose", "choose", T.choose, "", choices(),
        el("div", { class: "row" }, button(T.choose.button, () => order("go"), "btn main")));
    case "starting":
      if (shown !== "live") return guide("starting", "starting", T.starting, "camera");
      return; // a change of size or rate: the live screen stays
    case "live":
      return live();
    case "stopped":
      return screen("stopped", el("h1", {}, T.stopped.title), p(T.stopped.text),
        el("div", { class: "row" }, button(T.stopped.again, () => order("start"), "btn main"), button(T.stopped.close, close)));
  }
}

function live() {
  const img = el("img", { class: "view", src: "picture?" + Date.now(), alt: T.live.title });
  const c = state.cam;
  const focusText = c.manual ? T.live.manual : !c.servo ? T.live.servooff : c.faceOnly ? T.live.faceonly : T.live.servoon;
  const on = state.prefs.servo ? state.prefs.servo === 1 : c.servo;
  const keep = shown === "live" ? main.querySelector("img.view") : null;
  const now = el("p", { class: "now" });
  const rec = el("p", { class: "dim small", hidden: !c.rec }, T.live.rec);
  const seen = el("p", { class: "seen", hidden: true }, T.use.seen);
  const facts = el("dl", { class: "versions" });
  const address = el("input", { class: "address", readonly: true, value: info.address, "aria-label": T.use.address, onfocus: (e) => e.target.select() });
  const copy = button(T.use.copy, async () => {
    address.select();
    try { await navigator.clipboard.writeText(info.address); } catch { document.execCommand("copy"); }
    copy.textContent = T.use.copied;
    setTimeout(() => { copy.textContent = T.use.copy; }, 2000);
  }, "btn main");
  const s = state.prefs, [w, h] = [[1920, 1080], [2560, 1440], [3840, 2160]][s.size];
  const fps = c.canRate ? rates()[s.fast ? 1 : 0] : Math.round(c.fps);
  const log = el("textarea", { readonly: true, hidden: true, "aria-label": T.more.log });
  screen("live",
    el("div", { class: "title" }, el("span", { class: "dot" }), el("h1", {}, T.live.title)),
    now,
    el("div", { class: "stage" },
      el("div", {}, el("div", { class: "frame" }, keep || img), rec,
        el("fieldset", { class: "opts" }, el("legend", {}, T.live.focus),
          el("div", { class: "focus" },
            button(T.live.focusonce, (e) => { e.target.disabled = true; setTimeout(() => { e.target.disabled = false; }, 2500); order("focus"); }),
            el("label", { class: "switch" }, el("input", { type: "checkbox", checked: on, disabled: c.manual, onchange: (e) => order("servo", e.target.checked ? 1 : 0) }), el("span", {}, T.live.servo))),
          p(focusText, "dim small"))),
      el("div", { class: "panel" }, choices())),
    el("div", { class: "row end" }, button(T.live.stop, (e) => { e.target.disabled = true; order("stop"); }, "btn"), p(T.live.open, "dim small")),
    el("section", {}, el("h2", {}, T.use.title), p(T.use.text), seen,
      el("div", { class: "split" },
        el("div", {}, ol((T.use.steps[info.system] || T.use.steps.linux).map((t) => fill(t, { w, h })))),
        el("div", {}, el("div", { class: "ask" }, el("h3", {}, T.use.address), address, el("div", { class: "row" }, copy)),
          fps > 30 && p(fill(T.use.smooth, { n: fps }), "small"), p(T.use.sound, "small"),
          p(""), link(T.use.get, T.links.obs, "btn")))),
    el("section", { class: "more" }, el("h2", {}, T.more.title), facts,
      p(T.more.power, "dim small"), c.canRate && p(T.rate.back, "dim small"),
      button(T.more.log, async (e) => { log.value = await (await fetch("api/log")).text(); log.hidden = false; e.target.hidden = true; log.focus(); log.select(); }, "link"), log));
  parts = { now, rec, seen, facts, key: liveKey() };
  refresh();
}

// what makes the live screen different enough to draw it again
function liveKey() {
  const c = state.cam;
  return JSON.stringify([state.prefs, c.canRate, c.rec && !c.canRate, c.manual, c.servo, c.faceOnly, c.usb, c.ntsc, c.fps > 30]);
}

function refresh() {
  if (!parts.now) return;
  const l = state.live, c = state.cam;
  parts.now.textContent = l.width && l.fps ? fill(T.live.now, { w: l.width, h: l.height, n: Math.round(l.fps) }) : T.starting.title;
  parts.rec.hidden = !c.rec;
  parts.seen.hidden = !state.views;
  const rows = [[T.more.temp, c.temp + " °C"], [T.more.battery, c.battery + " %"], [T.more.heat, c.heat >= 0 ? c.heat + " %" : "–"],
    [T.more.data, l.mb.toFixed(0) + " MB a second, USB " + (c.usb || "?")], [T.more.ml, c.ml]];
  parts.facts.replaceChildren(...rows.flatMap(([a, b]) => [el("dt", {}, a), el("dd", {}, b)]));
}

// ---- following the program

const key = () => state.step + "|" + state.why + "|" + state.can + (state.step === "choose" ? JSON.stringify([state.prefs, state.cam.ntsc, state.cam.usb, state.cam.fps]) : "");
let last = "";

async function look() {
  if (ended) return;
  try { state = await (await api("state")).json(); lost = 0; } catch { if (++lost > 2) end(); return; }
  if (state.step === "live" && shown === "live") {
    if (parts.key !== liveKey()) live(); else refresh();
    last = key();
    return;
  }
  if (key() === last && shown !== "") return;
  last = key();
  draw();
}

function end() {
  ended = true;
  screen("ended", el("h1", {}, T.ended.title), p(T.ended.text));
}
async function close() {
  try { await api("quit", {}); } catch { /* it's closed already */ }
  end();
}

async function start() {
  T = await (await fetch("texts.en.json")).json();
  info = await (await api("info")).json();
  document.title = T.title;
  const foot = document.getElementById("foot");
  foot.append(p(T.foot), link(T.more.ask, T.links.ask, "link"), link(T.more.licences, "licences.txt", "link"), el("span", {}, info.version));
  new EventSource("api/alive"); // the program ends some time after this connection does
  addEventListener("pagehide", () => { if (!ended) fetch("api/bye", { method: "POST", headers: { "X-Webcam": "1" }, body: "{}", keepalive: true }); });
  await look();
  setInterval(look, 1000);
}
start();
