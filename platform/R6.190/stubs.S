/** \file
 * Entry points into the firmware image.
 *
 * These are the functions that we can call from our tasks
 * in the Canon 1.9.0 firmware for the EOS R6.
 * Started from andrewpoison's R6 1.9.0 port (GPL), changed and extended since.
 */
/*
 * Copyright (C) 2026 Magic Lantern Team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the
 * Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor,
 * Boston, MA  02110-1301, USA.
 */

#include <stub.h>

/* All functions are Thumb, except memcpy_dryos (ARM). */


/** Startup **/
NSTUB(MAIN_FIRMWARE_ADDR, firmware_entry)                 // also known as 2nd stage loader, boot2 or DryOS loader
THUMB_FN(0xe07d4e60,  dcache_clean)                       // call from firmware_entry() at 0xE0100058 / 0xE010008E; loop with MCR p15 c7,c10,1; DSB
THUMB_FN(0xe07d4f34,  icache_invalidate)                  // call from firmware_entry() at 0xE0100062 / 0xE0100098; loop with MCR p15 c7,c5,1; c7,c1,6; c7,c1,0; ISB
THUMB_FN(0xe0154920,  dcache_clean_multicore)             // PL310 clean by PA: each 32-byte line to 0xC11007B0, then cache sync 0xC1100730. Same code as the bootloader's 0xE000D870, which its MMU table copy (0xE000D75C) calls after dcache_clean
THUMB_FN(0xe01000ec,  cstart)                             // call from firmware_entry() at 0xE0100022 (via BR_BR_CSTART); calls bzero32 and create_init_task(..., init_task, ...)
THUMB_FN(0xe07db168,  bzero32)                            // call from cstart() at 0xE0100138; zeros out a data structure
THUMB_FN(0xe0277618,  create_init_task)                   // call from cstart() at 0xE010019A only on core0; low-level DryOS initialization
THUMB_FN(0xe010021e,  init_task)                          // 2nd param to create_init_task() (0xE010021F); USER_MEM size checking, dmSetup, termDriverInit...

/** Startup - Digic X specials **/
THUMB_FN(0xe0005b18,  fixup_boot_memory)                  // called from 1st stage loader main 0xE000590E just before boot decision; reloads "CMIF" CamIF core blobs (ROM 0xE3E40000) via DMA

/** Tasks **/
DATA_PTR(    0x1010,  current_interrupt)                  // from interrupt handler (VBAR 0xE02FE320 + 0x18 -> 0xE022E018 str irq_id,[0x1010]); "ASSERT : Vector 0x%lx"
DATA_PTR(    0x1028,  current_task)                       // from task switch/scheduler start 0xE07C16C2 str task,[0x1028]; pointer to the current task structure
DATA_PTR(    0x4100,  task_max)                           // entry in SysConfig struct 0x40EC+0x14 (0xE01652F0 copies dryos_init_info.task_max); used by task pool init 0xE011E810
THUMB_FN(0xe07c1cda,  msleep)                             // SystemIF::KerSys.c; registered as eventproc "SleepTask" (0xE011271A)
THUMB_FN(0xe07b93a6,  _task_create)                       // SystemIF::KerTask.c; used to start TaskMain (0xE0100B46), GuiMainTask (0xE04DE4C6); wrapped by task_create() in function_overrides.c
THUMB_FN(0xe07b95be,  task_create_ex)                     // SystemIF::KerTask.c; as task_create, plus a 6th arg: the CPU (asserts if > 1). Called from 0xE025CE20, 0xE07D5C48, 0xE07DAB36
THUMB_FN(0xe03c432c,  create_task_internal)               // (entry, arg, stack, stack_size, prio, flags, name) -> id or -1, called by _task_create (0xE07B93F8, stack 0); a caller's stack is used as is (0xE011E966), 0 = from the DryOS pool (TCB+0x4A bit 7)
THUMB_FN(0xe03c4456,  start_task_internal)                // (id), called by _task_create (0xE07B9404) after create_task_internal
THUMB_FN(0xe011e846,  dryos_task_by_id)                   // (id) -> task struct, 0 when that task has ended: whole id (with its generation) at +0x40, slot not free (+0x49 != 0xFF)

