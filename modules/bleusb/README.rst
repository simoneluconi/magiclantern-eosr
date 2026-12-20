Bluetooth with USB
==================

Keeps the camera's Bluetooth on while the USB cable is connected to a computer: the phone stays
linked for GPS, the remote shutter and Canon Camera Connect, also when shooting tethered.

- Turn the entry ON (Debug menu).
- USB already plugged at power-on: Canon switches Bluetooth off before ML starts; turn Airplane
  mode on and off once.
- Canon's menu still greys "GPS device: Smartphone" while USB is connected: set it with the cable
  out once, it is kept.
- OFF goes back to Canon's behaviour at the next Bluetooth start.
- Canon may switch Bluetooth off with USB for reasons of its own (e.g. a firmware update over USB):
  if something misbehaves with USB connected, turn this off.

Log: ML/LOGS/BLEUSB.LOG

:Author: simoneluconi
:License: GPL
:Summary: Bluetooth stays on with USB connected
