// The screens, one at a time. All texts are in texts.en.json; **two stars** make bold.
"use strict";

let TEXTS, CAMERAS = [], cam = null; // from cameras/: the one the user has, or the one a card is for
let T, LINKS = {}, system = "", name = "", ended = false; // LINKS: from project/project.json
let flow = "", role = "", force = false; // flow: first, prepare, update; role: unlock, install
let asked = ""; // the card that waits for the answer to "which camera"
let checked = false; // the whole card was checked because the menu didn't open
let cards = [], releases = {}, chosen = null;
let version = "", newer = "", updating = false, told = ""; // of this program: the one that made this page, and a newer one
let tick = null, timer = 0; // called with fresh cards while a screen waits for one

const main = document.getElementById("screen");

// ---- the camera: its name, its firmware and its own steps take the place of the general texts

function over(base, more) {
  if (more === undefined) return base;
  if (typeof more !== "object" || Array.isArray(more)) return more;
  const o = { ...base };
  for (const k of Object.keys(more)) o[k] = over((base || {})[k], more[k]);
  return o;
}
function naming(v, c) {
  if (typeof v === "string") return v.replaceAll("{camera}", c ? c.name : "camera").replaceAll("{firmware}", c ? c.firmware : "");
  if (Array.isArray(v)) return v.map((x) => naming(x, c));
  return v && typeof v === "object" ? Object.fromEntries(Object.entries(v).map(([k, x]) => [k, naming(x, c)])) : v;
}
function setCamera(id) {
  cam = CAMERAS.find((c) => c.id === id) || (CAMERAS.length === 1 ? CAMERAS[0] : null);
  T = naming(over(TEXTS, cam ? cam.texts : {}), cam);
}
const newest = () => cam && releases[cam.id] || { state: "loading", version: "" };

// ---- small helpers

function rich(text) { // text with **bold**, never HTML: card names come from outside
  return String(text).split("**").map((s, i) => i % 2 ? el("b", {}, s) : s);
}
function el(tag, props, ...children) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(props || {})) {
    if (k === "onclick") e.addEventListener("click", v);
    else if (k === "class") e.className = v;
    else e.setAttribute(k, v);
  }
  e.append(...children.flat(9).filter((c) => c !== null && c !== undefined && c !== ""));
  return e;
}
const fill = (s, v) => s.replace(/\{(\w+)\}/g, (_, k) => v[k]);
const p = (text, cls) => text ? el("p", { class: cls || "" }, rich(text)) : null;
const button = (label, onclick, primary) => el("button", { class: primary ? "btn main" : "btn", type: "button", onclick }, label);
const link = (label, onclick) => el("button", { class: "link", type: "button", onclick }, label);
const out = (label, href) => el("a", { href, target: "_blank", rel: "noreferrer" }, label);
const steps = (list) => el("ol", { class: "steps" }, list.map((s) => el("li", {}, rich(s))));
const row = (...b) => el("div", { class: "row" }, b);
function picture(which) { const d = el("div", { class: "pic" }); d.innerHTML = PICTURES[which].replace("1.9.0", cam ? cam.firmware : ""); return d; } // our own drawings

function size(bytes) {
  const gb = bytes / 1e9;
  for (const s of [1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1000, 2000]) {
    if (gb > s * 0.9 && gb < s * 1.09) return s < 1000 ? s + " GB" : s / 1000 + " TB";
  }
  return gb >= 1 ? Math.round(gb) + " GB" : Math.round(bytes / 1e6) + " MB";
}

function show(id, pic, ...content) {
  name = id;
  sessionStorage.setItem("screen", id);
  tick = null;
  clearTimeout(timer);
  main.replaceChildren(el("div", { class: pic ? "split" : "split plain", id: "s-" + id }, el("div", {}, content), pic ? picture(pic) : null));
  document.title = (main.querySelector("h1") || {}).textContent + " – " + T.app;
  document.getElementById("foot").hidden = ended;
  const q = document.getElementById("quit");
  if (q) q.hidden = id === "work" || id === "program"; // not in the middle of a job
  news();
  main.tabIndex = -1;
  main.focus({ preventScroll: true });
  scrollTo(0, 0);
}
const h1 = (t) => el("h1", {}, t);

