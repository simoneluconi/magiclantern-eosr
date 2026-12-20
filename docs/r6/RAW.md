# RAW video on the EOS R6 (1.9.0): research notes

Back to [README](../../README.md).

RAW video is in this port as the **crmraw** module: Canon RAW (.CRM) movies made by Canon's own CRX encoder, fed
by the module (§0). The rest of this page is what was found before that, in December 2026, so that anyone picking
up other RAW work does not start from zero. It is written for Magic Lantern developers.

**In short:**

- **Canon RAW movies work**: the module takes the LiveView raw frames, has Canon's CRX hardware encoder compress
  them and writes a CRM file that Canon's tools read. 4352x2448 at 23.98p/25p runs continuously at ~65 MB/s
  (a 10:21 take at 25p, 15540 frames, 31.6 GB on a V60 card in slot 2, without a stop [cam]). Up to 5.5K:
  5496x2904 (the whole 4K readout) and, with open gate, 5496x3656 at 23.98p/25p, ~150 MB/s on a fast card [cam].
  50p needs ~135 MB/s and 59.94p ~160 MB/s: a V60 card (~68 MB/s) fills the ~2 GB buffer in about 30 s at 50p; a
  card that sustains those rates in the slot should run on [H, untested]. Based on Lucian Paraian's R6 RAW recorder.
- Getting Canon's LiveView raw frames to the card uncompressed **works** too. Full 5648x3000 frames were dumped at
  14, 12 and 10 bit, and an EDMAC crop copy runs in 2.3 ms per 1080p frame.
- **Continuous uncompressed 4K RAW does not fit an SD card.** The full frame needs 500–740 MB/s at 25p; a UHS-II
  slot gives at best ~200 MB/s. Crops up to ~2.8K (or short bursts) are the realistic target for MLV.
- **Canon's own RAW movie chain (CRM, as on the R5) is in the R6 ROM, but the LiveView side that feeds it is
  missing**, so it cannot be unlocked the way ALL-I was: the module does that feeding itself.

All addresses are for R6 firmware 1.9.0 (ROM0 at E0000000). Labels: **[code]** read in the disassembly,
**[data]** ROM tables, **[cam]** measured on the camera, **[H]** hypothesis. No Canon code is reproduced here.

