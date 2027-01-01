// app.js: the page. Reads the photos, shares the work among the workers, shows and saves the picture
import { colourFit, lanczos, lanczosTaps, gaussKernel, cameraToSrgb, fitColour, LUT8, srgb16, srgbProfile, tiffHeader, exifTags, pictureTags, dngTags } from './picture.js';

const $ = (id) => document.getElementById(id);
const WORKERS = Math.max(1, Math.min(8, (navigator.hardwareConcurrency || 4) - 1));
const TILE = 768, EDGE = 40;            // engine.c; what the sharpening needs around a tile
// Sharpening: blur of pixel and lens (pixels of the big picture) and steps, by number of photos
const BLUR = (n) => (n < 6 ? 1.07 : 1.25), STEPS = (n) => (n < 6 ? 7 : 13), SINGLE = { blur: 1.03, steps: 5 };
const SHARP = { off: 0, soft: 0.5, normal: 1 };

// ----------------------------------------------------------------- workers

const pool = [];
let nextId = 1;
const waiting = new Map();

function spawn() {
  const w = new Worker(new URL('./worker.js', import.meta.url), { type: 'module' });
  w.onmessage = ({ data }) => {
    const j = waiting.get(data.id);
    if (!j) return;
    if (!data.done) { j.part?.(data); return; }
    waiting.delete(data.id);
    data.error ? j.no(new Error(data.error)) : j.yes(data);
  };
  w.onerror = (e) => { e.preventDefault(); stopWorkers(e.message || 'The page could not start its work. Reload it and try again.'); };
  return w;
}

// New workers from here on: what the old ones were doing is over, and their memory goes back
function stopWorkers(why = 'Stopped.') {
  for (const w of pool) w.terminate();
  pool.length = 0;
  const left = [...waiting.values()];
  waiting.clear();
  for (const j of left) j.no(new Error(why));
}
function startWorkers() { while (pool.length < WORKERS) pool.push(spawn()); }

const ask = (w, msg, give = [], part = null) => new Promise((yes, no) => { const id = nextId++; waiting.set(id, { yes, no, part }); w.postMessage({ ...msg, id }, give); });

// make(i) -> { msg, give } for i < n, each to the first free worker; take(result, i)
async function share(n, make, take, workers = pool.length) {
  let i = 0;
  await Promise.all(pool.slice(0, workers).map(async (w) => { while (i < n) { const k = i++, { msg, give } = make(k); await take(await ask(w, msg, give), k); } }));
}

// ------------------------------------------------------------------- steps

let S = null;           // the series: frames, big picture, finished pictures
let busy = false;

function step(text, part = null) {
  $('step').textContent = text;
  $('bar').style.width = part === null ? '0' : `${Math.round(part * 100)}%`;
}