/** File I/O **/
THUMB_FN(0xe07b3676,  _FIO_OpenFile)                      // Storage::Storage.c Open
THUMB_FN(0xe07b3736,  _FIO_CreateFile)                    // Storage::Storage.c Create
THUMB_FN(0xe07b38a8,  _FIO_RemoveFile)                    // Storage::Storage.c Remove
THUMB_FN(0xe07b393c,  _FIO_ReadFile)                      // Storage::Storage.c Read
THUMB_FN(0xe07b3d5e,  FIO_SeekSkipFile)                   // Storage::Storage.c Search
THUMB_FN(0xe07b3e24,  _FIO_WriteFile)                     // Storage::Storage.c Write
THUMB_FN(0xe07b459a,  FIO_CloseFile)                      // Storage::Storage.c Close
THUMB_FN(0xe07b47b2,  _FIO_GetFileSize64)                 // Storage::Storage.c AcqSize
THUMB_FN(0xe07b51e4,  _FIO_RenameFile)                    // Storage::Storage.c Rename
THUMB_FN(0xe07b5608,  _FIO_CreateDirectory)               // Storage::Storage.c CreateDir
THUMB_FN(0xe07b591a,  FIO_Flush)                          // Storage::Storage.c Flush
THUMB_FN(0xe07b5afc,  _FIO_FindFirstEx)                   // Storage::Storage.c FirstEnt
THUMB_FN(0xe07b5c0c,  FIO_FindNextEx)                     // Storage::Storage.c NextEnt
THUMB_FN(0xe07b5ccc,  FIO_FindClose)                      // Storage::Storage.c CloseEnt

/** Canon's file manager (catalog-aware, by object handle) **/
THUMB_FN(0xe099de28,  FM_RemoveFile)                      // FileMgr::FileMgr.c "RemoveFile"; (handle, cbr, ctx), async job; used by DlgPlayErase (0xE05553C0) and PTP DeleteObject (0xE067E5DC)
THUMB_FN(0xe09a52c6,  FM_IsThereHandle)                   // FileMgr::FileMgr.c "IsThereHandle"; (handle), sync: catalog lock + _FC_IsThereHandle 0xE0354888, 0 = no such object
THUMB_FN(0xe0777cc8,  FC_GetObjectPath)                   // FileComp::Catalog.c "GetObjPath"; (handle, char *path), sync: catalog lock + _FC_GetObjectPath 0xE03574F6 (path from the handle's type: 1 CRW, 2 JPG, 4 THM, 5 movie, 7 CRM, 8 HEIF; 0 = "FileType Not Found"); 0 = done, else 0x8211xxxx; 86 callers

/** Debug messages **/
THUMB_FN(0xe07da350,  DryosDebugMsg)                      // r0=class r1=level r2=format; e.g. "InitializeIntercom (%#x)" at 0xE0100AE4

/** Eventprocs (call by name) **/
THUMB_FN(0xe07c715e,  call)                               // ExecuteEventProcedure, registered at 0xE0112722

/** GUI timers **/
THUMB_FN(0xe08587d8,  SetHPTimerAfterNow)                 // System::HPTimer.c; see "comAdapterDelayMicroSecond : SetHPTimerAfterNow" (0xE067A574)
THUMB_FN(0xe085885e,  SetHPTimerNextTick)                 // System::HPTimer.c; next function, same worker (e085870c) as SetHPTimerAfterNow
THUMB_FN(0xe07c61e8,  SetTimerAfter)                      // SystemIF::Timer1m.c
THUMB_FN(0xe07c629e,  CancelTimer)                        // SystemIF::Timer1m.c block; CancelRefreshTimer (0xE0B835D4)

/** Memory allocation **/
THUMB_FN(0xe07d54d4,  _AllocateMemory)                    // NG AllocateMemory
THUMB_FN(0xe07d568c,  _FreeMemory)                        // uses the same heap [0x5348]; wrapper -> 0xE07D556A
THUMB_FN(0xe07d535e,  GetMemoryInformation)               // called from _AllocateMemory(); "[MEM] ERROR GetMemoryInformation"
THUMB_FN(0xe07d5332,  GetSizeOfMaxRegion)                 // called from _AllocateMemory(); "[MEM] ERROR GetSizeOfMaxRegion"
THUMB_FN(0xe07d57a8,  _AllocateMemoryRewind)              // the next search starts at the lowest free block again (heap+0x20 = heap+0x14, under the heap's lock); called by WINSYS when it makes some dialogs
THUMB_FN(0xe07c33cc,  _alloc_dma_memory)                 // allocates 64 bytes more, aligns at 32 and sets the uncacheable bit (SystemIF::Cache.c)
THUMB_FN(0xe07c33d2,  _free_dma_memory)                   // paired with the above; clears the uncacheable bit and frees the raw pointer
THUMB_FN(0xe0a0b674,  _malloc)                            // Just before conditional uart_printf("can't malloc(%d)") (0xE029B65E)
THUMB_FN(0xe0a0b6ac,  _free)                              // After malloc() in ROM; same pool 0xFCF48

