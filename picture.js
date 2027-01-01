// picture.js: the maths with no page in it (app.js, worker.js)

// ------------------------------------------------------- size and sharpness

// Lanczos weights from `from` pixels to `to` pixels for the outputs a .. a + n, whose source is the
// piece s0 .. s0 + len. At the edges of the picture the weights fold onto the last pixel.
export function lanczos(from, to, a, n, s0, len, taps) {
  const ratio = from / to, sc = Math.max(1, ratio), R = 3 * sc, first = new Int32Array(n), w = new Float32Array(n * taps);
  const L = (x) => (x === 0 ? 1 : Math.abs(x) >= 3 ? 0 : (3 * Math.sin(Math.PI * x) * Math.sin(Math.PI * x / 3)) / (Math.PI * x) ** 2);
  for (let i = 0; i < n; i++) {
    const c = (a + i + 0.5) * ratio - 0.5, lo = Math.ceil(c - R), f = Math.min(Math.max(lo - s0, 0), len - taps);
    first[i] = f;
    let sum = 0;
    for (let k = 0; k < taps; k++) {
      const v = L((lo + k - c) / sc), at = Math.min(Math.max(Math.min(Math.max(lo + k - s0, 0), len - 1) - f, 0), taps - 1);
      w[i * taps + at] += v;
      sum += v;
    }
    for (let k = 0; k < taps; k++) w[i * taps + k] /= sum;
  }
  return { first, w };
}
export const lanczosTaps = (ratio) => Math.ceil(6 * Math.max(1, ratio)) + 1;

export function gaussKernel(sigma) {
  const k = new Float32Array(7);
  let s = 0;
  for (let i = 0; i < 7; i++) { k[i] = Math.exp(-(i * i) / (2 * sigma * sigma)); s += i ? 2 * k[i] : k[i]; }
  return k.map((v) => v / s);
}

// A piece of a normal picture, twice as large, on the grid of the merged one (its pixel j is at
// j / 2). src: sw x sh, its first pixel is dx, dy before the piece's; cubic
export function upscale2(src, sw, sh, dx, dy, w, h) {
  const out = new Uint16Array(w * h * 3), H = [-0.0625, 0.5625, 0.5625, -0.0625], C = (v, n) => (v < 0 ? 0 : v >= n ? n - 1 : v);
  const t = new Float32Array(w * sh * 3);
  for (let y = 0; y < sh; y++) for (let x = 0; x < w; x++) {
    const p = x + dx, i = p >> 1, o = (y * w + x) * 3;
    for (let c = 0; c < 3; c++) {
      if (!(p & 1)) t[o + c] = src[(y * sw + C(i, sw)) * 3 + c];
      else { let s = 0; for (let k = 0; k < 4; k++) s += H[k] * src[(y * sw + C(i + k - 1, sw)) * 3 + c]; t[o + c] = s; }
    }
  }
  for (let y = 0; y < h; y++) {
    const p = y + dy, i = p >> 1, odd = p & 1, r = [-1, 0, 1, 2].map((k) => C(i + k, sh) * w * 3), o = y * w * 3;
    for (let x = 0; x < w * 3; x++) {
      const v = odd ? H[0] * t[r[0] + x] + H[1] * t[r[1] + x] + H[2] * t[r[2] + x] + H[3] * t[r[3] + x] : t[r[1] + x];
      out[o + x] = v < 0 ? 0 : v > 65535 ? 65535 : v + 0.5;
    }
  }
  return out;
}

// --------------------------------------------- red and blue against green

