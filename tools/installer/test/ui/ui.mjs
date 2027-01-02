// Goes through every screen of the page in a real browser (Edge or Chrome, without a window), clicking as a person
// would, with the app on test cards (test/linux/serve.py). Saves a picture of each screen.
//
//   node ui.mjs <browser program> <control address printed by serve.py> <folder for the pictures> [empty folder for the browser's profile]
import { spawn } from "node:child_process";
import { mkdirSync, writeFileSync } from "node:fs";
import { join } from "node:path";

const [browserPath, control, out, profile] = process.argv.slice(2);
mkdirSync(out, { recursive: true });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function rig(cmd, more = {}) {
  const r = await fetch(control, { method: "POST", body: JSON.stringify({ cmd, ...more }) });
  const v = await r.json();
  if (!r.ok) throw new Error(`${cmd} ${JSON.stringify(more)}: ${v}`);
  return v;
}

// ---- the browser, through its debugging protocol

const edge = spawn(browserPath, ["--headless=new", "--remote-debugging-port=0", "--edge-skip-compat-layer-relaunch", "--no-first-run", "--disable-extensions", "--hide-scrollbars",
  "--force-prefers-reduced-motion", "--window-size=1180,820", "--user-data-dir=" + profile, "about:blank"], { stdio: ["ignore", "ignore", "pipe"] });
const wsUrl = await new Promise((ok, no) => {
  let text = "";
  edge.stderr.on("data", (d) => { text += d; const m = /DevTools listening on (ws:\S+)/.exec(text); if (m) ok(m[1]); });
  edge.on("exit", () => no(new Error("the browser ended: " + text)));
});
const ws = new WebSocket(wsUrl);
await new Promise((r) => ws.addEventListener("open", r));
let n = 0, session;
const waiting = new Map(), errors = [];
ws.addEventListener("message", (e) => {
  const m = JSON.parse(e.data);
  if (m.id) { const [ok, no] = waiting.get(m.id); waiting.delete(m.id); m.error ? no(new Error(m.error.message)) : ok(m.result); return; }
  if (m.method === "Runtime.exceptionThrown") errors.push(m.params.exceptionDetails.exception?.description || m.params.exceptionDetails.text);
  if (m.method === "Log.entryAdded" && m.params.entry.level === "error") errors.push(m.params.entry.text + " " + (m.params.entry.url || ""));
  if (m.method === "Network.requestWillBeSent" && !/^(http:\/\/127\.0\.0\.1:|data:|about:)/.test(m.params.request.url)) errors.push("outside request: " + m.params.request.url);
});
const cdp = (method, params = {}) => new Promise((ok, no) => { waiting.set(++n, [ok, no]); ws.send(JSON.stringify({ id: n, method, params, sessionId: session })); });
const { targetInfos } = await cdp("Target.getTargets");
session = (await cdp("Target.attachToTarget", { targetId: targetInfos.find((t) => t.type === "page").targetId, flatten: true })).sessionId;
for (const d of ["Page", "Runtime", "Log", "Network"]) await cdp(d + ".enable");

async function js(expression) {
  const r = await cdp("Runtime.evaluate", { expression, awaitPromise: true, returnByValue: true, userGesture: true });
  if (r.exceptionDetails) throw new Error(r.exceptionDetails.exception?.description || expression);
  return r.result.value;
}
async function until(what, expression, ms = 30000) {
  for (const end = Date.now() + ms; Date.now() < end; await sleep(60)) if (await js(expression)) return;
  throw new Error(`waited for ${what}; on the page: ${await js("document.querySelector('main').innerText")}`);
}
const at = (id, ms) => until("screen " + id, `!!document.getElementById("s-${id}")`, ms);
async function click(label) {
  const r = await js(`(() => { const b = [...document.querySelectorAll("button")].filter((b) => b.offsetParent && (b.textContent === ${JSON.stringify(label)} || b.querySelector("b")?.textContent === ${JSON.stringify(label)}));
    if (b.length !== 1) return "found " + b.length + " in: " + [...document.querySelectorAll("button")].map((x) => x.textContent).join(" | "); b[0].click(); return ""; })()`);
  if (r) throw new Error(`button "${label}": ${r}`);
}