/** Memory info **/
THUMB_FN(0xe07b2ef8,  res_memshow)                        // DIGIX X replacement of smemShowFix(); eventproc "res_memshow", arg is POINTER to bitmask (1/2/4)
THUMB_FN(0xe02edfbc,  memmap_info)                        // Exception vector, DRYOS system memory etc
THUMB_FN(0xe0327abc,  malloc_info)                        // Malloc Information
THUMB_FN(0xe0327b54,  sysmem_info)                        // System Memory Information
THUMB_FN(0xe0277758,  GetSysMemInfo)                      // fills the 10 words sysmem_info prints (start, end, total, allocated, peak, count, free, max free block, free blocks); heap 0xFCF24, the one task stacks come from (0xE0166BC0); -1 in an interrupt

/** Misc **/
THUMB_FN(0xe07c3318,  uart_printf)                        // in init task, prints "%s READY\n" (0xE010075C)
THUMB_FN(0xe0123774,  vsnprintf)                          // called by LogFile_printf(..., "*Data Lost*\n", ...) at 0xE01242EA

/** Tasks (2) **/
DATA_PTR(    0x413c,  task_dispatch_hook)                 // called in task switch 0xE07C1396/0xE07C13FE as hook(reason, prev_task, next_task) before current_task is updated
THUMB_FN(0xe011e900,  task_trampoline)                    // task_create -> e03c432c -> prepare_task_trampoline (e011e920) passes task_trampoline+1 to e014258e
THUMB_FN(0xe02cac34,  _get_task_info_by_id)               // called just before " CORE : %d\n" in exception dump (0xE01AEAAE); fills task_attr V5

/** Interrupts, inter-core RPC (for CONFIG_RPC, not enabled yet) **/
THUMB_FN(0xe0164540,  send_software_interrupt)            // (sgi, cpu_mask): GICD_SGIR 0xC1001F00 = cpu_mask << 16 | sgi; DryOS sends SGI 0xA with it to the other core (0xE07C1166)
// The next two are RAM code: firmware_entry (0xE0100076) copies ROM 0xE2039F20-0xE203C46C
// to 0xDFFC7000-0xDFFC954C before cstart, so they exist before any ML code runs.
// See M50.110 for why _request_RPC must not be called directly (use request_RPC()).
THUMB_FN(0xdffc7d72, _request_RPC)                        // ROM copy at 0xE203AC92; (func, arg): stores the request and sends SGI 0xC to the other core, -1 on timeout. A NULL request (0xDFFC7D18) parks the other core
THUMB_FN(0xdffc7d92,  clear_RPC_request)                  // ROM copy at 0xE203ACB2; 0x20 after _request_RPC, as on M50; clears the request slot under the same spinlock, returns 0

/** MMU (for CONFIG_MMU / CONFIG_MMU_REMAP, not enabled yet) **/
THUMB_FN(0xe07d4992,  change_mmu_tables)                  // (ttbr0, ttbr1, cpu_id): DACR, TTBR0, TTBR1, CONTEXTIDR, TTBCR = 7, local TLBIALL. Same code as the bootloader's MMU enable 0xE0004A26; no caller in main firmware
ARM32_FN(0xe07da0c8,  memcpy_dryos)                       // ARM code (Thumb callers use BLX, e.g. 0xE0100E4A; ~3000 calls). In ROM, after MAIN_FIRMWARE_ADDR, needs no setup; see 200D.101

/** Recursive locks **/
THUMB_FN(0xe07d5cc8,  CreateRecursiveLock)                // SystemIF::KerMisc.c; called with "PCOMNET_WINE CBMan" (0xE0AC58D4)
THUMB_FN(0xe07c1f08,  AcquireRecursiveLock)               // SystemIF::KerRLock.c
THUMB_FN(0xe07c1fd2,  ReleaseRecursiveLock)               // SystemIF::KerRLock.c