function fft(re, im, n, stride, at, inv) {
  for (let i = 1, j = 0; i < n; i++) {
    let b = n >> 1;
    for (; j & b; b >>= 1) j ^= b;
    j ^= b;
    if (i < j) { const p = at + i * stride, q = at + j * stride; let t = re[p]; re[p] = re[q]; re[q] = t; t = im[p]; im[p] = im[q]; im[q] = t; }
  }
  for (let len = 2; len <= n; len <<= 1) {
    const h = len >> 1, a = ((inv ? 2 : -2) * Math.PI) / len;
    for (let k = 0; k < h; k++) {
      const c = Math.cos(a * k), s = Math.sin(a * k);
      for (let i = k; i < n; i += len) {
        const p = at + i * stride, q = p + h * stride, x = re[q] * c - im[q] * s, y = re[q] * s + im[q] * c;
        re[q] = re[p] - x; im[q] = im[p] - y; re[p] += x; im[p] += y;
      }
    }
  }
}
function fft2(re, im, n, inv) {
  for (let i = 0; i < n; i++) fft(re, im, n, 1, i * n, inv);
  for (let i = 0; i < n; i++) fft(re, im, n, n, i, inv);
}

function spectrum(a, N) {
  const re = new Float64Array(N * N), im = new Float64Array(N * N);
  let m = 0;
  for (const v of a) m += v / a.length;
  for (let y = 0; y < N; y++) for (let x = 0; x < N; x++) {
    const w = (0.5 - 0.5 * Math.cos((2 * Math.PI * y) / (N - 1))) * (0.5 - 0.5 * Math.cos((2 * Math.PI * x) / (N - 1)));
    re[y * N + x] = (a[y * N + x] / m - 1) * w;
  }
  fft2(re, im, N, false);
  return { re, im };
}

// where b is against a (y, x): the peak of the phase correlation, then the slope of the phase
function shiftOf(A, B, N) {
  const n = N * N, Rr = new Float64Array(n), Ri = new Float64Array(n), mag = new Float64Array(n);
  let top = 0;
  for (let i = 0; i < n; i++) {
    Rr[i] = B.re[i] * A.re[i] + B.im[i] * A.im[i];
    Ri[i] = B.im[i] * A.re[i] - B.re[i] * A.im[i];
    mag[i] = Math.hypot(Rr[i], Ri[i]);
    if (mag[i] > top) top = mag[i];
  }
  const cr = Rr.map((v, i) => v / (mag[i] + 1e-3 * top)), ci = Ri.map((v, i) => v / (mag[i] + 1e-3 * top));
  fft2(cr, ci, N, true);
  let best = 0;
  for (let i = 1; i < n; i++) if (cr[i] > cr[best]) best = i;
  let py = Math.floor(best / N), px = best % N;
  if (py > N / 2) py -= N;
  if (px > N / 2) px -= N;
  const f = (i) => (i < N / 2 ? i : i - N) / N;
  for (let it = 0; it < 4; it++) {
    let yy = 0, xy = 0, xx = 0, vy = 0, vx = 0;
    for (let y = 0; y < N; y++) for (let x = 0; x < N; x++) {
      const fy = f(y), fx = f(x), i = y * N + x;
      if (fy * fy + fx * fx >= 0.0625) continue;
      const a = 2 * Math.PI * (fy * py + fx * px), c = Math.cos(a), s = Math.sin(a), ph = Math.atan2(Ri[i] * c + Rr[i] * s, Rr[i] * c - Ri[i] * s);
      if (Math.abs(ph) >= 1.5) continue;
      const w = mag[i];
      yy += w * fy * fy; xy += w * fy * fx; xx += w * fx * fx; vy -= w * fy * ph; vx -= w * fx * ph;
    }
    const det = yy * xx - xy * xy;
    if (!(det > 0)) return null;
    py += (vy * xx - vx * xy) / det / (2 * Math.PI);
    px += (vx * yy - vy * xy) / det / (2 * Math.PI);
  }
  return [py, px];
}

// t: { a: N x N x 3 samples of the merged picture, ry, rx: centre from the centre, RAW pixels }.
// -> { r, red, blue }: how far outwards the two are from green there, RAW pixels; null = no detail
export function colourShift(t, N) {
  const ch = [0, 1, 2].map((c) => { const a = new Float64Array(N * N); for (let i = 0; i < a.length; i++) a[i] = t.a[i * 3 + c]; return a; });
  const mean = ch[1].reduce((s, v) => s + v, 0) / ch[1].length, sd = Math.sqrt(ch[1].reduce((s, v) => s + (v - mean) ** 2, 0) / ch[1].length), r = Math.hypot(t.ry, t.rx);
  if (!(sd >= 0.12 * mean) || r < 200) return null;
  const G = spectrum(ch[1], N), out = [0, 2].map((c) => { const d = shiftOf(G, spectrum(ch[c], N), N); return d && Math.hypot(d[0], d[1]) < 6 ? (d[0] * t.ry + d[1] * t.rx) / r / 2 : null; });
  return { r, red: out[0], blue: out[1] };
}