async function api(path, body, raw) {
  const o = body === undefined ? {} : { method: "POST", headers: { "X-Card-Installer": "1" }, body: raw ? body : JSON.stringify(body) };
  const r = await fetch("api/" + path, o);
  if (!r.ok) throw new Error(path + ": " + r.status);
  return path === "log" ? r.text() : r.json();
}

// ---- following the program

let misses = 0;
async function poll() {
  if (ended) return;
  try {
    const r = await api("cards" + (cam ? "?port=" + cam.id : ""));
    misses = 0;
    if (r.version !== version && !updating) { location.reload(); return; } // updated from another window
    newer = r.program;
    news();
    cards = r.cards || [];
    releases = r.releases || {};
    if (tick) tick();
  } catch {
    if (++misses > 3 && !updating) { lost(); return; }
  }
  setTimeout(poll, 1500);
}
function lost() {
  if (ended) return;
  ended = true;
  show("lost", "", h1(T.lost.title), p(T.lost.text));
}
async function quit() {
  try { await api("quit", {}); } catch { return; }
  ended = true;
  show("closed", "good", h1(T.closed.title), p(T.closed.text));
}

// ---- this program itself

// One line above the page, only where nothing is going on. Where the program doesn't know a camera or finds nothing to
// download, the newer one may: there the line says more.
function news() {
  const bar = document.getElementById("news"), t = T.program;
  const stuck = ["wrong-camera", "wrong-firmware", "problem-other-camera", "problem-no-release"].includes(name) || name === "card" && cards.some((c) => c.kind === "other");
  const calm = stuck || ["welcome", "camera", "firmware", "choose", "done"].includes(name) || name.startsWith("found-");
  const text = !calm || ended ? "" : newer ? stuck ? t.first : t.newer : sessionStorage.getItem("updated") === version && (told ||= name) === name ? t.updated : "";
  if (bar.dataset.text === text) return;
  bar.dataset.text = text;
  bar.hidden = !text;
  bar.replaceChildren(...text ? [p(text), newer ? button(t.button, program, stuck) : ""] : []);
}

async function program() {
  try { await api("program", {}); } catch { /* another window was quicker, or there is a job: shown below */ }
  let j;
  try { j = await api("job"); } catch { return; }
  if (j && j.type === "program") following(); else resume();
}

// The new program answers at the same address as the old one. In between nobody does.
function following() {
  const t = T.program, order = ["get", "place", "start"];
  show("program", "", h1(t.title), p(t.text, "dim"), p(t[system], "dim"), el("ul", { class: "work" }, order.map((s) => el("li", { id: "step-" + s }, t.steps[s]))));
  updating = true;
  sessionStorage.removeItem("updated");
  let heard = Date.now();
  const step = async () => {
    let j = null;
    try {
      const now = (await api("info")).version;
      if (now !== version) { sessionStorage.setItem("updated", now); location.reload(); return; }
      j = await api("job");
      heard = Date.now();
    } catch { /* not there yet */ }
    if (j && j.state !== "run") {
      updating = false; misses = 0;
      if (j.state === "error") problem(j.problem, j); else { newer = ""; start(); }
      return;
    }
    if (Date.now() - heard > 60000) { updating = false; lost(); return; }
    for (const s of j ? j.steps : []) {
      const li = document.getElementById("step-" + s.id), bar = li.querySelector("progress");
      if (li.className !== s.state) li.className = s.state;
      if (s.state !== "run" || !j.percent) bar && bar.remove();
      else if (bar) bar.value = j.percent;
      else li.append(el("progress", { max: 100, value: j.percent }));
    }
    timer = setTimeout(step, 250);
  };
  step();
}

// ---- start: a card with Magic Lantern comes first

const ours = (c) => !c.refuse && ["ml", "unfinished", "broken"].includes(c.kind);
const unlocking = (c) => !c.refuse && !ours(c) && (c.bootflag || c.script); // between the two parts of the first time
const known = () => cards.find(ours) || cards.find(unlocking);

function start() {
  setCamera("");
  show("looking", "computer", h1(T.looking.title));
  tick = () => { const c = known(); c ? recognised(c) : welcome(); };
}
function recognised(c) {
  if (c.port) setCamera(c.port);
  if (ours(c)) found(c);
  else if (c.bootflag === "ok") unlocked(c);
  else answered(c.bootflag || "ready", c);
}