/** Semaphores **/
THUMB_FN(0xe07d9eb4,  create_named_semaphore)             // SystemIF::KerSem.c; init_task calls it with "PU0Wait", "PU1Wait", "CCInit" (0xE0100B4E)
THUMB_FN(0xe07da02a,  give_semaphore)                     // SystemIF::KerSem.c, lines 0x162/0x167
THUMB_FN(0xe07d9fb0,  take_semaphore)                     // SystemIF::KerSem.c, lines 0x133/0x136
THUMB_FN(0xe07d9f80,  take_semaphore_now)                 // SystemIF::KerSem.c; take with zero timeout, just before take_semaphore

/** GUI **/
DATA_PTR(    0x5460,  gui_main_struct)                    // via string "QueueClearFlg Clear", accessed by that function; queue at +0x1C
DATA_PTR(   0x182ac,  gui_task_list)                      // via WINSYS_CreateController() (0xE0A9E8E6)
THUMB_FN(0xe04de3f8,  gui_main_task)                      // via task_create("GuiMainTask"...) in UiOpe_Initialize (0xE04DE4C4)
THUMB_FN(0xe04de52e,  gui_enqueue_message)                // via string "warning! QueueLength=" and "GUI::GUI.c" in one function
THUMB_FN(0xe059193c,  gui_massive_event_loop)             // various "GUICMD_"* strings; tail-called from GMT_FUNCTABLE[0]
THUMB_FN(0xe079a6c0,  SetGUIRequestMode)                  // by debug message "SetGUIRequestMode(0x%08x)". New style (RP+)
// gui_init_end and GUI_Control DNE. Implemented via function_overrides.

/** Dialog API **/
THUMB_FN(0xe078ded8,  dialog_redraw)                      // WINSYS_CreateDialogBox (0xE078DEAC)+0x2C like R5; checks pDialog signature (Dialog.c line 0x2BA). Really WINSYS_DisplayDialog: on a dialog already shown it only logs "already Display!!!"; the dirty-rect flush is 0xE078C8C4
THUMB_FN(0xe0799b50,  dialog_set_property_str)            // call with "RF-TEST" as 3rd arg (0xE0446DC0)
THUMB_FN(0xe078c8c4,  dialog_refresh)                     // repaints a shown dialog's dirty rect; Canon calls it after changing items, in task CtrlSrv (format dialog 0xE0BAD0DC, 0xE0BAD356). 7 = bad signature, 0 = ok

/** GUI timers (2) **/
THUMB_FN(0xe09e2e2e,  StartDateTimer)                     // by debug message "MenuMain.c StartDateTimer(%#x)"
THUMB_FN(0xe09e2eea,  CancelDateTimer)                    // by debug message "CancelDateTimer"

/** Queue **/
THUMB_FN(0xe07b8f4c,  msg_queue_create)                   // SystemIF::KerQueue.c; used in UiOpe_Initialize() with "GuiMainQueue" (0xE04DE4B0)
THUMB_FN(0xe07b9010,  msg_queue_receive)                  // SystemIF::KerQueue.c; used in gui_main_task() (0xE04DE416)
THUMB_FN(0xe07b916e,  msg_queue_post)                     // SystemIF::KerQueue.c; used in gui_enqueue_message() (0xE04DE562)
THUMB_FN(0xe07b91a4,  msg_queue_count)                    // SystemIF::KerQueue.c; before "warning! QueueLength (%d)" (0xE0A9E110)