// -> red c1, c3, blue c1, c3 for the engine; zeros where there is not enough to measure.
// corner: its distance from the centre, RAW pixels. With detail only around the centre the cubic
// term would be a guess, pixels off at the edges: then the straight line only
export function colourFit(points, corner) {
  const out = new Float32Array(4);
  ['red', 'blue'].forEach((name, k) => {
    const p = points.filter((t) => t[name] !== null).map((t) => [t.r, t[name]]);
    const fit = (g, straight) => {
      let aa = 0, ab = 0, bb = 0, av = 0, bv = 0;
      for (const [r, v] of g) { const b = r ** 3 / 1e6; aa += r * r; ab += r * b; bb += b * b; av += r * v; bv += b * v; }
      const det = aa * bb - ab * ab;
      return straight ? [av / aa, 0] : [(av * bb - bv * ab) / det, (bv * aa - av * ab) / det];
    };
    let c = null, g = p;
    for (let it = 0; it < 5 && g.length >= 8; it++) {
      c = fit(g, Math.max(...g.map(([r]) => r)) < 0.65 * corner);
      g = p.filter(([r, v]) => Math.abs(v - c[0] * r - (c[1] * r ** 3) / 1e6) < 0.15);
    }
    const edge = c && Math.abs(c[0] * corner + (c[1] * corner ** 3) / 1e6);
    if (c && g.length >= 8 && g.length >= p.length / 2 && edge < 3) out.set(c, k * 2);
  });
  return out;
}

// ------------------------------------------------------------------ colour

const invert = (m) => {
  const [a, b, c, d, e, f, g, h, i] = m, A = e * i - f * h, B = f * g - d * i, C = d * h - e * g, D = a * A + b * B + c * C;
  return [A, c * h - b * i, b * f - c * e, B, a * i - c * g, c * d - a * f, C, b * g - a * h, a * e - b * d].map((v) => v / D);
};

// camera RGB (not white balanced) -> linear sRGB, as dcraw and LibRaw do it
export function cameraToSrgb(xyzToCam, wb) {
  const S = [0.4124564, 0.3575761, 0.1804375, 0.2126729, 0.7151522, 0.072175, 0.0193339, 0.119192, 0.9503041], c = new Array(9).fill(0);
  for (let i = 0; i < 3; i++) for (let j = 0; j < 3; j++) for (let k = 0; k < 3; k++) c[i * 3 + j] += xyzToCam[i * 3 + k] * S[k * 3 + j];
  for (let i = 0; i < 3; i++) { const s = c[i * 3] + c[i * 3 + 1] + c[i * 3 + 2]; for (let j = 0; j < 3; j++) c[i * 3 + j] /= s; }
  return invert(c).map((v) => v);
}

// The 3 x 4 numbers that bring the colours of one picture onto another's, from samples of both
// (least squares; the last column is an offset)
export function fitColour(a, b) {
  const A = Array.from({ length: 4 }, () => new Float64Array(7)), n = a.length / 3;
  for (let i = 0; i < n; i++) {
    const v = [a[i * 3], a[i * 3 + 1], a[i * 3 + 2], 1], u = [b[i * 3], b[i * 3 + 1], b[i * 3 + 2]];
    for (let r = 0; r < 4; r++) { for (let c = 0; c < 4; c++) A[r][c] += v[r] * v[c]; for (let c = 0; c < 3; c++) A[r][4 + c] += v[r] * u[c]; }
  }
  for (let r = 0; r < 4; r++) {
    let p = r;
    for (let i = r + 1; i < 4; i++) if (Math.abs(A[i][r]) > Math.abs(A[p][r])) p = i;
    [A[r], A[p]] = [A[p], A[r]];
    for (let i = 0; i < 4; i++) if (i !== r) { const k = A[i][r] / A[r][r]; for (let c = r; c < 7; c++) A[i][c] -= k * A[r][c]; }
  }
  return [0, 1, 2].flatMap((c) => [0, 1, 2, 3].map((r) => A[r][4 + c] / A[r][r]));
}

