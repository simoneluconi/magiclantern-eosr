// node shot.mjs URL OUTDIR NAME:WIDTH ... | -     pictures of the page in Chrome or Edge; -: the names come in on stdin
import { spawn } from "node:child_process"; import { mkdirSync, writeFileSync } from "node:fs"; import { tmpdir } from "node:os";
const [url, out, ...shots] = process.argv.slice(2); mkdirSync(out, { recursive: true });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const chrome = spawn(process.env.BROWSER || "C:/Program Files/Google/Chrome/Application/chrome.exe", ["--headless=new", "--remote-debugging-port=0", "--no-first-run", "--hide-scrollbars", "--window-size=1180,820", "--user-data-dir=" + tmpdir() + "/wcshot" + process.pid, "about:blank"], { stdio: ["ignore", "ignore", "pipe"] });
const wsUrl = await new Promise((ok) => { let t = ""; chrome.stderr.on("data", (d) => { t += d; const m = /listening on (ws:\S+)/.exec(t); if (m) ok(m[1]); }); });
const ws = new WebSocket(wsUrl); await new Promise((r) => ws.addEventListener("open", r));
let n = 0, session; const waiting = new Map();
ws.addEventListener("message", (e) => { const m = JSON.parse(e.data); if (m.id) { const f = waiting.get(m.id); waiting.delete(m.id); f(m); } else if (m.method === "Runtime.exceptionThrown" || m.method === "Log.entryAdded" && m.params.entry.level === "error") console.log("PAGE ERROR", JSON.stringify(m.params).slice(0, 400)); });
const cdp = (method, params = {}) => new Promise((ok) => { waiting.set(++n, ok); ws.send(JSON.stringify({ id: n, method, params, sessionId: session })); }).then((m) => { if (m.error) throw new Error(m.error.message); return m.result; });
const t = (await cdp("Target.getTargets")).targetInfos.find((t) => t.type === "page");
session = (await cdp("Target.attachToTarget", { targetId: t.targetId, flatten: true })).sessionId;
for (const d of ["Page", "Runtime", "Log"]) await cdp(d + ".enable");
await cdp("Page.navigate", { url }); await sleep(1500);
async function* lines() { if (shots[0] !== "-") { yield* shots; return; } let b = ""; for await (const d of process.stdin) { b += d; for (let i; (i = b.indexOf("\n")) >= 0; b = b.slice(i + 1)) yield b.slice(0, i); } }
for await (const s of lines()) {
  const [name, width, ...js] = s.split(":");
  const w = +width || 1180;
  if (js.length) { const r = await cdp("Runtime.evaluate", { expression: js.join(":"), awaitPromise: true, returnByValue: true }); if (r.exceptionDetails) console.log("JS", r.exceptionDetails.text); else if (r.result.value !== undefined) console.log(name, r.result.value); await sleep(1600); }
  await cdp("Emulation.setDeviceMetricsOverride", { width: w, height: 820, deviceScaleFactor: 1, mobile: false }); await sleep(250);
  const tall = (await cdp("Runtime.evaluate", { expression: "document.documentElement.scrollHeight" })).result.value;
  const wide = (await cdp("Runtime.evaluate", { expression: "document.documentElement.scrollWidth" })).result.value; if (wide > w) console.log(name, "WIDER", wide);
  await cdp("Emulation.setDeviceMetricsOverride", { width: w, height: Math.max(820, tall), deviceScaleFactor: 1, mobile: false }); await sleep(250);
  writeFileSync(out + "/" + name + ".png", Buffer.from((await cdp("Page.captureScreenshot", { format: "png" })).data, "base64"));
  await cdp("Emulation.clearDeviceMetricsOverride");
  console.log("on " + (await cdp("Runtime.evaluate", { expression: "document.getElementById('screen').dataset.screen.split('-')[0]" })).result.value); console.log("shot " + name);
}
await cdp("Browser.close").catch(() => {}); ws.close(); process.exit(0);
