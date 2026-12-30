/* Canon functions used by this port, EOS R5 firmware 2.2.1 only.
 *
 * Every address was read in a 2.2.1 ROM dump and checked against the code there: its
 * calls, its strings, or the code that loads it. */
#include <stub.h>

/* startup */
NSTUB(MAIN_FIRMWARE_ADDR, firmware_entry)
THUMB_FN(0xe0808e40, dcache_clean)              // called at 0xE0100058
THUMB_FN(0xe0808f14, icache_invalidate)         // called at 0xE0100062
THUMB_FN(0xe01000ec, cstart)
THUMB_FN(0xe080b0ec, bzero32)                   // called at 0xE0100138
THUMB_FN(0xe027dc78, create_init_task)          // called at 0xE010019A
THUMB_FN(0xe010021e, init_task)                 // argument of the call above
THUMB_FN(0xe0005b78, canon_camif_start)         // called by the first loader, 0xE000598C
THUMB_FN(0xe000d076, canon_camif_status)        // 0 = ready, 1 = busy, -1 = error

/* tasks: the core below CreateTask. CreateTask itself (0xE07E706E) checks the priority
 * against a limit at 0x6A24 that is still 0 when Canon's init_task returns. */
THUMB_FN(0xe047e974, raw_task_create)           // (entry, arg, 0, stack, priority, 0, name), -1 = failed
THUMB_FN(0xe047ea9e, raw_task_start)
THUMB_FN(0xe07f1702, msleep)

/* memory */
THUMB_FN(0xe07f7728, _alloc_dma_memory)         // 32-byte aligned, uncached address
THUMB_FN(0xe07f772e, _free_dma_memory)

/* AllocateMemory asserts when nothing fits; this inner part answers 0. (pool, size) */
THUMB_FN(0xe08093c0, pool_try_allocate)
THUMB_FN(0xe080966c, pool_free)

/* files */
THUMB_FN(0xe07e1e4a, _FIO_OpenFile)
THUMB_FN(0xe07e1f0a, _FIO_CreateFile)
THUMB_FN(0xe07e207c, _FIO_RemoveFile)
THUMB_FN(0xe07e2110, _FIO_ReadFile)
THUMB_FN(0xe07e25f8, _FIO_WriteFile)
THUMB_FN(0xe07e2d6e, FIO_CloseFile)
THUMB_FN(0xe07e2f86, _FIO_GetFileSize64)
THUMB_FN(0xe07e39b8, _FIO_RenameFile)

/* USB, only for CONFIG_PTP=y */
THUMB_FN(0xe029e98e, ptp_register_handler)      // called at 0xE027D410 for 0x9052
DATA_PTR(0x190b4, ptp_command_manager)          // 0 until Canon's USB layer exists

/* locks, semaphores, queues */
THUMB_FN(0xe0809ca8, CreateRecursiveLock)
THUMB_FN(0xe07f55dc, AcquireRecursiveLock)
THUMB_FN(0xe07f56a6, ReleaseRecursiveLock)
THUMB_FN(0xe0809e38, create_named_semaphore)
THUMB_FN(0xe0809f34, take_semaphore)
THUMB_FN(0xe0809f04, take_semaphore_now)        // the same with a timeout of 0; 13 = not free
THUMB_FN(0xe0809fae, give_semaphore)
THUMB_FN(0xe07e6b0c, msg_queue_create)
THUMB_FN(0xe07e6bd0, msg_queue_receive)
THUMB_FN(0xe07e6d2e, msg_queue_post)

THUMB_FN(0xe012477c, vsnprintf)                 // writes up to size + 1 bytes

/* the same function as FIO_CloseFile above; ML's own name is taken by ml.c */
THUMB_FN(0xe07e2d6e, canon_close_file)

/* GUI */
THUMB_FN(0xe04a787a, gui_enqueue_message)       // (0, button code, object, argument)
THUMB_FN(0xe07c65cc, canon_set_gui_mode)        // SetGUIRequestMode
THUMB_FN(0xe0a0d774, CtrlSrv_SetTimerAfter)     // the callback runs in Canon's drawing task