// 8-bit sRGB from linear light, indexed by sqrt(light) x 4095
export const LUT8 = Uint8ClampedArray.from({ length: 4096 }, (_, i) => { const x = (i / 4095) ** 2; return 255 * (x <= 0.0031308 ? 12.92 * x : 1.055 * x ** (1 / 2.4) - 0.055); });
export const srgb16 = (x) => 65535 * (x <= 0.0031308 ? 12.92 * x : 1.055 * x ** (1 / 2.4) - 0.055);

// ------------------------------------------------------------------- files

const TYPES = { U: 7, B: 1, A: 2, S: 3, L: 4, R: 5, SR: 10 }, SIZE = { 7: 1, 1: 1, 2: 1, 3: 2, 4: 4, 5: 8, 10: 8 };

// A TIFF header (little endian) with the picture after it in one strip. tags, exif: [tag, type, values]
// (pixelBytes 0: no picture, for the Exif part of a JPEG)
export function tiffHeader(tags, exif, pixelBytes) {
  const size = (T) => 2 + T.length * 12 + 4, val = (t, v) => (t === 'A' ? v.length + 1 : SIZE[TYPES[t]] * v.length);
  const main = [...tags, [0x8769, 'L', [0]], ...(pixelBytes ? [[0x0111, 'L', [0]], [0x0117, 'L', [pixelBytes]]] : [])].sort((a, b) => a[0] - b[0]), sub = [...exif].sort((a, b) => a[0] - b[0]);
  let at = 8 + size(main) + size(sub);
  const big = (T) => T.map(([, t, v]) => { const n = val(t, v); if (n <= 4) return 0; const p = at; at += (n + 1) & ~1; return p; });
  const pm = big(main), ps = big(sub);
  const start = (at + 15) & ~15, buf = new ArrayBuffer(start), d = new DataView(buf);
  const write = (o, t, v) => {
    if (t === 'A') { for (let i = 0; i < v.length; i++) d.setUint8(o + i, v.charCodeAt(i) & 127); return; }
    v.forEach((x, i) => {
      if (t === 'B' || t === 'U') d.setUint8(o + i, x);
      else if (t === 'S') d.setUint16(o + i * 2, x, true);
      else if (t === 'L') d.setUint32(o + i * 4, x, true);
      else {
        const den = Math.abs(x) >= 1000 ? 1000 : 1000000, n = Math.round(x * den);
        if (t === 'SR') d.setInt32(o + i * 8, n, true); else d.setUint32(o + i * 8, n, true);
        d.setUint32(o + i * 8 + 4, den, true);
      }
    });
  };
  const ifd = (o, T, P) => {
    d.setUint16(o, T.length, true);
    T.forEach(([tag, t, v], i) => {
      const e = o + 2 + i * 12;
      if (tag === 0x8769) v = [8 + size(main)];
      if (tag === 0x0111) v = [start];
      d.setUint16(e, tag, true); d.setUint16(e + 2, TYPES[t], true); d.setUint32(e + 4, t === 'A' ? v.length + 1 : v.length, true);
      if (P[i]) { d.setUint32(e + 8, P[i], true); write(P[i], t, v); } else write(e + 8, t, v);
    });
  };
  d.setUint16(0, 0x4949); d.setUint16(2, 42, true); d.setUint32(4, 8, true);
  ifd(8, main, pm);
  ifd(8 + size(main), sub, ps);
  return buf;
}