async function run(files) {
  if (busy) return;
  files = [...files].filter((f) => /\.cr3$/i.test(f.name)).sort((a, b) => a.name.localeCompare(b.name, 'en', { numeric: true }));
  if (files.length < 2) return fail('Choose all the CR3 files of one series: 4, 8 or 16 photos.');
  if (files.length > 32) return fail(`These are ${files.length} photos. Choose one series only: 4, 8 or 16 photos.`);
  busy = true;
  S = null;
  stopWorkers();
  show('work');
  try {
    const t0 = performance.now(), module = await WebAssembly.compileStreaming(fetch(new URL('./engine.wasm', import.meta.url)));
    startWorkers();

    step('Reading the photos…', 0);
    const frames = [];
    let n = 0;
    await share(files.length, (i) => ({ msg: { job: 'decode', file: files[i] } }), (r, i) => { frames[i] = r; step(`Reading the photos… ${++n} of ${files.length}`, n / files.length); }, 3);
    const a = frames[0];
    for (const f of frames) {
      if (f.W !== a.W || f.H !== a.H || f.w !== a.w || f.orientation !== a.orientation || f.model !== a.model) throw new Error(`${f.name} is not from the same series: its size or orientation is different.`);
    }

    // one black level for the series (ps_core wants it the same; measured, it moves by 1 or 2)
    const black = frames.map((f) => f.black).sort((x, y) => x - y)[frames.length >> 1];
    for (const f of frames) f.black = black;

    const OW = a.w * 2, OH = a.h * 2, big = new Uint16Array(OW * OH * 3), part = new Float32Array(WORKERS);
    step('Merging…', 0);
    const meta = frames.map(({ name, ...f }) => f);
    const r = await Promise.all(pool.map((w, i) => ask(w, { job: 'merge', module, frames: meta, motion: true, first: i, step: WORKERS }, [], (m) => {
      if (m.rows) big.set(m.rows, m.y * OW * 3);
      else { part[i] = m.progress; step('Merging…', part.reduce((s, v) => s + v, 0) / WORKERS); }
    })));
    const bad = r.find((x) => x.rc);
    if (bad) throw new Error(bad.rc === 6 ? 'These photos do not match each other. Are they one series, from a tripod?' : `The merge stopped (${bad.rc}).`);
    stopWorkers();                  // the RAW samples and the decoders' memory are not needed now
    startWorkers();
    delete a.blob;
    S = { files, first: a, n: files.length, OW, OH, big, module, found: r[0].found, ca: new Float32Array(4) };

    step('Correcting the colours of the edges…');
    const tiles = colourTiles(S), points = [];
    await share(tiles.length, (i) => ({ msg: { job: 'colour', N: 256, tile: tiles[i] }, give: [tiles[i].a.buffer] }), (r, i) => { points[i] = r.point; });
    S.ca = colourFit(points.filter(Boolean), Math.hypot(a.w, a.h) / 2);
    $('size').value = S.n < 6 ? '20' : '40';       // the real detail of the series
    await develop();
    S.ms = performance.now() - t0;
    show('result');
    view.reset();
    report();
    compare();
  } catch (e) {
    console.error(e);
    S = null;
    stopWorkers();
    fail(e.message || String(e));
  } finally { busy = false; }
}

function colourTiles({ big, OW, OH }) {
  const N = 256, T = [];
  for (let y = 300; y < OH - N - 300; y += 1000) for (let x = 300; x < OW - N - 300; x += 1000) {
    const a = new Uint16Array(N * N * 3);
    for (let i = 0; i < N; i++) a.set(big.subarray(((y + i) * OW + x) * 3, ((y + i) * OW + x + N) * 3), i * N * 3);
    T.push({ a, ry: (y + N / 2 - OH / 2) / 2, rx: (x + N / 2 - OW / 2) / 2 });
  }
  return T;
}

// The big picture (or the single photo) -> sharpened, at the size asked
async function finish(src, blur, steps, text) {
  const { OW, OH, ow, oh, module, ca, first: a } = S, ratio = OW / ow, taps = lanczosTaps(ratio), size = Math.floor((TILE - 2 * EDGE - taps - 2) / ratio);
  const out = new Uint16Array(ow * oh * 3), tiles = [], gauss = gaussKernel(blur);
  for (let y = 0; y < oh; y += size) for (let x = 0; x < ow; x += size) tiles.push([x, y, Math.min(size, ow - x), Math.min(size, oh - y)]);
  const span = (o, n, all) => { const lo = Math.max(0, Math.floor((o + 0.5) * ratio - taps / 2) - EDGE), hi = Math.min(all, Math.ceil((o + n - 0.5) * ratio + taps / 2) + EDGE); return [lo, hi - lo]; };
  let done = 0;
  await share(tiles.length, (i) => {
    const [x, y, w, h] = tiles[i], [x0, sw] = span(x, w, OW), [y0, sh] = span(y, h, OH), fx = lanczos(OW, ow, x, w, x0, sw, taps), fy = lanczos(OH, oh, y, h, y0, sh, taps);
    const first = new Int32Array(w + h), weights = new Float32Array((w + h) * taps);
    first.set(fx.first); first.set(fy.first, w); weights.set(fx.w); weights.set(fy.w, w * taps);
    let piece, up = null;
    const cut = (from, W, cx, cy, cw, ch) => { const p = new Uint16Array(cw * ch * 3); for (let j = 0; j < ch; j++) p.set(from.subarray(((cy + j) * W + cx) * 3, ((cy + j) * W + cx + cw) * 3), j * cw * 3); return p; };
    if (src === S.big) piece = cut(src, OW, x0, y0, sw, sh);
    else {
      const ax = Math.max(0, (x0 >> 1) - 2), ay = Math.max(0, (y0 >> 1) - 2), bx = Math.min(a.w, ((x0 + sw) >> 1) + 3), by = Math.min(a.h, ((y0 + sh) >> 1) + 3);
      piece = cut(src, a.w, ax, ay, bx - ax, by - ay);
      up = { w: bx - ax, h: by - ay, dx: x0 - 2 * ax, dy: y0 - 2 * ay };
    }
    return { msg: { job: 'finish', module, src: piece, w: sw, h: sh, x0, y0, fw: OW, fh: OH, ow: w, oh: h, first, weights, taps, gauss, steps, ca, up }, give: [piece.buffer] };
  }, (r, i) => {
    const [x, y, w, h] = tiles[i];
    for (let j = 0; j < h; j++) out.set(r.out.subarray(j * w * 3, (j + 1) * w * 3), ((y + j) * ow + x) * 3);
    if (text) step(text, ++done / tiles.length);
  });
  return out;
}