// The page was reloaded, or opened in a second window: go on where the program is.
async function resume() {
  let j;
  try { j = await api("job"); } catch { /* nothing to go on with */ }
  if (j && j.type === "program") { if (j.state === "run") following(); else start(); }
  else if (j && j.state === "run") { join(j); follow(j.id); }
  else if (j && j.state === "ok" && j.type === "unlock") { join(j); keys(0, j.ejected); }
  else if (j && j.state === "ok" && sessionStorage.getItem("screen") === "ready") { join(j); finished(j); }
  else start();
}
function join(j) {
  setCamera(j.port);
  role = j.type; force = j.force; flow = role === "unlock" ? "first" : "update";
  chosen = cards.find((c) => c.id === j.card) || { id: j.card, kind: j.was || "plain" };
}

function versionText(c) {
  if (c.kind === "broken") return T.found.part;
  if (c.version) return fill(T.found.version, { v: c.version });
  return c.built ? fill(T.found.built, { date: c.built }) : T.found.unknown;
}
function releaseText() {
  const release = newest();
  if (release.state === "ok") return fill(T.found.version, { v: release.version });
  if (release.state === "local") return release.version ? fill(T.found.local, { v: release.version }) : T.found.localUnknown;
  return release.state === "loading" ? T.found.checking : release.state === "offline" ? T.found.offline : T.found.noAnswer;
}
const noNet = () => ["offline", "limit", "no-release"].includes(newest().state);

function found(c) {
  if (c.port && (!cam || cam.id !== c.port)) setCamera(c.port);
  flow = "update"; role = "install"; force = false; chosen = c;
  const release = newest();
  const kind = c.kind === "ml" && c.newest && release.state !== "local" ? "newest" : c.kind;
  const t = T.found[kind], local = release.state === "local";
  const go = cam ? work : () => { asked = c.id; camera(); }; // nothing on the card tells for which camera it is: ask
  show("found-" + kind, kind === "newest" ? "good" : kind === "broken" ? "bad" : "computer",
    h1(t.title),
    cardBox(c),
    el("dl", { class: "versions" }, el("dt", {}, T.found.on), el("dd", {}, versionText(c)), el("dt", {}, local ? T.found.file : T.found.new), el("dd", {}, releaseText())),
    p(local && t.textLocal || t.text),
    row(kind === "newest" ? button(t.button, quit, true) : button(t.button, go, true), kind === "newest" ? button(t.again, go) : null),
    el("div", { class: "links" }, noNet() ? link(T.button.zip, zip) : null, link(T.button.other, welcome)));
  const was = JSON.stringify([c, release]);
  tick = () => {
    const now = cards.find((x) => x.id === c.id);
    if (!now) { const o = cards.find(ours); o ? found(o) : start(); }
    else if (JSON.stringify([now, newest()]) !== was) found(now);
  };
}

// ---- questions