Prior work: Bilal Fakhouri's DIGIC X raw research (branch `digic-x-is-happening` in
[bilalfakhouri/magiclantern_simplified](https://github.com/bilalfakhouri/magiclantern_simplified)) and the R8 port.

---

## 0. The crmraw module

The module (`modules/crmraw`) is a port of Lucian Paraian's R6 RAW recorder
([magiclantern-r6-raw](https://github.com/LucianParaian/magiclantern-r6-raw), GPL): the capture, the encoder
driving and the CRM writer are his work, rebuilt as a module and reworked for this port.

**Per frame** [code, cam]: the take task waits for the LiveView raw frame (a "band" of Canon's raw buffer), copies
the centred window by DMA into a component it leases from Canon, asks Canon's encoder task for one CRX job
(codec 13, 12 bit) on it, and copies the encoded pieces plus the frame's metadata record (timecode, CTMD, sound)
into a store of 19 Canon memory leases (~2 GB, DRAM banks 3–5). A writer task drains the store through a 16 MiB
staging ring in 8 MiB card writes. The 16 MiB header region at the start of the file is written last, from a CRM
template, with the frame tables.

**What it took on this port** [cam]:

- Tasks on the module's own stacks (`task_create_with_stack()` in `src/tasks.c`), as every ML task now: DryOS system
  memory is kept for Canon (see [PORTING-NOTES](PORTING-NOTES.md), task stacks).
- The take task at priority 0x14 at every rate; waits of 1 ms through Canon's microsecond timer (`msleep` is a 10 ms
  tick); the status line drawn once a second (a NotifyBox redraw costs ~10 % CPU). With Movie Servo AF and face
  detection on, 59.94p has no time left (~20 % CPU), so the module asks for Servo AF off.
- Memory reads of Canon structures are checked against ML's MMU tables (ML replaces Canon's), one MiB at a time.
- A 2 MB Canon heap reserve: this build leaves ~3.3 MB free. With open gate on, its patch pages leave ~2.23 MB, so
  the reserve is 1 MB then (60-second 5.5K takes ended with 2.21 MB free).

**The 5.5K formats** [code, cam]:

- **Encoder output buffers.** At submit, Canon's AlgsMgr sizes three output components from the whole job's bytes
  (E035E6EE → E035C67A) and looks for a pool node whose buffers are that big (E0361870); with one node the margin is
  forced to 200. Canon's stock pool (lease 0x410C, halves 0x11C2800) therefore holds at most 10.98 MP: 5120x2144
  passes by 16 bytes, 5248x2144 was refused at its first job ("Buffer NotAvailable"). The module checks both of
  Canon's size rules itself before a take, and uses store lease 0x5C (two contiguous 0x2385000 blocks on bank 4) as
  the pool: one node with 0x2385000 halves, enough for 5496x3660. The sizes Canon caches with the first pool of a
  power-on (manager +0x130) are cleared again after each frame, so a later pool of Canon's is cut by its own size.
- **5.5K 17:9 (5496x2904)**, the whole 4K readout: the encoder takes it in one tile in ~6 ms, but copy + encode +
  record copy came to ~46 ms a frame, more than a 25p period. So the full-height formats are read **in place** (the
  50p path: the encoder reads Canon's ring buffer, which is checked again after the encode), at 23.98p and 25p.
  50p does not fit (~21 ms a frame).
- **5.5K 3:2 open gate (5496x3656).** Open gate edits Canon's RAW ring from three 0x16D4DE0 slots to two 0x1E70000
  slots and the RAW engine writes 5496x3660. The module takes the ring (slot count, slot size, height) from the
  first good read of a take and keeps it; every rotation step, the missed-frame time and the after-encode check
  follow the slot count (with two slots a double step reads as none, so the time decides). Rows are used in
  multiples of 8 (3656). With open gate on, every format is read in place (copy mode caught most frames late on
  the two-slot ring) and the smaller formats are centred in the 3660 rows.
- Measured on a fast UHS-II card in slot 2 [cam]: 5496x2904 25p, 60 s, 1529 frames, 9.07 GB (~150 MB/s); 5496x3656
  25p, 60 s, 1539 frames, 9.6 GB (~156 MB/s); 23.98p takes of both; the store never held more than ~150 MB.
- The CMP1 box of the template has the "median bits" flag set but no byte for it, so LibRaw falls back to 12 and
  decodes every frame black; the frames need 14 (Premiere reads them right).
- On power off while saving, the writer stops at a record boundary and the header covers the frames on the card.

**The file** [cam]: ISO-BMFF with Canon's boxes. The moov's Canon uuid (85c0b687) holds CNCV, CCTP, CTBO, CMT1–4
(Exif and makernote TIFFs) and THMB; after the moov come an XMP uuid, a PRVW uuid (a 960x540 JPEG), a free box and
the mdat at 16 MiB − 16. The module writes the take's real metadata into the template: exposure, f-number, focal
length, lens type and name, lens focal and aperture range in CMT2/CMT3 and in every frame's CTMD record (types 4
and 5, and the makernotes in types 7–9); the time zone from Canon's setting (struct at [0x6F38]: table of 33
zones, the indexes are the makernote TimeZoneCity codes; +0x28 daylight saving, +0x30 zone) into Exif OffsetTime
and the makernote TimeInfo. QuickTime dates are UTC, as in Canon's MP4. CMT3 keeps the R5 model id (Resolve reads
it); a CNOP{CNMI} box at the end of the Canon uuid carries the R6 id for Canon's own reader.

**Canon's playback** [code, cam]: the R6 lists CRM files once the catalogue scan (ctgFileSet E06E2D2C, which has
no case for the CRM class 0x80) is hooked and each take is re-scanned (FC_ReScanFile E0776D94). Its CRM reader then
needs CTBO entries 1 and 2 (XMP, PRVW), the CNOP model id and the makernote tag 0x34 (MovieDescEx, with the file
size). Decoding asks Canon's resource manager for work memory user 0x82, which none of the R6's tables has: an
assert (RscMgrWorkMem.c 720). Borrowing MP4's user 0x33 hangs the camera. So takes are listed ("Cannot play back
movie") and play on a computer only; tag 0x34 and the borrow stay behind `CRM_PLAY_DECODE` (off).

## 1. Camera results