// a quarter of the size, for the whole view
function small(p, w, h) {
  const W = w >> 2, H = h >> 2, o = new Uint16Array(W * H * 3);
  for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) for (let c = 0; c < 3; c++) {
    let s = 0;
    for (let j = 0; j < 4; j++) for (let i = 0; i < 4; i++) s += p[((y * 4 + j) * w + x * 4 + i) * 3 + c];
    o[(y * W + x) * 3 + c] = s >> 4;
  }
  return { data: o, w: W, h: H };
}

async function develop() {
  const mp = +$('size').value, k = Math.min(1, Math.sqrt((mp * 1e6) / (S.OW * S.OH)));
  S.ow = Math.round((S.OW * k) / 2) * 2;
  S.oh = Math.round((S.OH * k) / 2) * 2;
  S.done = S.one = null;
  S.turn = (S.turn ?? 0) + 1;      // a comparison still being made is of the old size
  S.done = await finish(S.big, BLUR(S.n), Math.round(STEPS(S.n) * SHARP[$('sharp').value]), 'Sharpening…');
  S.doneSmall = small(S.done, S.ow, S.oh);
  const wb = S.first.wb, m = cameraToSrgb(S.first.matrix, wb);
  S.colour = [0, 1, 2].flatMap((r) => [m[r * 3] * wb[0], m[r * 3 + 1], m[r * 3 + 2] * wb[2], 0]);
  // where green is full, more red or blue is no colour any more: without this, white turns pink
  S.full = [65535 / wb[0], 65535, 65535 / wb[2]];
  if (!S.gain) {
    const g = [], d = S.doneSmall.data, c = S.colour;
    for (let i = 0; i < d.length; i += 39) g.push((c[4] * d[i] + c[5] * d[i + 1] + c[6] * d[i + 2]) / 65535);
    g.sort((x, y) => x - y);
    S.gain = Math.min(8, Math.max(1, 0.62 / Math.max(g[Math.floor(g.length * 0.97)], 1e-3)));
  }
}

// The first photo alone, in the same size and colours, to look at the two side by side
async function compare() {
  const s = S, turn = s.turn, old = () => s !== S || s.turn !== turn;
  try {
    const r = await (s.single ??= ask(pool[0], { job: 'single', file: s.files[0] }));
    if (old()) return;
    if (r.w !== s.first.w || r.h !== s.first.h) return;
    const one = await finish(r.data, SINGLE.blur, $('sharp').value === 'off' ? 0 : SINGLE.steps);
    if (old()) return;
    s.oneSmall = small(one, s.ow, s.oh);
    const a = [], b = [], p = s.oneSmall.data, q = s.doneSmall.data, c = s.colour;
    for (let i = 0; i + 2 < p.length; i += 51) {
      if (Math.max(p[i], p[i + 1], p[i + 2]) > 60000 || Math.max(q[i], q[i + 1], q[i + 2]) > 60000) continue;
      a.push(p[i] / 65535, p[i + 1] / 65535, p[i + 2] / 65535);
      for (let k = 0; k < 3; k++) b.push((c[k * 4] * q[i] + c[k * 4 + 1] * q[i + 1] + c[k * 4 + 2] * q[i + 2]) / 65535);
    }
    s.oneColour = fitColour(a, b);
    s.one = one;
    view.draw();
  } catch (e) { console.warn('comparison', e); }
}

async function again() {
  if (busy || !S) return;
  busy = true;
  show('work');
  try { await develop(); show('result'); view.draw(); report(); compare(); } catch (e) { S = null; stopWorkers(); fail(e.message); } finally { busy = false; }
}