function welcome() {
  const t = T.welcome;
  flow = asked = "";
  const other = known(); // the user may have come here from that card
  show("welcome", "camera", h1(t.title), p(t.text), el("ul", { class: "needs" }, t.needs.map((n) => el("li", {}, n))), p(t.note, "dim"),
    row(button(T.button.start, camera, true)));
  tick = () => { const c = known(); if (c && (!other || c.id !== other.id)) recognised(c); };
}
function camera() {
  const t = T.camera, names = [...new Set(CAMERAS.map((c) => c.name))];
  const notes = new Set(CAMERAS.map((c) => c.texts.camera && c.texts.camera.note));
  show("camera", "camera", h1(t.title), p(t.text),
    row(names.map((n) => button(n, () => { setCamera(CAMERAS.find((c) => c.name === n).id); firmware(); }, true)), button(t.no, wrongCamera)),
    [...notes].map((n) => n ? el("p", { class: "dim afterrow" }, rich(n)) : null),
    el("div", { class: "links" }, link(T.button.back, welcome)));
}
function wrongCamera() {
  const t = T.wrongCamera, names = [...new Set(CAMERAS.map((c) => c.name))].join(", ");
  show("wrong-camera", "", h1(t.title), p(fill(t.text, { list: names })), el("p", {}, out(t.link, LINKS.project)), row(button(T.button.quit, quit, true), button(T.button.back, camera)));
}
function firmware() {
  const t = T.firmware, same = CAMERAS.filter((c) => cam && c.name === cam.name);
  show("firmware", "firmware", h1(t.title), steps(t.steps), p(t.note, "dim"),
    row(same.map((c) => button(fill(t.yes, { v: c.firmware }), () => { setCamera(c.id); choose(); }, true)), button(t.no, wrongFirmware)),
    el("div", { class: "links" }, link(T.button.back, camera)));
}
function wrongFirmware() {
  const t = T.wrongFirmware, list = CAMERAS.filter((c) => cam && c.name === cam.name).map((c) => c.firmware);
  show("wrong-firmware", "", h1(list.length > 1 ? fill(t.titleMany, { list: list.join(", ") }) : t.title), p(t.text), p(t.text2), el("p", {}, out(t.link, LINKS.project)), row(button(T.button.quit, quit, true), button(T.button.back, firmware)));
}
function choose() {
  const t = T.choose, c = cards.find((x) => x.id === asked);
  asked = "";
  if (c) { found(c); return; }
  const one = (k, go) => el("button", { class: "choice", type: "button", id: "choose-" + k, onclick: () => { flow = k; force = false; go(); } }, el("b", {}, t[k].title), el("span", {}, t[k].text));
  show("choose", "", h1(t.title), cam.unlock ? one("first", () => { role = "unlock"; format(); }) : null, one("prepare", () => { role = "install"; format(); }), one("update", () => { role = "install"; wait(); }),
    el("div", { class: "links" }, link(T.button.back, firmware)));
}

// ---- the card

function format() {
  const t = role === "unlock" ? T.formatSmall : T.formatML;
  show(role === "unlock" ? "format-small" : "format-ml", "format", p(flow === "prepare" ? t.leadPrepare || t.lead : t.lead, "lead"), h1(t.title), p(t.text), p(t.warn, "warn"), steps(t.steps),
    row(button(T.button.done, wait, true), button(T.button.back, choose)));
}

function cardBox(c, action) {
  const reason = refusal(c);
  const d = el("div", { class: reason ? "sd no" : "sd", "data-card": c.device });
  d.innerHTML = PICTURES.card;
  // the camera gives its cards no name: with two of them, the letter and the photos tell which is which
  const label = (c.label || T.card.noName) + (/^[A-Z]:$/.test(c.device) ? ` (${c.device})` : "");
  const photos = c.refuse ? "" : " · " + (c.photos === 0 ? T.card.noPhotos : c.photos === 1 ? T.card.onePhoto : fill(c.photos < 2000 ? T.card.photos : T.card.manyPhotos, { n: c.photos }));
  d.append(el("div", {}, el("b", {}, label), el("span", { class: "dim" }, size(c.size) + photos), reason && action ? p(reason) : null));
  if (action && !reason) d.append(button(T.button.use, () => action(c), true));
  return d;
}
function refusal(c) {
  const r = T.refuse, why = c.refuse || (role === "unlock" ? c.refuseUnlock : "");
  if (why) return r[why] || r["bad-fs"];
  if (c.kind === "other") return r.other;
  const of = ours(c) && CAMERAS.find((x) => x.id === c.port);
  if (of && cam && of.name !== cam.name) return fill(r.otherKnown, { name: of.name });
  return "";
}

function wait() {
  const since = Date.now();
  let was = "";
  const draw = () => {
    const slow = cards.length === 0 && Date.now() - since > 20000;
    const now = JSON.stringify([cards, slow]);
    if (now === was) return;
    was = now;
    const t = T.card, good = cards.filter((c) => !refusal(c));
    show("card", cards.length ? "" : "computer", h1(good.length === 1 ? t.titleFound : good.length > 1 ? t.titleMany : cards.length ? t.titleNone : t.title),
      cards.length === 0 ? p(t.waiting, "dim") : null,
      cards.map((c) => cardBox(c, pick)),
      slow ? p(t.slow) : null, cards.length === 0 ? p(t[system], "dim small") : null,
      el("div", { class: "links" }, link(T.button.back, flow === "" ? start : flow === "update" ? choose : format)));
    tick = draw;
  };
  cards = cards.slice();
  draw();
  tick = draw;
}