| Test | Result |
|---|---|
| `lv_save_raw(1)` in movie LV, 4K 25p | Tap frame **5648x3000** at IBus 4:04490000 (DRAM channel 4). Open gate 3:2: **5648x3768** [cam] |
| `WriteIBus` of the whole frame to the card in **slot 2** | 25,416,000 B (12 bit) in ~300 ms, **~84 MB/s in one call**, no error [cam] |
| Same to the card in **slot 1** | Err 70 (see §2) [cam] |
| Format | **LSB-first bitstream**, black level 2048 / 512 / 128 at 14 / 12 / 10 bit; optical black band top and left [cam] |
| 12 bit | Set LV raw state +0x10 (RAM 0x1F000) to 12 **with LV off**, then start LV: pack mode word 0x1F058 goes 4 → 3 [cam] |
| 10 bit | 0x1F000 = 10, 0x1F058 = 2, then E07C59C4(3, 0x1F050) from an ML task, no LV restart. Back to 12 after `lv_save_raw(0)` [cam] |
| EDMAC crop copy | **rd 59 → wr 4**: 1920x1080 12-bit crop from the tap into a RscMgr type-0 buffer on DRAM ch1; all rows OK; 24 copies back to back avg **2.3 ms** (~1.3 GB/s), max 5.3 ms [cam] |
| Signal level | Very low (~30 levels above black at 12 bit in a dim room): the tap is **before Canon's digital gain** [cam] |

