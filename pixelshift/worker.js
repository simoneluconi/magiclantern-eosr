// worker.js: the heavy steps, one job at a time per worker. app.js sends { job, id, ... } and gets
// { id, ... } back; the merged rows come as they are ready.
import { FlashRaw } from './flashraw/browser.js';
import { upscale2, colourShift } from './picture.js';

let E, hooks = {};

const env = {
  read_rows: (frame, y, rows, ptr) => hooks.read(frame, y, rows, ptr),
  emit_rows: (y, rows, ptr) => hooks.emit(y, rows, ptr),
  progress: (p) => hooks.progress?.(p),
};

async function engine(module) {
  E ??= (await WebAssembly.instantiate(module, { env })).exports;
  E.e_reset();
  return E;
}

function room(bytes) {
  const p = E.e_alloc(bytes);
  if (!p) throw new Error('Not enough memory.');
  return p;
}

// ---------------------------------------------------------------- one photo

const median = (a) => a.sort((x, y) => x - y)[a.length >> 1];

// The black level as this photo has it: the columns left of the picture see no light
function blackLevel(d, W, H, left, given) {
  if (left < 24) return given;
  const s = [];
  for (let y = H >> 2; y < H - (H >> 2); y += 7) for (let x = 8; x < left - 12; x += 3) s.push(d[y * W + x]);
  return median(s);
}

async function decode({ file }) {
  const raw = await FlashRaw.open(file);
  try {
    const m = raw.metadata;
    if (m.cfa?.pattern !== 'RGGB') throw new Error(`${file.name}: this camera is not supported.`);
    const f = await raw.decode({ output: 'raw-u16' });
    const c = f.frameInfo?.crop ?? f.crop;
    // the red pixels must be on even rows and columns
    const left = (c?.x ?? c?.left ?? 84) & ~1, top = (c?.y ?? c?.top ?? 50) & ~1;
    const col = m.colorMatrices.color.find((x) => x.illuminant === 21) ?? m.colorMatrices.color[0];
    return {
      name: file.name, W: f.width, H: f.height, left, top, w: m.width & ~1, h: m.height & ~1,
      black: Math.round(blackLevel(f.data, f.width, f.height, left, m.blackLevel.mean)), white: m.whiteLevel[0] - 1,       // where the R6 stops: most full pixels are 1 below
      wb: m.whiteBalance, matrix: col?.values, model: m.camera.name, make: m.camera.make, time: m.captureTime,
      orientation: m.orientation, lens: m.lens?.model, exposure: m.exposure,
      blob: new Blob([f.data]),       // on loan to all the workers, not copied to each
    };
  } finally { raw.close(); }
}

// The first photo alone, developed as usual: the other side of the comparison
async function single({ file }) {
  const raw = await FlashRaw.open(file);
  try {
    const f = await raw.decode({ output: 'linear-rgb16', demosaic: 'rcd' });
    return [{ data: f.data, w: f.width, h: f.height }, [f.data.buffer]];
  } finally { raw.close(); }
}

// ------------------------------------------------------------------- merge

function rowReader(frames) {
  const io = new FileReaderSync(), KEEP = 96, cache = frames.map(() => ({ y: 0, n: 0, a: null }));
  return (n, y, rows, ptr) => {
    const { W, H, blob } = frames[n], c = cache[n], out = new Uint16Array(E.memory.buffer, ptr, rows * W);
    for (let i = 0; i < rows; i++) {
      let r = y + i;
      while (r < 0) r += 2;             // the edges repeat, with the same colours
      while (r >= H) r -= 2;
      if (r < c.y || r >= c.y + c.n) {
        c.y = r;
        c.n = Math.min(Math.max(KEEP, rows), H - r);
        c.a = new Uint16Array(io.readAsArrayBuffer(blob.slice(c.y * W * 2, (c.y + c.n) * W * 2)));
      }
      out.set(c.a.subarray((r - c.y) * W, (r - c.y + 1) * W), i * W);
    }
    return 0;
  };
}

async function merge({ id, module, frames, motion, first, step }) {
  await engine(module);
  hooks = { read: rowReader(frames), progress: (p) => postMessage({ id, progress: p / 1000 }) };
  E.e_start(frames.length, motion ? 1 : 0);
  frames.forEach((f, n) => E.e_frame(n, f.W, f.H, f.left, f.top, f.w, f.h, f.black, f.white,
    Math.round(f.wb[0] * 1024), Math.round(f.wb[2] * 1024), f.exposure.iso ?? 100, Math.round((f.exposure.exposureTime ?? 0.01) * 1e6)));
  let rc = E.e_align();
  if (rc === 2) throw new Error('Not enough memory.');
  const found = frames.map((_, n) => ({ ok: !!E.e_field(n, 0), x: E.e_field(n, 1) / 256, y: E.e_field(n, 2) / 256 }));
  if (rc) return { rc, found };
  const wide = frames[0].w * 2 * 3;
  hooks.emit = (y, rows, ptr) => {
    const a = new Uint16Array(E.memory.buffer, ptr, rows * wide).slice();
    postMessage({ id, y, rows: a }, [a.buffer]);
    return 0;
  };
  rc = E.e_merge(first, step);
  hooks = {};
  return { rc, found };
}

// ------------------------------------------------------------------ finish

async function finish({ module, src, w, h, x0, y0, fw, fh, ow, oh, first, weights, taps, gauss, steps, ca, up }) {
  await engine(module);
  if (up) src = upscale2(src, up.w, up.h, up.dx, up.dy, w, h);
  const put = (T, a) => { const p = room(a.byteLength); new T(E.memory.buffer, p, a.length).set(a); return p; };
  const S = put(Uint16Array, src), F = put(Int32Array, first), K = put(Float32Array, weights), G = put(Float32Array, gauss), C = put(Float32Array, ca), O = room(ow * oh * 6);
  if (E.e_finish(S, w, h, x0, y0, fw, fh, O, ow, oh, F, K, taps, G, steps, C)) throw new Error('Tile size.');
  const out = new Uint16Array(E.memory.buffer, O, ow * oh * 3).slice();
  return [{ out }, [out.buffer]];
}

const jobs = { decode, single, merge, finish, colour: (m) => ({ point: colourShift(m.tile, m.N) }) };

onmessage = async ({ data }) => {
  try {
    const r = await jobs[data.job](data), [msg, give] = Array.isArray(r) ? r : [r, []];
    postMessage({ id: data.id, done: true, ...msg }, give);
  } catch (e) {
    postMessage({ id: data.id, done: true, error: e?.name === 'NotReadableError' ? 'A photo could not be read. Try again.' : e?.message || String(e) });
  }
};
