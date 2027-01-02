# Gyro data for Gyroflow

Back to the [main README](../../README.md).

The R6 has a gyroscope and an accelerometer inside, for its image stabilizer. With the
**gyrolog** module, Magic Lantern saves them next to every clip, together with the lens focal
length, so [Gyroflow](https://gyroflow.xyz) can stabilize the clip in post: handheld shots, zooms
during the take and open gate included.

*Module, experimental.*

## On the camera

1. In the **Modules** tab, load **gyrolog** and restart the camera.
2. **Movie > Gyro data (Gyroflow)**: ON.
3. Turn the stabilizers off: the lens IS switch, the body IS (**IS mode**, shown with lenses
   without IS) and **Movie digital IS**. Gyroflow does the stabilization.
4. Record as usual. Each clip gets a log with the same name in the same folder:
   `DCIM/100CANON/6L0A1234.MP4` → `6L0A1234.jsonl`.

- 1000 samples per second, about 9 MB per minute.
- 4K UHD, 4K DCI, FHD and open gate (3:2 and 4:3), every frame rate.
- The menu entry shows the seconds logged while you record.

## In Gyroflow

Gyroflow 1.7 or later.

1. Open the clip.
2. **Motion data → Open file**, and choose the clip's `.jsonl`. Gyroflow recognizes the R6 from
   the MP4 and doesn't pick the log up by itself.
3. **Synchronization: Auto sync.** The log starts a few tens of milliseconds away from the first
   frame (30 to 80 ms in the tests); Auto sync finds it from the picture.
4. **Lens**: the log gives the focal length and the sensor size, so Gyroflow works without a
   profile. For the best result choose a lens profile for the R6 and your lens (search "R6").
5. Set the smoothing you like and export.

The axes are set in the log already (IMU orientation `YxZ`), and so is the rolling shutter time:

| Mode | Rolling shutter |
|---|---|
| 4K UHD up to 29.97p | 30.4 ms |
| 4K UHD and 4K DCI at 50p and 59.94p | 15.6 ms |
| Open gate 3:2 and 4:3 | 21.2 ms |
| FHD up to 59.94p | 10.9 ms |
| FHD high frame rate (100p, 119.88p) | 6.9 ms |
| Movie cropping, 4K and FHD up to 29.97p | 20.2 ms |
| Movie cropping, 4K and FHD at 50p and 59.94p | 10.4 ms |

**High frame rate:** the clip plays four times slower, and Gyroflow sees 25 or 29.97 fps. Set the
real frame rate, **100** or **119.88**, in Gyroflow's *Video information*, before the sync.

Older logs: v0.5.17 and before say 15 ms for every 4K UHD clip (for 23.98p, 25p and 29.97p set
30.4 ms by hand). Up to v0.6.1, logs of high frame rate clips have the wrong frame times.

### Zoom

The focal length is read from the lens during the take, about four times per second, and
written for every frame: Gyroflow follows the zoom. It needs a lens that reports its focal
length (RF and EF lenses); with a manual lens, set the focal length in Gyroflow.

## Good to know

- With a stabilizer on, the log is still written, but Gyroflow's result is not as good.
- The log is named after the clip in Canon's current folder. If it can't find the clip (for
  example the clip went to the other card) it keeps the name `GYROnnnn.jsonl`.
- Tested: 4K UHD 25p handheld, a zoom from 24 to 70 mm during the take, open gate 3:2, with a
  Sigma 24-70 mm f/2.8 (EF, on the adapter). With Auto sync the shake left in a test clip was
  half the original.
- Log of each take: turn on **Debug > Debug logs**, then see `ML/LOGS/DEBUG.LOG`.

## How the module works

For developers; addresses are for R6 firmware 1.9.0.

**Where the data comes from.** The gyroscope (pitch, yaw, roll), the accelerometer (X, Y, Z) and
the Hall sensors of the sensor-shift IS are read by Canon's IS controller. Canon left a debug
logger in the firmware (`ImageStabilize::ISEventProc.c`, event procedure
`GyroLogStart [mode] [Dump num] [FreqDiv]`, start routine `E04BBD38`): the ARM side gives the IS
controller N-sample buffers through a shared memory block, and the controller fills them and
raises a done flag. Canon's routine then writes `B:/GyroRec_N.csv` and asserts if that file
fails or the controller is late; gyrolog never calls it and drives the same words itself.

| Shared memory 0xD9005000 + | What |
|---|---|
| 0x200 / 0x204 / 0x208 | gyro pitch / yaw / roll buffers (int32 × N) |
| 0x20C / 0x210 / 0x214 | accelerometer X / Y / Z (16-bit unsigned, centre 32768, in int32 × N) |
| 0x218 / 0x21C / 0x220 | Hall sensors A1 / A2 / B, the sensor position (int32 × N) |
| 0x2A0 / 0x2A4 | SH1 / SH2 (uint16 × N; always 0 in the tests) |
| 0x238 | mode (u16): 1 gyro, 2 accelerometer, 4 Hall, 5 all; writing it starts a capture |
| 0x23A | done (u16); the controller leaves it at 1, so it is cleared before each start |
| 0x23C | N, samples per capture |
| 0x2A8 | FreqDiv: 8000 / FreqDiv samples per second |

**While recording.** Two buffer sets of 2048 samples at 1 kHz (FreqDiv 8). When the controller
marks one set done, the module arms the other one at once (a gap of about 10 ms every 2 s)
and converts the finished set. A capture is never cut short: the controller could go on
writing into freed memory. The buffers come from Canon's DMA allocator, like Canon's own logger.

**Calibration** (camera tests, lens IS off). Raw units per degree per second: pitch 18351 and
roll 72300, against the accelerometer's angle; yaw 18013, from a full 360° turn checked with
LiveView frames. Offsets at rest: pitch about +930, yaw about −130, roll about +30000. The
accelerometer gives about 16400 units per g. In the camera frame (x right, y up, z back):
pitch is +x (lens up), yaw is −y, roll is +z. Noise at rest is about 0.02 °/s.

**The file.** [Gyroflow Protobuf](https://docs.gyroflow.xyz/app/technical-details/gyroflow-protobuf)
in JSON lines: the first line has the header (camera, pixel pitch 6.56 µm, sensor 5472x3648,
frame size and rate, IMU orientation) and frame 1; then one line per video frame with its
sensor area, its focal length and its IMU samples (deg/s, m/s²). Times are microseconds from
the REC start; each sample is timed from the moment its capture was armed. The sensor area is
the centre 5130x2886 for 4K UHD, 5472x3078 for FHD, 5472x2886 for 4K DCI, the whole 5472x3648
for open gate 3:2 and 4864x3648 for 4:3, the centre 3408x1917 with movie cropping (the
opengate and dci4k modules tell the size they record). With high frame rate the frame times are
the sensor's (100 or 119.88 fps), and `fileFrameRate` is the clip's. Areas and rolling shutter
times were measured on the camera.

**Names.** ML's `get_dcim_dir()` builds the folder name from a property that reads `EOSR6`
on the R6, while Canon's folders are `100CANON`: the module looks for Canon's folder on the card
and never creates one. At the REC start Canon's file number is already the new clip's, so the
log is created with the clip's name; after the stop the module checks the MP4 is there.

**Not done yet.** The exact time of the first recorded frame, which would make Auto sync
unnecessary; the Hall sensors, which would let Gyroflow correct clips shot with the body IS on.