/* drawing: XCM is Canon's list of layers, XimrExe puts them on the screen */
THUMB_FN(0xe017a1fc, XCM_GetSourceSurface)
THUMB_FN(0xe0179f7a, XCM_SetSourceSurface)
THUMB_FN(0xe017a234, XCM_SetSourceArea)
THUMB_FN(0xe0179d46, XCM_MakeContext)
THUMB_FN(0xe01aa5f0, XimrExe)
THUMB_FN(0xe091bf76, MemifWindow_GetIBusAddress)
DATA_PTR(0x150c50, _pXCM)
DATA_PTR(0x199cc, winsys_sem)
DATA_PTR(0x199f4, winsys_state)
DATA_PTR(0x19998, _rgb_vram_info)

/* ---- for Magic Lantern's normal build ---- */

/* tasks */
DATA_PTR(0x1010, current_interrupt)
DATA_PTR(0x1028, current_task)                  // the scheduler core 0xE07EF76C stores it
DATA_PTR(0x4100, task_max)                      // 0xE011F84E compares it
THUMB_FN(0xe04f9420, _get_task_info_by_id)      // (id, out), used by the exception report
THUMB_FN(0xe011f84e, dryos_task_by_id)          // called by the one above
THUMB_FN(0xe07e7286, task_create_ex)            // CreateTask with a CPU number
/* the core below CreateTask under ML's names: a stack from the caller is used as it is */
THUMB_FN(0xe047e974, create_task_internal)
THUMB_FN(0xe047ea9e, start_task_internal)

/* files, Storage.c */
THUMB_FN(0xe07e2532, FIO_SeekSkipFile)
THUMB_FN(0xe07e3ddc, _FIO_CreateDirectory)
THUMB_FN(0xe07e40ee, FIO_Flush)
THUMB_FN(0xe07e42d0, _FIO_FindFirstEx)
THUMB_FN(0xe07e43e0, FIO_FindNextEx)
THUMB_FN(0xe07e44a0, FIO_FindClose)

/* log and timers */
THUMB_FN(0xe080a2d4, DryosDebugMsg)
THUMB_FN(0xe07f2b5c, uart_printf)
THUMB_FN(0xe07f74c8, SetTimerAfter)
THUMB_FN(0xe07f757e, CancelTimer)
THUMB_FN(0xe0864ce8, SetHPTimerAfterNow)
THUMB_FN(0xe0864d6e, SetHPTimerNextTick)

/* memory */
THUMB_FN(0xe08094b4, _AllocateMemory)           // asserts when nothing fits
THUMB_FN(0xe080966c, _FreeMemory)
THUMB_FN(0xe080933e, GetMemoryInformation)
THUMB_FN(0xe0809312, GetSizeOfMaxRegion)
THUMB_FN(0xe04a6f7c, _malloc)
THUMB_FN(0xe04a6fb4, _free)
THUMB_FN(0xe027ddb8, GetSysMemInfo)             // fills the 10 numbers of "System Memory Information"

/* clock: (struct tm *, 0, 0, 16) */
THUMB_FN(0xe0b14d80, _LoadCalendarFromRTC)

/* properties: only reading. The function that changes one (0xE07F2098) is left out on purpose. */
THUMB_FN(0xe07f1fca, prop_register_slave)       // command 3 of PropertyMgr
THUMB_FN(0xe07f2574, _prop_cleanup)             // command 5: this handler is done

/* GUI */
THUMB_FN(0xe07e6d64, msg_queue_count)
THUMB_FN(0xe0b16e36, CancelDateTimer)
/* handlers that Canon passes to its dialog function 0xE07C9910 */
THUMB_FN(0xe0765212, PlayMain_handler)
THUMB_FN(0xe0aab13a, ShootOlcApp_handler)
THUMB_FN(0xe0600728, LiveViewApp_handler)
THUMB_FN(0xe0824c00, PlayMovieGuideApp_handler)
DATA_PTR(0x19870, gui_task_list)                // CtrlMan.c; +8 is the first controller (0xE0AB70D4)
DATA_PTR(0x16ad4, LiveViewApp_dialog)           // 0xE0601DDC stores the dialog here