function report() {
  const used = S.found.filter((f) => f.ok).length, out = S.found.map((f, i) => (f.ok ? null : S.files[i].name)).filter(Boolean);
  const places = new Set(S.found.filter((f) => f.ok).map((f) => `${((Math.round(f.x * 2) % 4) + 4) % 4},${((Math.round(f.y * 2) % 4) + 4) % 4}`)).size;
  const mp = Math.round((S.ow * S.oh) / 1e6);
  $('facts').textContent = `${used} photos merged, ${S.ow} × ${S.oh} (${mp} MP), ${Math.round(S.ms / 1000)} s`;
  $('note').textContent = out.length ? `Left out, they don't match the others: ${out.join(', ')}.`
    : places < Math.min(S.n, 16) * 0.6 ? 'The sensor was not moved as in a pixel shift series: the picture has less noise, but not all the detail.' : '';
}

// -------------------------------------------------------------------- view

const view = {
  zoom: 0, x: 0.5, y: 0.5, split: 0.5, c: $('view'), off: [new OffscreenCanvas(1, 1), new OffscreenCanvas(1, 1)], asked: false,
  turned() { return S.first.orientation === 6 || S.first.orientation === 8; },
  size() { return this.turned() ? [S.oh, S.ow] : [S.ow, S.oh]; },
  fit() { const [w, h] = this.size(); return Math.min(this.c.width / w, this.c.height / h); },
  scale() { return this.zoom || this.fit(); },
  reset() { this.zoom = 0; this.x = this.y = this.split = 0.5; this.resize(); },
  resize() {
    if (!S?.done) return;
    const r = this.c.getBoundingClientRect(), d = window.devicePixelRatio || 1;
    this.c.width = Math.round(r.width * d);
    this.c.height = Math.round(r.height * d);
    this.draw();
  },
  draw() { if (!this.asked) { this.asked = true; requestAnimationFrame(() => { this.asked = false; this.paint(); }); } },
  paint() {
    if (!S?.done) return;
    const g = this.c.getContext('2d'), z = this.scale(), [w, h] = this.size(), cw = this.c.width, ch = this.c.height, vw = cw / z, vh = ch / z;
    this.x = vw >= w ? 0.5 : Math.min(1 - vw / 2 / w, Math.max(vw / 2 / w, this.x));
    this.y = vh >= h ? 0.5 : Math.min(1 - vh / 2 / h, Math.max(vh / 2 / h, this.y));
    const q = Math.min(z, 1), px = Math.ceil(cw / (z / q)), py = Math.ceil(ch / (z / q)), x0 = Math.floor(this.x * w - vw / 2), y0 = Math.floor(this.y * h - vh / 2);
    g.fillStyle = '#0c0d0f';
    g.fillRect(0, 0, cw, ch);
    g.imageSmoothingQuality = 'high';
    const cut = S.one ? Math.round(this.split * cw) : 0;
    const part = (k, data, sm, m, full, from, to) => {
      if (to <= from) return;
      const o = this.off[k];
      if (o.width !== px || o.height !== py) { o.width = px; o.height = py; }
      const t = o.getContext('2d'), I = t.createImageData(px, py);
      render(I.data, px, py, data, sm, m, full, x0, y0, 1 / q);
      t.putImageData(I, 0, 0);
      g.save();
      g.beginPath();
      g.rect(from, 0, to - from, ch);
      g.clip();
      g.drawImage(o, 0, 0, (px * z) / q, (py * z) / q);
      g.restore();
    };
    part(0, S.one, S.oneSmall, S.oneColour, [65535, 65535, 65535], 0, cut);
    part(1, S.done, S.doneSmall, S.colour, S.full, cut, cw);
    $('handle').style.display = S.one ? '' : 'none';
    $('handle').style.left = `${this.split * 100}%`;
    $('frame').setAttribute('aria-valuenow', Math.round(this.split * 100));
    $('frame').style.touchAction = this.zoom ? 'none' : 'pan-y';
    $('tag1').style.display = S.one ? '' : 'none';
    for (const [id, v] of [['zfit', 0], ['z1', 1], ['z2', 2]]) $(id).setAttribute('aria-pressed', String(this.zoom === v));
  },
};