const texts = [];
let count = 0;
async function shot(name, width = 1180) {
  await sleep(150);
  const w = await js("document.documentElement.scrollWidth > innerWidth");
  if (w) errors.push(name + ": wider than the window");
  const tall = await js("document.documentElement.scrollHeight");
  await cdp("Emulation.setDeviceMetricsOverride", { width, height: Math.max(820, tall), deviceScaleFactor: 1, mobile: false });
  const { data } = await cdp("Page.captureScreenshot", { format: "png" });
  await cdp("Emulation.clearDeviceMetricsOverride");
  const file = `${String(++count).padStart(2, "0")}-${name}.png`;
  writeFileSync(join(out, file), Buffer.from(data, "base64"));
  const text = await js("((document.querySelector('dialog') ? '' : document.getElementById('news').innerText + '\\n') + (document.querySelector('dialog') || document.querySelector('main')).innerText).trim().replace(/\\n\\s*\\n+/g, '\\n')");
  texts.push(`--- ${file}${tall > 820 ? "  (height " + tall + ")" : ""}\n${text}`);
}
async function open(system, set = {}) {
  await rig("set", { values: { system, github_up: true, permission: "yes", latest: "0.6.3", cameras: "", ...set } });
  const url = await rig("restart");
  await cdp("Page.navigate", { url: "about:blank" });
  await cdp("Page.navigate", { url });
  await until("the page", "!!document.querySelector('main h1')");
}
const insert = (card, more) => rig("insert", { card, ...more });
async function remove() { // and give the page the time to see it: nobody changes a card in less
  await rig("remove");
  await sleep(1800);
}
function expect(what, got, want) { if (JSON.stringify(got) !== JSON.stringify(want)) throw new Error(`${what}: ${JSON.stringify(got)}, not ${JSON.stringify(want)}`); }

async function questions() {
  await at("welcome"); await click("Start");
  await at("camera"); await click("EOS R6");
  await at("firmware"); await click("It says 1.9.0");
  await at("choose");
}
async function cameraSteps() {
  for (let i = 1; i <= 6; i++) {
    await at("keys-" + i, 20000);
    await until("the button", "[...document.querySelectorAll('main .btn.main')].some((b) => !b.hidden)", 15000);
    if (i < 6) await click("Next");
  }
}