/** Memory **/
THUMB_FN(0xe07e5b40,  AllocateMemoryResource)             // System::RscWrap.c, dispatch via [0x527C+0]; "[RD ERROR] AllocateMemoryResource failed" after call
THUMB_FN(0xe07e5b6e,  AllocateContinuousMemoryResource)   // System::RscWrap.c, dispatch via [0x527C+4]; "AllocateContinuousMemoryResource failed" after call
THUMB_FN(0xe07e5b9c,  FreeMemoryResource)                 // System::RscWrap.c, dispatch via [0x527C+8]
THUMB_FN(0xe07bc480,  GetFirstChunkFromSuite)             // In ConcatMemorySuite-like fn 0xE07BCDC4, first function called; PackMem.c
THUMB_FN(0xe07bcd02,  GetNextMemoryChunk)                 // In ConcatMemorySuite-like fn 0xE07BCDC4, called in loop with param2 as 1st arg
THUMB_FN(0xe07bc222,  GetMemoryAddressOfMemoryChunk)      // uses chunk from GetNextMemoryChunk(); returns [chunk+0x18]
THUMB_FN(0xe07bbeae,  CreateMemoryChunk)                  // just after GetMemoryAddressOfMemoryChunk() in 0xE07BCDC4; also called from CreateMemorySuite(); malloc(0x30)
THUMB_FN(0xe07bc3fc,  AddMemoryChunk)                     // just after CreateMemoryChunk() in 0xE07BCDC4; appends to tail
THUMB_FN(0xe07bc8c0,  CreateMemorySuite)                  // One of few xrefs of CreateMemoryChunk(); "System::PackMem.c", calls malloc(0x18)
THUMB_FN(0xe07bc630,  DeleteMemorySuite)                  // DebugMsg "DeleteMemorySuite 0x%x"
// disabled using CONFIG_MEMORY_SRM_NOT_WORKING
// DIGIC X does not use RscMgr anymore, those are dummy functions that just assert!
//THUMB_FN(0xe080bb28,  SRM_AllocateMemoryResourceFor1stJob)// DUMMY on DIGIC X: asserts in Resource::RscMgrOldApiStub.c line 43 - keep disabled (CONFIG_MEMORY_SRM_NOT_WORKING)
//THUMB_FN(0xe080bb32,  SRM_FreeMemoryResourceFor1stJob)    // DUMMY on DIGIC X: asserts in Resource::RscMgrOldApiStub.c line 45 - keep disabled

/** Uncategorized **/
DATA_PTR(   0x1f518,  sd_device)                          // From SD_DeviceCreate: (0xE01E3072), array of 2 device ptrs; index = StorageID == 1 ? 0 : 1 (0xE0190FC8), so A: = [1], B: = [0] (SD_DEVICE_INDEX_A/B)
THUMB_FN(0xe0a84d60,  _LoadCalendarFromRTC)               // Used in GUI_SetStartMovieRecDate() (0xE08CD214)
THUMB_FN(0xe0bfdda4,  ErrForCamera_handler)               // via debug msg: "DlgErrForCamera.c TERMINATE_WINSYS"

/** Properties **/
THUMB_FN(0xe07c2d30,  _prop_cleanup)                      // PropertyMgr.c cmd 5 (token, prop); prop_register_slave+0x5AA like R5/850D/M6II
THUMB_FN(0xe07c2786,  prop_register_slave)                // PropertyMgr.c cmd 3, copies propID list (list,count,handler,priv,token_handler)
THUMB_FN(0xe07c2854,  _prop_request_change)               // PropertyMgr.c cmd 6 (prop,addr,len); called after "update inner version string. \"%s\"" (0xE01015DC)

/** Shutter button (CONFIG_SW12_VIA_CC, see consts.h) **/
// CameraConductor callbacks of the physical shutter switch, from andrewpoison's port (227138ec7).
// Switch table 0xE0FE5C84 rows {7, 0xE0296519} / {8, 0xE029652F}; registered for MPU keys 5 / 6
// (0xE033A9B8), which Canon calls from SIO3_ISR via 0xE033AA4A / 0xE033AA50 -> 0xE033AA0E -> 0xE06D30AE.
// (status): 1 = pressed, else released. Leaf: strb status to [[0x10AB8]+0xDF] / [+0xE0], then
// tail call to the event post 0xE0287C2E (SW1 0x20000400 on / 0x20000800 off, SW2 0x20001000 / 0x20002000):
// two short IRQ-off sections, SetEventFlag, no wait; returns 0, or 7 after an assert if CC's event flag is bad.
THUMB_FN(0xe0296518,  CC_SW1_CBR)
THUMB_FN(0xe029652e,  CC_SW2_CBR)

/** Front lamp (FEATURE_TALLY_LIGHT) **/
THUMB_FN(0xe09b5d0a,  SpecificToPartner)                  // (class, sub, len, buf): message to the MPU, buf is copied; front_lamp_set in function_overrides.c