function pick(c) {
  chosen = c;
  if (role === "unlock" && c.bootflag === "ok") { unlocked(c); return; } // the camera has already done it
  if (role === "install" && flow === "update" && !force) {
    if (ours(c) && (!c.port || c.port === cam.id)) { found(c); return; } // with another firmware it's installed again
    flow = "prepare"; // nothing to update on it: say what will happen first
  }
  confirm(c);
}

function confirm(c) {
  const t = T.confirm, k = role === "unlock" ? "unlock" : "install";
  const release = newest(), offline = k === "install" && noNet(), local = k === "install" && release.state === "local";
  const asks = role === "unlock" || force || c.script || c.flags !== "on" && c.flags !== "likely";
  show("confirm-" + k, "computer", h1(t[k].title), cardBox(c),
    p(!local ? t[k].text : release.version ? fill(t[k].textLocal, { v: release.version }) : t[k].textLocalUnknown),
    c.empty ? null : p(t.files), c.camera ? null : p(T.card.strange, "warn"),
    asks ? p(t[system], "dim") : null, offline ? p(T.problems[release.state].title + ".", "warn") : null,
    row(button(t.button, work, true), button(t.no, wait)),
    offline ? el("div", { class: "links" }, link(T.button.zip, zip)) : null,
    el("details", {}, el("summary", {}, T.details), fill(T.card.details, { device: c.device, fs: c.fs, id: c.id })));
  const was = [offline && release.state, local && release.version].join();
  tick = () => {
    if (!cards.some((x) => x.id === c.id)) wait();
    else if (was !== [k === "install" && noNet() && newest().state, k === "install" && newest().state === "local" && newest().version].join()) confirm(c);
  };
}

// ---- working

async function work() {
  let id = 0;
  try { id = (await api("job", { type: role === "unlock" ? "unlock" : "install", card: chosen.id, port: cam.id, force })).id; } catch {
    // another window was quicker: follow what it has started
    let j;
    try { j = await api("job"); } catch { /* the program is gone: poll will say so */ }
    if (j && j.type === "program" && j.state === "run") { following(); return; }
    if (j && j.state === "run") { id = j.id; join(j); }
  }
  if (id) follow(id); else problem({ code: "card-error" });
}

function follow(id) {
  let was = "", drawn = "";
  const title = (j) => {
    const kind = j && j.was || chosen.kind;
    return role === "unlock" ? T.work.unlock : kind === "broken" ? T.work.repair : ["ml", "unfinished"].includes(kind) ? T.work.update : T.work.install;
  };
  const step = async () => {
    let j;
    try { j = await api("job"); } catch { timer = setTimeout(step, 1000); return; }
    if (ended) return;
    if (j && j.type === "program") { resume(); return; }
    if (j && j.id > id) { id = j.id; join(j); }
    if (j && j.id === id && j.state === "ok") { finished(j); return; }
    if (j && j.id === id && j.state === "error") { problem(j.problem, j); return; }
    const now = JSON.stringify(j);
    if (j && now !== was) {
      was = now;
      const first = name !== "work";
      const percent = (s) => s.state === "run" && j.percent ? el("progress", { max: 100, value: j.percent }) : null;
      // only the steps and the percentage have moved on: change those, or the turning circle starts again every time
      const around = JSON.stringify([title(j), j.asking, j.command]), old = main.querySelectorAll("ul.work li");
      if (around === drawn && old.length === j.steps.length) {
        j.steps.forEach((s, i) => {
          const li = old[i], bar = li.querySelector("progress"), want = percent(s);
          if (li.className !== s.state) li.className = s.state;
          if (bar && want) bar.value = j.percent; else if (bar) bar.remove(); else if (want) li.append(want);
        });
        timer = setTimeout(step, 250);
        return;
      }
      drawn = around;
      const list = el("ul", { class: "work" }, j.steps.map((s) => el("li", { class: s.state }, T.work.steps[j.type][s.id], percent(s))));
      const ask = j.asking ? T.work.ask[system] : null, m = T.work.manual;
      const box = el("div", {}, h1(title(j)), p(T.work.stay, "dim"),
        ask ? el("div", { class: "ask", role: "alert" }, el("h2", {}, ask.title), p(ask.text)) : null,
        j.command ? el("div", { class: "ask", role: "alert" }, el("h2", {}, m.title), p(m.text), el("code", { class: "line" }, j.command),
          row(button(m.copy, async (e) => { const b = e.target; if (await copy(j.command)) b.textContent = T.button.copied; }, true), button(T.button.cancel, () => api("cancel", {}).catch(() => 0))), p(m.wait, "dim")) : null, list);
      if (first) { show("work", "computer", h1(title(j))); }
      main.querySelector(".split > div").replaceChildren(...box.childNodes);
    }
    timer = setTimeout(step, 250);
  };
  show("work", "computer", h1(title()));
  step();
}