**Warning, 14 bit:** Canon's default is 14 bit. The tap frame is then 29,652,000 B, but its buffer (WorkMem id 124,
4_04490000, 0x1AA3400 = 27,931,648 B) is smaller, so every frame writes **~1.7 MB into the next area, RecWork pool 7
(the H.264 encoder's buffers)**. At 12 bit (25,416,000 B) it fits. Set 12 or 10 bit before `lv_save_raw(1)`, and
restart the camera before normal recording after any 14-bit session. [data + cam]

## 2. Why slot 1 gives Err 70

The SD DMA of each slot has its own MemiArbiter pid, and the arbiter only lets a pid use the DRAM channels it is
registered on:

| pid | Owner | DRAM channels [data] |
|---|---|---|
| 0x152 | SD slot 2 (B:) | 1 2 3 4 5 |
| 0x153 | SD slot 1 (A:) | **1 2 only** |
| 0xC2 | EDMAC ch 3 = Mem1Path (the raw tap) | **4 5 only** |
| 0xD3 | EDMAC rd 59 | 1 4 5 |
| 0xD4 | EDMAC rd 60 | 1 (cannot read ch4) |
| 0x92, 0x93 | I2iDmac ch 0..3 | 1–5 |

- The check is E02666C4 (Uhs2Common): slot 0 → pid 0x152, slot 1 → pid 0x153, then MemifCheckPriority E081DD04 →
  assert "pid(%d) is not registered in DRAM-Ch%d". [code]
- Canon's MemifPriority lists: three sets at E0CC3E84, E0CC41D0, E0CC451C. The answers above are the same in all
  three. [data]
- So a frame on ch4 can go straight to the card only from slot 2. Canon's own `lv_raw_dump` (E0160386) prefers B:
  for the same reason. Don't clear the software check: the lists are also programmed into the arbiter hardware. [H]
- The tap itself cannot be redirected to ch1/ch2 (pid 0xC2 is ch4/ch5 only), so the route is **copy, not redirect**:
  EDMAC-copy the crop from ch4 into normal ch1/ch2 memory, then any card (and standard mlv_lite) can write it.

## 3. Where the tap writes

| Step | Address |
|---|---|
| `lv_save_raw` handler (state RAM 0x302F8) | E0160340 |
| `lv_set_raw_bitwidth` handler (stores the arg to 0x1F000) | E037B9BE |
| evfMemAllocateLvMem1Work: movie → WorkMem id 124; registered as MemoryNavigator type 0x10007 | E0178CCA |
| Per-frame address getter (3 callers, all MEM1): the cleanest hook to point the tap at ML slots within ch4/ch5 | E014024C |
| Mem1Path start, programs EDMAC ch 3 (only row bytes and rows: no input skip, so no crop at the tap) | E037BE92 |
| Mem1Path completion callback; calls fn = RAM 0x1F038, ctx = 0x1F03C if fn ≠ 0 (0 in movie LV: free for a frame-sync hook) | E037B9C9 |

## 4. Copy engines

- **EDMAC (MemoryToMemoryEsub1):** read channel 59 can read ch4. Measured: rd 59 → wr 4 works in movie LV.
  Write channels 15, 14 and 1 are busy (Canon's) in movie LV, and 7, 8, 12 are not allowed on ch1. [cam]
  Sequence: wake sub-chips {0, 0xA} with E07EBDC2, check the channel callback table 0x14DC18 is idle, Setup
  E096A018, SetAddress E096A236, SetSize E096A266, Start E096A152, wait for the callback, Term E096A11C. Canon's
  resource-manager lock ids for these channels were not decoded.
- **I2iDmac** (E03EF770, through FileComp's `FCU_MemcpyIbus2Ibus` E0789BD0): reaches every channel and Canon handles
  the locking, but it copies 1-D only, so a crop would need one call per line. Useful for whole frames. [code]

## 5. Data rates

Frame sizes and MB/s at 25p (23.976p ≈ ×0.96):

| Frame | 14 bit | 12 bit | 10 bit |
|---|---|---|---|
| Tap 5648x3000 | 741 | 635 | 530 |
| Active 5496x2904 | 698 | 599 | 499 |
| 3.5K 3584x2016 | 316 | 271 | 226 |
| 2.8K 2880x1620 | 204 | 175 | 146 |
| 2.5K 2560x1440 | 161 | 138 | 115 |
| 1920x1080 | 91 | 78 | 65 |

- Card: ~84 MB/s measured in one `WriteIBus` call; roughly 190–225 MB/s per UHS-II slot is the expected ceiling. [H]
- Continuous at 24/25p is realistic for 1080p at any depth, 2.5K at 14 bit, 2.8K at 12/10 bit (at the edge).
  3.5K and up: bursts only (a few seconds from ~300 MB of buffers).
- The tap adds 500–740 MB/s of traffic on DRAM ch4, which also carries the LV raw ring and the encoder. Watch for
  "HEAD BUFFER FULL" Err 70.

## 6. Canon's RAW movie encoder (CRM)

The R6 ROM contains the R5's RAW movie chain, from the record start to the file:

- RAW size kinds 193–212 in ConvertKindToParam (E0AFAF7A): MovieSize 10, GOP 7, container 3. The R6 menu tables
  have no cells for them (hidden only by the table, as ALL-I was). [code, data]
- CameraConductor builds RAW records (12 or 14 bit) without rejecting them. [code]
- The MVR opens a "CRM" instance (E077B08A) and picks the **CRX writer** (`CRXW_Create` E0604B36) for container 3. [code]
- The CRAW encoder driver `EncDrvWrapperRaw.c` (E03BB210) allocates 6 Bayer buffers of 5496×2904×12 bit. [data]
- A full CRM **player** (reader, RAW decode, Bayer develop for display) is also there. [code]

**What is missing is the LiveView front end:**

1. **Movie path selection has no RAW job.** In SelectJobDependant, E037EDE0 returns jobs only for Raw = 0; any
   Raw ≠ 0 logs "Raw:%d Reso:%d ..." and **asserts** (E037EECE). Selecting a RAW kind would end in Err 70 at the
   movie mode change, and the property would bring it back at every boot. **Don't try it on a camera.** [code]
2. **The per-frame glue** (LV raw → CRM input buffer → StartRawEncode, in evfdevUpdateParam E0141300) exists, but its
   gate E0141AC8 is true only in two still capture modes (LvCapMode 0x3B / 0x3E). Several calls in the same glue are
   compiled out (`nop` at E0141206, E016175E, E014198C, E01419A8). [code]
3. **The raw geometry** (property 0x17, 0xD0 bytes, copied to MVR+0x67C) has no producer in the ROM that could be
   found. [code, negative]
4. **The readout modes** the R5 uses for RAW (8KFIT_*, FULL_*) are "Mode Is Not Equipped" stubs on the R6. [code]

So the encoder and writer are there, but feeding them means writing Canon's missing LiveView RAW path inside
ML. The crmraw module (§0) does it without Canon's MVR: it drives the CRX encoder job by job and writes the CRM
itself. Card speed (§5) still sets the limit: 4352x2448 at
23.98p measured ~65 MB/s (4.08 GB in 62.8 s on a V60 card); a 10:21 take at 25p ran without a stop [cam].

## 7. Open points

- Which MemifPriority set is live in movie LV (selector at E04A3FE6). The pairs above do not depend on it.
- Canon's users of the EDMAC channels in movie LV, and the resource-manager lock ids.
- A tap point after the digital gain (`lv_set_raw_wp`), or exposure rules for RAW.
- Tap size in the FHD and 4K-crop LV paths (smaller RawPro sizes are listed at E1EE0DA0).
- Next step if resumed: mlv_lite with a per-frame crop copy into ch1/ch2 buffers, started from the Mem1Path
  completion callback, 1080p 12 bit first.

---

**More R6 research notes:** [Open gate internals](OPEN-GATE-INTERNALS.md) · [Video unlocks](VIDEO-UNLOCKS.md) ·
[Hidden Canon features](HIDDEN-FEATURES.md) · [Porting notes](PORTING-NOTES.md) · [Developer tools](../../tools/r6/ptp/README.md) ·
[All R6 docs](README.md)