/** General FEATURE_VRAM_RGBA stubs **/
//THUMB_FN(0xe0260a16,  VMIX_TransferRectangleToVram)       // via debug message "VMIX_TransferRectangleToVram %d %d"; not needed - reference for winsys_sem/XimrExe/_pXCM
//THUMB_FN(0xe0233cc6,  RENDERER_InitializeScreen)          // via debug message "RENDERER_InitializeScreen %#x, %d, %#x"; not needed - reference for _rgb_vram_info
DATA_PTR(   0x18408,  winsys_sem)                         // Used in VMIX_TransferRectangleToVram() around XimrExe call (take_semaphore([0x18404+4],5000)); created as "Winsys_Wait_v" in VMIX_InitializeScreen
DATA_PTR(   0x183d4,  _rgb_vram_info)                     // in RENDERER_InitializeScreen(), written just after MARVs are created / "JediWrapperClearSurface vram:%d" (0x183C4+0x10)
THUMB_FN(0xe01a2688,  XimrExe)                            // In VMIX_TransferRectangleToVram(), just before "XimrExe" debug message; Graphic::XimrApiSub.c

/** Sound effects (CONFIG_BEEP_SE, src/beep.c), AudioDS::AudioBeep.c **/
THUMB_FN(0xe085e044,  SE_BeepStart)                       // "SE_BeepStart" 0xE0FB8BEC; (tag, 0x40-byte request): copies it, posts event 1 to "ABeepObject"; called by SE_PlayStart 0xE085E4F6, SE_TestWavPlayStart 0xE085E902
THUMB_FN(0xe085e0b4,  SE_BeepStop)                        // "SE_BeepStop" 0xE0FB8BFC; 0 = tone generator, 1 = PCM channel; posts event 2
THUMB_FN(0xe085e380,  SE_PlayPWMWait)                     // "SE_PlayPWMWait" 0xE0FB8CBC; waits for PCM state [[0xE628]+0x48] == 3 (msleep 11), SE_BeepStop(1) after 16 polls (at once if arg 0)

/** Canon GUI repaint (CONFIG_CANON_GUI_REPAINT, src/bmp.c canon_gui_repaint) **/
THUMB_FN(0xe09abc20,  CtrlSrv_SetTimerAfter)              // WindowSystem::CtrlSrv.c: (delay_ms, cbr, overrun_cbr, arg), cbr(x, arg) runs in task CtrlSrv; odd return = error, 0x17 = CtrlSrv not up; e.g. 0xE044C378
THUMB_FN(0xe07b8d1a,  WINSYS_LockRefresh)                 // winsys_state+0xC ++
THUMB_FN(0xe07b8cde,  WINSYS_UnlockRefresh)               // (x,y,w,h): winsys_state+0xC --; at 0, 0xE07B8CB4 repaints the 6 root windows in the rect + VMIX transfer. UpdateLiveViewDialog 0xE05E04CC ends with (0,0,0x400,0x21C)
DATA_PTR(   0x18430,  winsys_state)                       // the two above; +8 transfer deferred, +0xC refresh batch count, +0x10 physical refresh off (DlgLiveView 0xE05DE7C2)

/** Display layers per output (CONFIG_DISP_LAYERS, FEATURE_HDMI_INFO_SCREEN in src/tweaks.c) **/
// (id, layer, 0, 0): id < 0x3E7 asks the layer off / gives it back on that output; post to DispVramCtrl
// ([0xEA60], ids at +0x20, Panel masks +0x34, Line +0x64), no wait; 0 ok, 3 bad args. Layers: 0x10 image,
// 0x0E Canon's GUI (ML's drawing too). Canon: HDMI clean = GUI off on Line (E052F23E); seen on camera 12-04
THUMB_FN(0xe07b0a76,  DISP_LayerOnPanel)
THUMB_FN(0xe07b0e58,  DISP_LayerOffPanel)
THUMB_FN(0xe07b0b1a,  DISP_LayerOnLine)
THUMB_FN(0xe07b0f04,  DISP_LayerOffLine)
THUMB_FN(0xe07b0ac8,  DISP_LayerOnEvf)
THUMB_FN(0xe07b0eae,  DISP_LayerOffEvf)

/**
 * Things needed for CONFIG_COMPOSITOR_XCM.
 *
 * Like R5: two RGBA layers of 2048x1080, LCD area 720x480 at (152,30)
 * (WINSYS_SetRGBAVramActualSizeAndOffset 0xE078C82C).
 * With CONFIG_COMPOSITOR_XCM we ask XCM via XCM_GetSourceSurface() for layer 0.
 */