function finished(j) {
  if (j.type === "unlock") { keys(0, j.ejected); return; }
  const t = T.ready, same = j.written === 0 && !j.changed;
  if (j.force) checked = true;
  show("ready", "trash", h1(same ? t.titleSame : j.was === "ml" ? t.titleUpdate : t.title),
    p((j.version ? fill(t.version, { v: j.version }) + " " : "") + (j.ejected ? T.out.ejected : T.out[system])), steps(t.steps),
    row(button(t.yes, done, true), button(t.no, trash)));
}

function problem(pr, job) {
  const t = T.problems[pr.code] || T.problems["card-error"];
  const go = { retry: work, card: wait, zip, format, program }[t.action], mine = pr.code.startsWith("update-");
  show("problem-" + pr.code, mine ? "" : "bad", h1(t.title), p(fill(t[system] || t.text, { zip: zipName() })), job && job.danger ? p(T.danger, "warn") : null,
    row(go ? button(t.button, go, true) : el("a", { class: "btn main", href: LINKS.program, target: "_blank", rel: "noreferrer" }, T.program.download), mine ? button(T.program.without, start) : null),
    el("div", { class: "links" }, mine ? out(T.program.page, LINKS.releases) : null, ["offline", "limit"].includes(pr.code) ? link(T.button.zip, zip) : null, link(T.button.help, help)));
}

// ---- the camera steps, and its answer

function keys(i, ejected) {
  const list = T.keys.steps, s = list[i];
  const next = () => i + 1 < list.length ? keys(i + 1) : answer();
  const go = button(T.button.next, next, true);
  const count = s.seconds ? el("p", { class: "count" }, String(s.seconds)) : null;
  show("keys-" + (i + 1), s.pic, p(fill(T.keys.lead, { n: i + 1, total: list.length }), "lead"), h1(s.title),
    i === 0 && ejected !== undefined ? p(ejected ? T.out.ejected : T.out[system]) : null, p(s.text), count,
    row(go, i > 0 ? button(T.button.back, () => keys(i - 1)) : null));
  tick = () => { const c = cards.find((x) => unlocking(x) && x.bootflag === "ok"); if (c) recognised(c); }; // the camera has already done it
  if (s.seconds) {
    let left = s.seconds;
    go.disabled = true; go.hidden = true;
    const down = () => {
      if (--left > 0) { count.textContent = left; timer = setTimeout(down, 1000); } else { go.disabled = false; go.hidden = false; count.remove(); go.focus(); }
    };
    timer = setTimeout(down, 1000);
  }
}

function answer() {
  const t = T.answer;
  show("answer", "computer", h1(t.title), p(t.text), p(T.card.waiting, "dim"), p(T.card[system], "dim small"), el("p", { class: "warn", id: "hint", hidden: "" }),
    el("div", { class: "links" }, link(T.button.back, () => keys(T.keys.steps.length - 1))));
  tick = () => {
    const c = cards.find((x) => !x.refuse && (x.bootflag || x.script));
    const hint = document.getElementById("hint");
    hint.hidden = true;
    if (!c) {
      if (cards.length) { hint.textContent = refusalOrWrong(cards[0]); hint.hidden = false; }
    } else if (c.bootflag === "ok") unlocked(c);
    else answered(c.bootflag || "no", c);
  };
}
const refusalOrWrong = (c) => c.refuse ? refusal(c) : T.answer.wrong;

function answered(kind, c) {
  const t = T.answer[kind];
  role = "unlock"; flow = "first";
  show("answer-" + kind, kind === "ready" ? "computer" : "bad", h1(t.title), p(t.text), row(button(t.button, kind === "mismatch" ? firmware : () => keys(0, false), true)),
    el("div", { class: "links" }, kind === "ready" ? link(T.button.other, welcome) : [c ? link(T.answer.again, () => { chosen = c; confirm(c); }) : null, link(T.button.help, help)]));
}