// Screen pixels px x py of a picture: the first is (x0, y0), `s` picture pixels apart
function render(o, px, py, data, sm, m, [fr, fg, fb], x0, y0, s) {
  const ori = S.first.orientation, k = s >= 3 ? 4 : 1, d = k === 4 ? sm.data : data, W = k === 4 ? sm.w : S.ow, H = k === 4 ? sm.h : S.oh, g = (S.gain * 2 ** +$('light').value) / 65535;
  const T = m.map((v, i) => v * (i % 4 === 3 ? g * 65535 : g)), turned = ori === 6 || ori === 8, DW = turned ? H : W, DH = turned ? W : H;
  const L = (v) => LUT8[v <= 0 ? 0 : v >= 1 ? 4095 : (Math.sqrt(v) * 4095) | 0];
  for (let y = 0, i = 0; y < py; y++) {
    const Y = Math.floor((y0 + y * s) / k);
    for (let x = 0; x < px; x++, i += 4) {
      const X = Math.floor((x0 + x * s) / k);
      if (X < 0 || Y < 0 || X >= DW || Y >= DH) { o[i] = 12; o[i + 1] = 13; o[i + 2] = 15; o[i + 3] = 255; continue; }
      const u = ori === 6 ? Y : ori === 8 ? W - 1 - Y : ori === 3 ? W - 1 - X : X, v = ori === 6 ? H - 1 - X : ori === 8 ? X : ori === 3 ? H - 1 - Y : Y, p = (v * W + u) * 3, r = Math.min(d[p], fr), e = Math.min(d[p + 1], fg), b = Math.min(d[p + 2], fb);
      o[i] = L(T[0] * r + T[1] * e + T[2] * b + T[3]);
      o[i + 1] = L(T[4] * r + T[5] * e + T[6] * b + T[7]);
      o[i + 2] = L(T[8] * r + T[9] * e + T[10] * b + T[11]);
      o[i + 3] = 255;
    }
  }
}

// -------------------------------------------------------------------- save

const fileName = (ext) => `${S.files[0].name.replace(/\.cr3$/i, '')}-pixelshift.${ext}`;

function download(blob, name) {
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 60000);
}

// A RAW again: the sensor's own colours, all the exposure, for Lightroom, Camera Raw...
function dng() {
  const f = S.first, head = tiffHeader([...pictureTags(f, S.ow, S.oh), [0x0106, 'S', [34892]], ...dngTags(f)], exifTags(f), S.done.byteLength);
  return new Blob([head, S.done], { type: 'image/x-adobe-dng' });
}

function tiff() {
  const f = S.first, rows = 128, parts = [tiffHeader([...pictureTags(f, S.ow, S.oh), [0x0106, 'S', [2]], [0x8773, 'U', srgbProfile()]], exifTags(f), S.done.byteLength)], g = (S.gain * 2 ** +$('light').value) / 65535, T = S.colour.map((v) => v * g);
  const curve = Float32Array.from({ length: 65537 }, (_, i) => srgb16((i / 65536) ** 2)), L = (v) => curve[v <= 0 ? 0 : v >= 1 ? 65536 : (Math.sqrt(v) * 65536) | 0] + 0.5;
  for (let y = 0; y < S.oh; y += rows) {
    const d = S.done.subarray(y * S.ow * 3, Math.min(S.oh, y + rows) * S.ow * 3), o = new Uint16Array(d.length);
    for (let i = 0; i < d.length; i += 3) {
      const r = Math.min(d[i], S.full[0]), e = d[i + 1], b = Math.min(d[i + 2], S.full[2]);
      o[i] = L(T[0] * r + T[1] * e + T[2] * b); o[i + 1] = L(T[4] * r + T[5] * e + T[6] * b); o[i + 2] = L(T[8] * r + T[9] * e + T[10] * b);
    }
    parts.push(new Blob([o]));
  }
  return new Blob(parts, { type: 'image/tiff' });
}

async function jpeg() {
  const [w, h] = view.size(), c = new OffscreenCanvas(w, h), g = c.getContext('2d');
  for (let y = 0; y < h; y += 256) {
    const n = Math.min(256, h - y), I = g.createImageData(w, n);
    render(I.data, w, n, S.done, S.doneSmall, S.colour, S.full, 0, y, 1);
    g.putImageData(I, 0, y);
  }
  // the date and the exposure of the first photo, right after the JPEG's two first bytes
  const b = await c.convertToBlob({ type: 'image/jpeg', quality: 0.95 }), f = S.first;
  const x = new Uint8Array(tiffHeader([[0x010f, 'A', f.make ?? 'Canon'], [0x0110, 'A', f.model], [0x0131, 'A', 'Magic Lantern pixel shift']], exifTags(f), 0)), n = x.length + 8;
  return new Blob([b.slice(0, 2), new Uint8Array([0xff, 0xe1, n >> 8, n & 255, 69, 120, 105, 102, 0, 0]), x, b.slice(2)], { type: 'image/jpeg' });
}