try {
  // ---- first time, on Windows, and every picture on the way
  await insert("old"); await remove(); // the reader gets its number
  await open("windows");
  await at("welcome"); await shot("welcome"); await click("Start");
  await at("camera"); await shot("camera"); await click("Another camera");
  await at("wrong-camera"); await shot("wrong-camera"); await click("Back");
  await at("camera"); await click("EOS R6");
  await at("firmware"); await shot("firmware"); await click("Another number");
  await at("wrong-firmware"); await shot("wrong-firmware"); await click("Back");
  await at("firmware"); await click("It says 1.9.0");
  await at("choose"); await shot("choose"); await click("First time on this camera");
  await at("format-small"); await shot("format-small"); await click("I've done it");
  await at("card"); await shot("card-waiting");
  await insert("sdxc"); await until("the card", "!!document.querySelector('.sd.no')"); await shot("card-too-large"); await remove();
  await until("no card", "!document.querySelector('.sd')");
  await insert("small"); await until("the card", "!!document.querySelector('.sd .btn')"); await shot("card-found"); await click("Use this card");
  await at("confirm-unlock"); await shot("confirm-unlock");
  await rig("set", { values: { permission: "slow" } });
  await click("Yes, go on");
  await until("the question", "!!document.querySelector('.ask')"); await shot("work-permission-windows");
  await cdp("Page.reload"); await at("work"); await until("the question again", "!!document.querySelector('.ask')"); // a reload joins the job
  await at("keys-1"); await cdp("Page.reload"); await sleep(500); await at("keys-1"); await shot("keys-1"); await click("Next");
  await remove();
  expect("script", await rig("script", { card: "small", log: "none" }), true);
  for (let i = 2; i <= 6; i++) {
    await at("keys-" + i);
    if (i === 5) { await shot("keys-5-counting"); await until("the count", "!document.querySelector('.count')", 15000); }
    await shot("keys-" + i); await click("Next");
  }
  await at("answer"); await shot("answer");
  await insert("photos"); await until("the hint", "!document.getElementById('hint').hidden"); await shot("answer-wrong-card"); await remove();
  await insert("small"); await at("answer-no"); await shot("answer-no"); await remove(); await click("Do the camera steps again");
  await rig("script", { card: "small", log: "partial" });
  await cameraSteps(); await click("Next"); await at("answer");
  await rig("restart").then((url) => cdp("Page.navigate", { url })); await at("welcome"); // the program was closed in between
  await insert("small"); await at("answer-partial"); await shot("answer-partial"); await click("Do the camera steps again");
  await at("keys-1"); await sleep(3500); await at("keys-1"); await remove(); // with the card still in the computer
  await rig("script", { card: "small", log: "mismatch" });
  await cameraSteps(); await click("Next"); await at("answer");
  await insert("small"); await at("answer-mismatch"); await shot("answer-mismatch"); await remove(); await click("Show me where to look");
  await at("firmware"); await click("It says 1.9.0"); await at("choose");
  await rig("script", { card: "small", log: "ok" });
  await click("First time on this camera"); await click("I've done it"); // the user comes back: the card says it's done
  await insert("small"); await until("the card", "!!document.querySelector('.sd .btn')"); await click("Use this card");
  await at("unlocked"); await shot("unlocked"); await click("Use another card");
  await at("format-ml"); await shot("format-ml"); await click("I've done it");
  await until("the card", "!!document.querySelector('.sd .btn')"); await click("Use this card");
  await at("confirm-install"); await shot("confirm-install"); await click("Yes, go on");
  await until("the question", "!!document.querySelector('.ask')"); await shot("work-install");
  await at("ready"); await shot("ready"); await remove();
  expect("camera", await rig("power", { card: "small" }), "ml");
  await click("The menu doesn't open"); await at("trash"); await shot("trash"); await click("Check the card");
  await insert("small"); await until("the card", "!!document.querySelector('.sd .btn')"); await click("Use this card");
  await at("confirm-install"); await click("Yes, go on"); await at("ready"); await shot("ready-nothing-changed"); await remove();
  await click("The menu doesn't open"); await at("trash-unlock"); await shot("trash-unlock"); await click("Unlock this camera"); await at("format-small");
  await js("done()"); await at("done"); await shot("done");
  await click("Copy details for help"); await until("the details", "!!document.querySelector('dialog[open]')"); await shot("help"); await click("Close");
  await click("Prepare or update another card"); await at("welcome");

  // ---- another card, with photos on it; two cards at once can't be made with one reader
  await rig("set", { values: { permission: "yes" } });
  await questions(); await click("Prepare another card"); await at("format-ml"); await shot("format-ml-another"); await click("I've done it");
  await insert("usb"); await until("the card", "!!document.querySelector('.sd .btn')"); await click("Use this card"); await at("confirm-install"); await shot("confirm-not-from-a-camera");
  await remove(); await at("card"); // it goes back by itself
  await insert("photos"); await until("the card", "!!document.querySelector('.sd .btn')"); await click("Use this card"); await at("confirm-install"); await shot("confirm-with-photos");
  await rig("set", { values: { permission: "no" } });
  await click("Yes, go on"); await at("problem-declined"); await shot("problem-declined");
  await rig("set", { values: { permission: "yes" } });
  await click("Try again"); await at("ready"); await remove();
  expect("camera", await rig("power", { card: "photos" }), "ml");

  // ---- update, with the card in the reader from the start
  await insert("old"); await open("windows");
  await at("found-ml"); await until("the newest version", "document.querySelector('main').innerText.includes('0.6.3')"); await shot("found-update");
  const asked = await rig("asked");
  await rig("fault", { step: "move ML/modules" });
  await click("Update this card"); await at("problem-card-error"); await shot("problem-card-error");
  await open("windows"); await at("found-unfinished"); await until("the newest version", "document.querySelector('main').innerText.includes('0.6.3')"); await shot("found-unfinished");
  await click("Finish it now"); await at("ready"); await shot("ready-updated"); await remove();
  expect("questions for an update", await rig("asked"), asked);
  expect("camera", await rig("power", { card: "old" }), "ml");
  await open("windows"); await at("welcome");
  await insert("old"); await at("found-newest"); await shot("found-newest"); await click("Install it again"); await at("ready"); await remove();
  await insert("broken"); await open("windows"); await at("found-broken"); await shot("found-broken"); await click("Repair this card"); await at("ready"); await remove();
  expect("camera", await rig("power", { card: "broken" }), "ml");

  // ---- no internet, and a file from the user
  await insert("new"); await open("windows", { github_up: false }); await at("found-ml");
  await until("offline", "document.querySelector('main').innerText.includes('no internet')"); await shot("found-offline");
  await click("Update this card"); await at("problem-offline"); await shot("problem-offline");
  await click("Use a file I already have"); await at("zip"); await shot("zip");
  const give = (name, base64) => js(`(async () => { const d = new DataTransfer(); const b = Uint8Array.from(atob(${JSON.stringify(base64)}), (c) => c.charCodeAt(0));
    d.items.add(new File([b], ${JSON.stringify(name)})); const i = document.getElementById("zipfile"); i.files = d.files; i.dispatchEvent(new Event("change")); })()`);
  await give("photo.zip", Buffer.from("hello").toString("base64")); await at("problem-zip-damaged"); await shot("problem-zip-damaged"); await click("Choose another file");
  await give("release.zip", await rig("zip", { version: "0.6.2" })); await until("the version", "document.querySelector('main').innerText.includes('0.6.2')", 10000); await remove();
  await js("start()"); await at("welcome"); await insert("new"); await at("found-ml");
  await until("the file", "document.querySelector('main').innerText.includes('In your file')"); await shot("found-with-a-file"); await remove();
  await at("welcome"); await questions(); await click("Prepare another card"); await click("I've done it"); await rig("edit", { card: "photos", delete: ["autoexec.bin"] });
  await insert("usb"); await until("the card", "!!document.querySelector('.sd .btn')"); await click("Use this card"); await at("confirm-install");
  await until("its version", "document.querySelector('main').innerText.includes('0.6.2')"); await shot("confirm-with-a-file"); await remove();

  // ---- GitHub has had enough questions
  await insert("new"); await open("windows", { github_code: 403 }); await at("found-ml"); await until("no answer", "document.querySelector('main').innerText.includes('GitHub')"); await shot("found-limit");
  await click("Update this card"); await at("problem-limit"); await shot("problem-limit"); await rig("set", { values: { github_code: 200 } }); await remove();

  // ---- other problems and systems
  await insert("new", { locked: true }); await open("windows"); await at("welcome"); await questions(); await click("Update a card");
  await until("the card", "!!document.querySelector('.sd.no')"); await shot("card-locked"); await remove();
  await rig("edit", { card: "new", delete: ["ML/modules/R6_190.sym"] });
  await insert("new"); await open("darwin", { permission: "slow" }); await at("found-unfinished"); await click("Do something else"); await questions();
  await click("Prepare another card"); await shot("format-ml-mac"); await click("I've done it"); await until("the card", "!!document.querySelector('.sd .btn')"); await remove();
  await until("no card", "!document.querySelector('.sd')"); await shot("card-waiting-mac");
  await rig("edit", { card: "sdxc" }); await insert("sdxc"); await until("the card", "!!document.querySelector('.sd .btn')"); await click("Use this card");
  await at("confirm-install"); await shot("confirm-install-mac"); await click("Yes, go on"); await until("the question", "!!document.querySelector('.ask')"); await shot("work-permission-mac"); await at("ready"); await remove();
  await open("linux", { permission: "nobody" }); await questions(); await click("First time on this camera"); await click("I've done it");
  await rig("edit", { card: "usb" }); await insert("usb"); await until("the card", "!!document.querySelector('.sd .btn')"); await click("Use this card"); await at("confirm-unlock"); await click("Yes, go on");
  await until("the line", "!!document.querySelector('code.line')"); await shot("work-manual-linux");
  await rig("restart").catch(() => 0); // the program goes away under the page
  await at("lost", 15000); await shot("lost"); await remove();
  await open("windows"); await at("welcome"); await click("Close the program"); await at("closed"); await shot("closed");

  // ---- a program that knows several cameras: a made-up one, with two firmwares and nothing to unlock
  await open("windows", { cameras: "1" }); await at("welcome"); await shot("several-welcome"); await click("Start");
  await at("camera"); await shot("several-camera"); await click("Another camera"); await at("wrong-camera"); await shot("several-wrong-camera"); await click("Back");
  await click("EOS R6"); await at("firmware"); await click("It says 1.9.0"); await until("the unlock", "!!document.getElementById('choose-first')"); await click("Back"); await click("Back");
  await click("EOS X1"); await at("firmware"); await shot("several-firmware"); await click("Another number"); await at("wrong-firmware"); await shot("several-wrong-firmware"); await click("Back");
  await click("It says 1.0.0"); await at("choose"); expect("nothing to unlock", await js("!!document.getElementById('choose-first')"), false); await shot("several-choose");
  await click("Prepare another card"); await click("I've done it"); await insert("x1"); await until("the card", "!!document.querySelector('.sd .btn')"); await click("Use this card");
  await at("confirm-install"); await click("Yes, go on"); await at("ready"); await shot("several-ready"); await remove();
  await js("start()"); await at("welcome"); await insert("x1"); await at("found-newest"); await shot("several-found"); await click("Do something else"); await questions();
  await click("Prepare another card"); await click("I've done it"); await until("the other camera's card", "!!document.querySelector('.sd.no')"); await shot("several-other-card"); await remove();
  await js("start()"); await at("welcome"); await click("Start"); await click("EOS X1"); await click("It says 1.1.0"); await click("Update a card"); // the camera has a new firmware now
  await insert("x1"); await until("the card", "!!document.querySelector('.sd .btn')"); await click("Use this card"); await at("confirm-install"); await click("Yes, go on"); await at("ready");
  await until("its version", "document.querySelector('main').innerText.includes('0.2')"); await remove();

  // ---- a newer version of this program
  const line = (text, ms) => until("the line above the page", `document.getElementById("news").innerText.includes(${JSON.stringify(text)})`, ms);
  const noLine = async (where) => expect("the line above " + where, await js('document.getElementById("news").hidden'), true);
  await noLine("without a newer one"); await rig("program", { version: "0.10.0" });
  await open("windows"); await at("welcome"); await line("newer version"); await shot("program-newer"); await shot("program-newer-narrow", 480);
  await click("Start"); await at("camera"); await click("Another camera"); await at("wrong-camera"); await line("Update it first"); await shot("program-newer-wrong-camera");
  await click("Back"); await click("EOS R6"); await click("It says 1.9.0"); await click("Prepare another card"); await at("format-ml"); await noLine("a screen with steps");
  await js("start()"); await at("welcome"); await insert("old"); await at("found-newest"); await line("newer version"); await shot("program-newer-with-card");
  await rig("downloads", { wait: true });
  await click("Update this program"); await at("program"); await until("the first step", "document.getElementById('step-get').className === 'run'"); await shot("program-updating"); await noLine("the update");
  await cdp("Page.reload"); await sleep(500); await at("program"); // a reload follows it again
  const address = await js("location.href");
  await rig("downloads", { wait: false });
  await line("up to date now"); await at("found-newest"); await shot("program-updated"); await rig("taken-over");
  expect("the address", await js("location.href"), address); expect("the version", await js("version"), "0.10.0");
  await click("Do something else"); await at("welcome"); await noLine("the next screen"); await remove();
  await rig("program", { version: "0.10.0", locked: true }); await open("windows"); await line("newer version"); await click("Update this program");
  await at("problem-update-place"); await shot("program-not-replaced"); expect("the download", await js("document.querySelector('a.btn.main').href"), "https://github.com/simoneluconi/magiclantern-eosr/releases/latest/download/Magic-Lantern-Installer-Windows.exe");
  await click("Go on with this one"); await at("welcome"); await line("newer version"); await rig("program");

  // ---- every problem text, and a narrow window
  await open("darwin"); await at("welcome");
  for (const code of Object.keys(await js("T.problems"))) {
    await js(`problem({ code: ${JSON.stringify(code)} }, { danger: ${code === "check-failed"} })`);
    await at("problem-" + code);
    if (["denied", "no-access", "check-failed", "no-space", "bad-fs", "busy", "update-download", "update-moved"].includes(code)) await shot("problem-" + code + (["denied", "no-access", "update-moved"].includes(code) ? "-mac" : ""));
  }
  await cdp("Emulation.setDeviceMetricsOverride", { width: 480, height: 800, deviceScaleFactor: 1, mobile: false });
  await js("firmware()"); await shot("narrow-firmware", 480);
  const expected = errors.filter((e) => !/Failed to load resource|ERR_CONNECTION|ERR_INCOMPLETE/.test(e));
  expect("errors on the page", expected, []);
  console.log("ALL OK,", count, "pictures");
} catch (e) {
  console.log("FAILED:", e.message, errors);
  await shot("failed").catch(() => 0);
  process.exitCode = 1;
} finally {
  writeFileSync(join(out, "texts.txt"), texts.join("\n\n"));
  await cdp("Browser.close").catch(() => 0);
  await rig("end").catch(() => 0);
}