function unlocked(c) {
  const t = T.unlocked;
  role = "install"; flow = "prepare2"; chosen = c;
  show("unlocked", "good", h1(t.title), p(t.text), row(button(t.same, () => confirm(c), true), button(t.other, format)));
}

// ---- the end

function done() {
  const t = T.done;
  show("done", "good", h1(t.title), p(t.text), p(t.tip), el("div", { class: "links" }, out(t.guide, LINKS.guide), out(t.issues, LINKS.issues), link(t.more, () => { checked = false; start(); })),
    row(button(T.button.quit, quit, true)));
}
function trash() {
  const t = T.trash;
  const check = () => { flow = "update"; role = "install"; force = true; wait(); };
  const unlock = () => { flow = "first"; role = "unlock"; force = checked = false; format(); };
  if (checked && cam && cam.unlock) { // the card is right, all of it: then it's the camera
    show("trash-unlock", "camera", h1(t.again.title), p(t.again.text), p(t.again.note, "dim"), row(button(t.unlock, unlock, true)),
      el("div", { class: "links" }, link(t.button, check), out(t.guide, LINKS.trouble)));
    return;
  }
  show("trash", "trash", h1(t.title), steps(t.steps), row(button(t.button, check, true)), cam && cam.unlock ? p(t.sure, "dim afterrow") : null,
    el("div", { class: "links" }, cam && cam.unlock ? link(t.unlock, unlock) : null, out(t.guide, LINKS.trouble)));
}

// ---- a zip chosen by the user

const zipName = () => (cam || CAMERAS[0]).zip.replace(/-v$/, "");

function zip() {
  const t = T.zip, back = chosen, page = (cam || CAMERAS[0]).page + "/releases";
  const input = el("input", { type: "file", accept: ".zip,application/zip", id: "zipfile" });
  show("zip", "", h1(t.title), p(fill(t.text, { zip: zipName() })), el("p", {}, out(page.replace("https://", ""), page)), input, row(button(t.button, () => input.click(), true), button(T.button.back, () => back ? confirm(back) : start())));
  input.addEventListener("change", async () => {
    if (!input.files.length) return;
    let r;
    try { r = await api("zip" + (cam ? "?port=" + cam.id : ""), input.files[0], true); } catch { r = { error: "zip-damaged" }; }
    if (r.error) { problem({ code: r.error }); return; }
    const box = main.querySelector(".split > div");
    box.replaceChildren(h1(t.title), p(r.version ? fill(t.ok, { v: r.version }) : t.okUnknown), row(button(T.button.next, () => back ? (ours(back) && !force ? work() : confirm(back)) : start(), true)));
  });
}

// ---- help

async function copy(text) {
  try { await navigator.clipboard.writeText(text); return true; } catch { return false; }
}
async function help() {
  let log;
  try { log = await api("log"); } catch { return; }
  log = "Screen: " + name + "\n" + log;
  const copied = await copy(log);
  const area = el("textarea", { readonly: "", "aria-label": T.helpTitle });
  area.value = log;
  const d = el("dialog", {}, el("h2", {}, T.helpTitle), p(copied ? T.helpCopied : T.helpSelect), p(T.helpText), area, el("p", {}, out(T.done.issues, LINKS.issues)), row(button(T.button.close, () => d.close(), true)));
  d.addEventListener("close", () => d.remove());
  document.body.append(d);
  d.showModal();
  area.select();
}

(async () => {
  TEXTS = await (await fetch("texts.en.json")).json();
  ({ system, version, links: LINKS, cameras: CAMERAS } = await api("info"));
  setCamera("");
  document.getElementById("foot").replaceChildren(el("p", {}, T.foot), out(T.licences, "licences.txt"), link(T.button.help, help), link(T.button.quit, quit));
  document.getElementById("foot").lastChild.id = "quit";
  new EventSource("api/alive"); // tells the program that this page is open
  addEventListener("pagehide", () => { if (!ended) fetch("api/bye", { method: "POST", keepalive: true, headers: { "X-Card-Installer": "1" } }); });
  await resume();
  poll();
})();
