# Porting notes for the EOS R5 (2.2.1)

Back to [the R5 docs](README.md). [code] = read in the 2.2.1 ROM, [measured] = on the camera. No Canon code is reproduced.
All functions are Thumb: add 1 to the address when calling. The addresses in use are in `platform/R5.221/stubs.S` and `consts.h`.

## Start

- The firmware signature is 0x22C94093 from E0100000. The program and its data go to 0x1994B0 (Canon's user memory starts at 0x1994A8).
  Together they must stay below about 590 KB.
- After the restart of the firmware the loader has to start CamIF again and wait for it: [measured] 17,872 polls on the first start.
- [code] `CreateTask` (`E07E706E`) asserts right after Canon's init task, because its priority limit at `0x6A24` is still 0. The port
  uses the core below it: `E047E974` and `E047EA9E`.
- Canon's `FIO_CreateFile` adds a second directory entry if the name exists: remove the file first. `FIO_CreateDirectory` does the same with folders
  [measured]: new files go to the second one, and after a restart the first one is back. Look for the folder first. Names without a drive letter assert.
- [code] `AllocateMemory` (`E08094B4`) asserts when nothing fits; `E08093C0` answers 0 instead.

## Temperature

- Canon's temperature service (`E099CA3E`) reads eight sensors every 5 s into a table at `0x101308`, 12 bytes each: function, int16 in 1/16
  degree, padding, rounded degrees + 128. Order: DCDC, DRAM, MIMI, A, TFT, SH, IISA, IISB. Canon writes sensor A into the CR3 (maker note 4,
  value 12, minus 128).

## Counters and tasks

- [measured] Property `0x12000001` holds the mechanical shutter actions, `0x12000003` all pictures. Canon sends both at the start.
- Task info (`E04F9420`) answers -1 for a task that is gone; it holds the scheduler while it counts the stack. [measured] 156 tasks with
  Magic Lantern, 137 of them Canon's, so the list has pages (`CONFIG_TASK_LIST_PAGES`).

## Errors

- [code] Error history: pointer at `0x45B4 + 0x6C`, 0x164 bytes, 5 error numbers with 4 entries each (time, word, number, counter). An assert
  is number 101 and shows as Err 70. File and line are not stored.
- [code] Canon's assert is `E093AAA4`; it jumps through a pointer in RAM at `0x4000`, which Canon sets to `E010C706`.
- A task that Canon stopped leaves its registers at the pointer in `0x4700`; `0x46F4` is 1 after such a stop.

## Magic Lantern

The normal build of `platform/Makefile`, modelled on R6.190. What differs:

- **Start:** a task of our own starts it once Canon's screen is up and the card is there (`CONFIG_ML_START_LATER`). `B:/R5MENU.TRY` is written
  before and deleted after 20 s; if it is there at a start, Magic Lantern is left out once.
- **Buttons:** [code] Canon's GuiMainTask calls its functions through a table on its own stack (copied from `E0D5BCAC`, 7 entries). The
  port replaces the entries, if exactly one such table is there, and passes on what is not for the menu. No hook in Canon's scheduler, so
  Magic Lantern's task monitor is off.
- **Drawing:** a third layer in Canon's list of layers (XCM, pointer at `0x150C50`), in the unused lower half of Canon's second surface. The
  port checks at each start that nothing is there. Opaque black shows see-through, as on the R6 (palette in `src/bmp.c`).
- Under the menu, Canon shows its own menu on the shooting screen, so that the dials do not change the exposure (as on the R6).
- **Refused in code:** property writes, Canon's functions by name, Canon's screens other than the menu.
- Exposure properties count 768 per stop [measured: ISO 800 is 0x1800].

## LiveView image

The overlays use the image of Canon's face detection, like the R6 (`src/faceyuv.c`; addresses `FY_...` in `consts.h`).

- [measured] 640x426 in photo mode, 640x338 in 17:9 movie mode; the scene and its brightness matched a CR3.
- [measured] It covers 1024x682 on the screen and 1600x1066 in the viewfinder, both from 0,0 in photo mode.
- [code] `0x173690` holds which INFO screens are on and what they show, one table for the screen and one for the viewfinder. The screen without
  icons is number 3 on the LCD and 0 in the viewfinder.

## Modules

- A module needs the symbols of exactly the running build (`ML/MODULES/R5_221.SYM`).
- `ML/MODULES/LOADING.LCK` marks a session that did not end with a normal switch-off; modules are then left out once.
- Lua takes file handles 3 to 16 only.

## Rules for new code

- Every address is checked against the code in a ROM dump of 2.2.1 before it goes into `stubs.S` or `consts.h`.
- No own network sockets: Canon's socket functions assert when Wi-Fi stops during a call. This crashed the camera (Err 70).
- No guessed function calls, no writes to camera settings or flash. Never commit ROM dumps.