async function save(make, ext, b) {
  if (!S?.done || b.disabled) return;
  b.disabled = true;
  await new Promise((r) => setTimeout(r, 30));          // the button shows it first
  try { download(await make(), fileName(ext)); } catch (e) { $('note').textContent = `Not saved: ${e.message}`; } finally { b.disabled = false; }
}

// -------------------------------------------------------------------- page

function show(id) { for (const s of ['start', 'work', 'result']) $(s).hidden = s !== id; if (id === 'result') requestAnimationFrame(() => view.resize()); }
// A wrong choice with a picture on the screen: the picture stays
function fail(text) { if (S?.done) { $('note').textContent = text; return; } show('start'); $('error').textContent = text; }

const drop = $('drop');
$('files').onchange = (e) => { $('error').textContent = ''; run(e.target.files); e.target.value = ''; };
for (const t of ['dragenter', 'dragover']) window.addEventListener(t, (e) => { e.preventDefault(); drop.classList.add('over'); });
for (const t of ['dragleave', 'drop']) window.addEventListener(t, (e) => { e.preventDefault(); drop.classList.remove('over'); });
window.addEventListener('drop', (e) => { $('error').textContent = ''; run(e.dataTransfer.files); });
window.addEventListener('resize', () => view.resize());

$('sharp').onchange = $('size').onchange = again;
$('light').oninput = () => view.draw();
$('dng').onclick = (e) => save(dng, 'dng', e.currentTarget);
$('tiff').onclick = (e) => save(tiff, 'tif', e.currentTarget);
$('jpg').onclick = (e) => save(jpeg, 'jpg', e.currentTarget);
$('new').onclick = () => { if (!busy) { S = null; stopWorkers(); $('error').textContent = ''; show('start'); } };

const setZoom = (z) => { view.zoom = z; view.draw(); };
$('zfit').onclick = () => setZoom(0);
$('z1').onclick = () => setZoom(1);
$('z2').onclick = () => setZoom(2);

let grab = null;
$('frame').onpointerdown = (e) => {
  if (!S?.done) return;
  const r = view.c.getBoundingClientRect(), onLine = S.one && Math.abs(e.clientX - r.left - view.split * r.width) < 24;
  grab = { line: onLine, x: e.clientX, y: e.clientY, vx: view.x, vy: view.y, moved: false, r };
  $('frame').setPointerCapture(e.pointerId);
};
$('frame').onpointermove = (e) => {
  if (!grab || !S?.done) return;
  const dx = e.clientX - grab.x, dy = e.clientY - grab.y;
  if (Math.hypot(dx, dy) > 4) grab.moved = true;
  if (grab.line) view.split = Math.min(1, Math.max(0, (e.clientX - grab.r.left) / grab.r.width));
  else {
    const [w, h] = view.size(), k = (window.devicePixelRatio || 1) / view.scale();
    view.x = grab.vx - (dx * k) / w;
    view.y = grab.vy - (dy * k) / h;
  }
  view.draw();
};
$('frame').onpointerup = (e) => {
  if (grab && !grab.moved && !grab.line) {          // a click: closer there, or the whole picture again
    if (view.zoom) view.zoom = 0;
    else {
      const [w, h] = view.size(), z = view.scale(), d = window.devicePixelRatio || 1;
      view.x += ((e.clientX - grab.r.left) * d - view.c.width / 2) / z / w;
      view.y += ((e.clientY - grab.r.top) * d - view.c.height / 2) / z / h;
      view.zoom = 1;
    }
    view.draw();
  }
  grab = null;
};
$('frame').onkeydown = (e) => {
  const m = { ArrowLeft: -0.02, ArrowRight: 0.02 }[e.key];
  if (m) { view.split = Math.min(1, Math.max(0, view.split + m)); view.draw(); e.preventDefault(); }
};

// for the tests
window.pixelshift = { run, state: () => S, busy: () => busy, view, dng, tiff, jpeg };