// A small sRGB profile (ICC version 4), so that any program knows the colours of the TIFF
export function srgbProfile() {
  const text = (t) => { const b = new Uint8Array(28 + t.length * 2), d = new DataView(b.buffer); b.set([109, 108, 117, 99]); d.setUint32(8, 1); d.setUint32(12, 12); b.set([101, 110, 85, 83], 16); d.setUint32(20, t.length * 2); d.setUint32(24, 28); for (let i = 0; i < t.length; i++) d.setUint16(28 + i * 2, t.charCodeAt(i)); return b; };
  const fixed = (sig, v, skip) => { const b = new Uint8Array(8 + skip + v.length * 4), d = new DataView(b.buffer); for (let i = 0; i < 4; i++) b[i] = sig.charCodeAt(i); v.forEach((x, i) => d.setInt32(8 + skip + i * 4, Math.round(x * 65536))); return b; };
  const curve = fixed('para', [2.4, 1 / 1.055, 0.055 / 1.055, 1 / 12.92, 0.04045], 4), xyz = (...v) => fixed('XYZ ', v, 0);
  curve[9] = 3;
  const T = [['desc', text('sRGB')], ['cprt', text('No copyright')], ['wtpt', xyz(0.9642, 1, 0.8249)], ['rXYZ', xyz(0.43607, 0.22249, 0.01392)], ['gXYZ', xyz(0.38515, 0.71687, 0.09708)], ['bXYZ', xyz(0.14307, 0.06061, 0.7141)], ['rTRC', curve], ['gTRC', curve], ['bTRC', curve]];
  const size = (b) => (b.length + 3) & ~3, all = 132 + T.length * 12 + T.reduce((s, [, b]) => s + size(b), 0), out = new Uint8Array(all), d = new DataView(out.buffer);
  const put = (at, s) => { for (let i = 0; i < 4; i++) out[at + i] = s.charCodeAt(i); };
  d.setUint32(0, all); d.setUint32(8, 0x04200000); put(12, 'mntr'); put(16, 'RGB '); put(20, 'XYZ '); d.setUint16(24, 2027); d.setUint16(26, 1); d.setUint16(28, 1); put(36, 'acsp');
  [0.9642, 1, 0.8249].forEach((x, i) => d.setInt32(68 + i * 4, Math.round(x * 65536)));
  d.setUint32(128, T.length);
  let at = 132 + T.length * 12;
  T.forEach(([sig, b], i) => { put(132 + i * 12, sig); d.setUint32(136 + i * 12, at); d.setUint32(140 + i * 12, b.length); out.set(b, at); at += size(b); });
  return [...out];
}

// What the file says of the photo: no place, no names, no serial numbers
export function exifTags(f) {
  const e = f.exposure, T = [[0x9000, 'U', [48, 50, 51, 50]]];
  const time = f.time?.slice(0, 19).replace(/-/g, ':').replace('T', ' ');
  if (e.exposureTime) T.push([0x829a, 'R', [e.exposureTime]]);
  if (e.fNumber) T.push([0x829d, 'R', [e.fNumber]]);
  if (e.iso) T.push([0x8827, 'S', [Math.min(e.iso, 65535)]]);
  if (time) T.push([0x9003, 'A', time]);
  if (e.focalLength) T.push([0x920a, 'R', [e.focalLength]]);
  if (f.lens) T.push([0xa434, 'A', f.lens]);
  return T;
}

export function pictureTags(f, w, h) {
  return [[0x00fe, 'L', [0]], [0x0100, 'L', [w]], [0x0101, 'L', [h]], [0x0102, 'S', [16, 16, 16]], [0x0103, 'S', [1]], [0x010f, 'A', f.make ?? 'Canon'], [0x0110, 'A', f.model],
    [0x0112, 'S', [f.orientation ?? 1]], [0x0115, 'S', [3]], [0x0116, 'L', [h]], [0x011c, 'S', [1]], [0x0131, 'A', 'Magic Lantern pixel shift']];
}

export function dngTags(f) {
  return [[0xc612, 'B', [1, 4, 0, 0]], [0xc613, 'B', [1, 1, 0, 0]], [0xc614, 'A', f.model], [0xc61a, 'S', [0, 0, 0]], [0xc61d, 'S', [65535, 65535, 65535]],
    [0xc621, 'SR', f.matrix], [0xc628, 'R', [1 / f.wb[0], 1, 1 / f.wb[2]]], [0xc65a, 'S', [21]]];
}
