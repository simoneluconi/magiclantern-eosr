# Pixel shift merge (web page)

Merges the series of the `pixshift` module (R6) in the browser. Nothing is uploaded and there is
nothing to install.

- `site/`: the page. Any static web server can host it, without special headers.
  `app.js` page and work sharing, `worker.js` heavy steps, `picture.js` maths and file formats.
- `engine/`: the C part, built into `site/engine.wasm` by `engine/build.sh`.

To try it here: `python3 -m http.server -d site`, then open http://localhost:8000.

## How it works

1. The CR3 files are decoded to RAW samples. The photos are aligned on what they show, so the
   order, a small drift and the exact size of the sensor's moves don't matter.
2. Every sample goes where it fell on the scene, in a picture twice as wide and high. There is no
   demosaicing. What moved between the photos is taken from the first one only.
3. Red and blue are brought over green (lateral colour of the lens, measured on the picture).
4. The blur of the pixel and of the lens is undone (Richardson-Lucy), then the picture is reduced
   to 40 MP, or 20 MP for 4 photos: the detail that is really there.

## Made with

- `engine/ps_core`: merge core of [z7ii-extensions](https://github.com/JKWTCN/z7ii-extensions),
  commit 7465934, MIT, unchanged.
- `site/flashraw`: [FlashRaw](https://github.com/ybouane/flashraw) 0.7.3 from npm, MIT or
  Apache-2.0, unchanged, only the files the page needs.
