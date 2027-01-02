HW Waveform
===========

A waveform that the camera's own chip counts, over the live picture for
movies: every picture. EOS R6 1.9.0.

- Movie mode, menu Overlay, below Waveform: HW Waveform ON, close the
  menu. It is remembered. About 5 s after a start the camera is checked
  once, then the waveform comes at once.
- SET: size, side, color of the trace, opacity, lines (white with a
  number each 20 percent, black ones between, a frame).
- 23.98p to 59.94p in Full HD and 4K, on the screen and in the
  viewfinder. Only Full HD was seen on an EOS R6 so far.
- Not with HDMI, 100p and faster, HDR movie, open gate, 4K DCI or a
  magnified picture. The row says why.
- RAW video needs the memory: the waveform goes while that is on, and
  comes back by itself.
- It needs 3 patches and about 200 KB, only while it is ON.

Log: Debug > Debug logs, ML/LOGS/DEBUG.LOG

Load
----

The chip counts, the processor only hands the finished diagram to the
display. It draws the lines and numbers once, above the diagram in Magic
Lantern's own layer, and again when they change or something has erased
them: it looks for that up to ten times a second. Not measured yet.

:Author: kestrelshader42
:License: GPL
:Summary: Waveform of the camera's own chip, for movies
