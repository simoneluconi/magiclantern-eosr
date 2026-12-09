RAW video (CRM)
===============

Canon RAW (.CRM, lossy CRX) movies on the EOS R6 1.9.0, by Canon's encoder.

- ML boots from one card, the take goes to the other.
- Movie mode, 23.98p, 25p, 50p or 59.94p. REC starts and stops.
- Frame size: centred window. A new size needs a restart.
- Sound: Canon's mic or jack, 48 kHz stereo.
- Takes go to DCIM/100CANON as MVI_nnnn.CRM, next to Canon's movies,
  and show up in Canon's playback (they don't play in the camera).
  The .TXT log of each take is in the card root.
- RAW + open gate and RAW + 24.00p are not supported yet.

Based on the R6 RAW recorder by Lucian Paraian (GPL): capture,
encoder and CRM writer are his work. His LibRaw decoder is not included.

:Author: Lucian Paraian, simoneluconi
:License: GPL
:Summary: Canon RAW (.CRM) video on the R6