THUMB_FN(0xe01755b0,  XCM_GetSourceSurface)               // by debug message "XCM_GetSourceSurface layerIndex = %d"
THUMB_FN(0xe017532e,  XCM_SetSourceSurface)               // "XCM_SetSourceSurface layerIndex = %d"; (xcm, layer < 4, MARV): xcm+0x1700+layer*0x24, sets xcm+0x1798 (changed)
THUMB_FN(0xe01755e8,  XCM_SetSourceArea)                  // "XCM_SetSourceArea layerIndex = %d"; (xcm, layer, x, y, w, h) as u16 at xcm+0x1704+layer*0x24
THUMB_FN(0xe089f256,  MemifWindow_GetIBusAddress)         // CPU address -> 64-bit IBus address via the memif windows (0x1355A4); called by CreateMARV 0xE0535FA8
THUMB_FN(0xe01750fa,  XCM_MakeContext)                    // by debug message "XCM_MakeContext Illegal handle"; (xcm): rebuilds the Ximr contexts after XCM_Set*, under winsys_sem before XimrExe (VMIX_TransferRectangleToVram 0xE0260C16)
DATA_PTR(  0x14b2d8,  _pXCM)                              // param1 to XCM_MakeContext() when called from VMIX_TransferRectangleToVram() (ldr =0x14B2E4; subs #12)

/** Wrong on purpose **/
DATA_PTR(       0x0,  LCD_Palette)                        // DIGIC X has no palette

/** App handlers **/
THUMB_FN(0xe0744ce6,  PlayMain_handler)                   // via debug string "PlayMain_StartPlayMain", handler passed to WINSYS_CreateDialogBox
THUMB_FN(0xe08ec40a,  ShootOlcApp_handler)                // via debug string "StartShootOlcApp PushPalette(%d)"
THUMB_FN(0xe05dec48,  LiveViewApp_handler)                // via debug string "StartLiveViewApp(%#x)"
//THUMB_FN(0xe0ba0a10,  LiveViewShutterApp_handler)         // via debug string "StartLiveViewShutterApp"
THUMB_FN(0xe07ef818,  PlayMovieGuideApp_handler)          // via debug string "PlayMovieGuide_Start" (DlgPlayMovieGuide.c), handler passed to WINSYS_CreateDialogBox

/** Dialog pointers of the apps above (result of WINSYS_CreateDialogBox) **/
//DATA_PTR(   0x16de4,  PlayMain_dialog)                    // via debug string "PlayMain_StartPlayMain", result of WINSYS_CreateDialogBox (0x16DD4+0x10)
//DATA_PTR(   0x21300,  ShootOlcApp_dialog)                 // via debug string "StartShootOlcApp PushPalette(%d)", result of WINSYS_CreateDialogBox
DATA_PTR(   0x1624c,  LiveViewApp_dialog)                 // via debug string "StartLiveViewApp(%#x)", result of WINSYS_CreateDialogBox (0x16248+4)
//DATA_PTR(   0x2081c,  LiveViewShutterApp_dialog)          // via debug string "StartLiveViewShutterApp", result of WINSYS_CreateDialogBox

/** UNUSED but referenced elsewhere **/
//THUMB_FN(0xe078deac,  WINSYS_CreateDialogBox)             // Equiv. of CreateDialogBox(); forces layer ID 0; called before "Start*App WINSYS_CreateDialogBox(%#x)" messages
//THUMB_FN(0xe078dec2,  WINSYS_CreateDialogBoxEx)           // CreateDialogBox with extra layer ID arg (6 args); wraps core 0xE078DC58 (8 args); used with layer 1 by StartLiveViewSilentShutterApp
//THUMB_FN(0xe089f256,  MemifWindow_GetIBusAddress)         // Peripheral::MemifWindow.c: CPU addr -> 64-bit IBus addr (r0:r1), asserts addr < 0xC0000000
//THUMB_FN(0xe09499d4,  dump_file)                          // Edet::FmidCtrlDebug.c: saves to "A:/%s" or "B:/%s" ("Card is not mounted"); calls FIO_RemoveFile/CreateFile/WriteFile/CloseFile/Flush

/** PTP **/
THUMB_FN(0xe029bb56,  ptp_register_handler)               // "[PTPtoFAPI]AddPTPOperationFunction"; args (opcode, handler, flag) - 3rd arg is a flag, not priv; Canon registers 0x9052..0x905B with it at 0xE026B278
