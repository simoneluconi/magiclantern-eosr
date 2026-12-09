RAW video (CRM)
===============

Canon RAW (.CRM, lossy CRX) movies on the EOS R6 1.9.0, by Canon's encoder.

- ML boots from one card, the take goes to the other (a fast one).
- Movie mode, 23.98p, 25p, 50p or 59.94p. REC starts and stops.
  59.94p: set Movie Servo AF to Disable.
- 23.98p / 25p run on; 50p / 59.94p about 30 s on a V60 card.
- Frame size: centred window. A new size needs a restart.
- Sound: Canon's mic or jack, 48 kHz stereo.
- Takes go to DCIM/100CANON as MVI_nnnn.CRM, with exposure, lens
  and time in the file. They are listed in Canon's playback but
  don't play there. Each take's .TXT log is in the card root.
- With open gate or 24.00p on, REC records Canon's movie.

Based on the R6 RAW recorder by Lucian Paraian (GPL): capture,
encoder and CRM writer are his work.

:Author: Lucian Paraian, simoneluconi
:License: GPL
:Summary: Canon RAW (.CRM) video on the R6
