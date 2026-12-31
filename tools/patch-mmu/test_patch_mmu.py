"""Host tests of src/patch_mmu.c and src/dryos_rpc.c: patches while the second core comes late, never, and then again.
Run: python3 tools/patch-mmu/test_patch_mmu.py
Needs Linux (or WSL) and gcc, no ROM: two_cores.c compiles the real files for the PC, for the EOS R6, with a made-up program."""
import ctypes
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
TOP = HERE.parents[1]
CAMERA = TOP / "platform" / "R6.190"

ROM, RAM = 0xE0200000, 0x10000000
OTHER_PAGE, THIRD_PAGE = ROM + 0x10000, ROM + 0x20000   # the third one is not remapped yet
NEVER = 2**64 - 1

OK, ALREADY, TOO_MANY, OTHER_VALUE, CPU1, MALFORMED = 0, 0x2, 0x4, 0x8, 0x200, 0x2000   # E_PATCH_ in src/patch.h
WRONG_CORE, NOT_INIT = 0x80, 0x400
OVERWRITTEN = 0x20000   # E_UNPATCH_ there
SHORT_US, LONG_US = 20_000, 200_000


class Change(ctypes.Structure):
    """struct change in two_cores.c"""
    _fields_ = [(n, ctypes.c_uint32) for n in ("address", "old", "new", "size")]


def change(address, size=4, wrong=0):
    """A patch of the made-up program, whose word n is 0x1000 + n, or of the word in RAM."""
    old = 0x1000 + (0 if address == RAM else (address - ROM) // 4)
    return Change(address, old + wrong, old + 0x100000, size)


def compile_camera(folder):
    """The library with both cores. gui.h and consts.h come from the camera's folder, which cannot be searched for <...>: it has
    a features.h, as the PC."""
    for name in ("gui.h", "consts.h"):
        (folder / name).write_text(f'#include "{CAMERA / name}"\n')
    library = folder / "two_cores.so"
    proc = subprocess.run(
        [shutil.which("gcc") or "cc", "-std=gnu99", "-O1", "-g", "-w", "-shared", "-fPIC", "-iquote", str(CAMERA), "-idirafter", str(folder),
         "-I", str(CAMERA / "include"), "-I", str(TOP / "src"), "-DCONFIG_R6=1", "-DCONFIG_R6_190=1", "-DCONFIG_FW_VERSION=190",
         '-DCAMERA_MODEL="R6"', '-DVERSION="test"', "-DCURRENT_CAMERA_SIGNATURE=1", "-DMAIN_FIRMWARE_ADDR=0xE0100000",
         "-DRESTARTSTART=0x1900A0", str(HERE / "two_cores.c"), "-o", str(library)],
        capture_output=True, text=True,
    )
    if proc.returncode:
        raise AssertionError(proc.stdout + proc.stderr)
    return library


class TwoCores(unittest.TestCase):
    """Each test has a fresh camera: a copy of the library with its own variables."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.library = compile_camera(Path(cls.tmp.name))

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def setUp(self):
        own = Path(self.tmp.name) / (self.id().split(".")[-1] + ".so")
        shutil.copy(self.library, own)
        self.camera = ctypes.CDLL(str(own))
        self.camera.word_at.restype = ctypes.c_uint32
        self.assertEqual(self.camera.prepare(), 0)

    def get(self, name, kind=ctypes.c_int):
        return kind.in_dll(self.camera, name).value

    def set(self, name, value, kind=ctypes.c_int):
        kind.in_dll(self.camera, name).value = value

    def cpu1_comes(self, us):
        """Until then, from now on, the second core takes no request."""
        self.set("cpu1_comes_at", us if us == NEVER else self.time() + us, ctypes.c_uint64)

    def time(self):
        return self.get("now_us", ctypes.c_uint64)

    def timeouts(self):
        return self.get("mmu_cpu1_timeouts")

    def apply(self, *changes, together=False):
        """The answer, and after each call: interrupts are on again, and either all changes are there or none."""
        before = [self.word(c) for c in changes]
        error = self.camera.apply((Change * len(changes))(*changes), len(changes), together)
        self.assertEqual(self.get("interrupts"), 0, "interrupts are still off")
        self.assertEqual([self.word(c) for c in changes], before if error else [c.new for c in changes])
        return error

    def together(self, *changes):
        return self.apply(*changes, together=True)

    def word(self, c):
        return self.camera.word_at(c.address)

    def expect_free(self):
        """The second core runs, and the next request finds the semaphore free."""
        self.camera.let_pass(100)
        self.assertEqual(self.get("semaphore_taken"), 0)
        self.assertEqual(self.get("stood"), 0)


FIRST, SECOND, FAR, WORD_IN_RAM = change(ROM), change(ROM + 4), change(OTHER_PAGE), change(RAM)


class PatchesOneByOne(TwoCores):
    """apply_patches() with apply_patch(), as all of ML's features use it."""

    def test_rom_and_ram_go_in_with_one_stop(self):
        self.assertEqual(self.apply(FIRST, FAR, WORD_IN_RAM), OK)
        self.assertEqual(self.get("requests"), 1)
        self.assertEqual(self.get("stops"), 1)
        self.assertEqual(self.get("is_cpu1_ready"), 1)
        self.assertEqual(self.timeouts(), 0)
        self.expect_free()

    def test_the_second_core_loads_the_tables_again_only_for_rom(self):
        self.assertEqual(self.apply(WORD_IN_RAM), OK)
        self.assertEqual(self.get("tables_taken"), 0)
        self.assertEqual(self.apply(FIRST), OK)
        self.assertEqual(self.get("tables_taken"), 1)

    def test_a_hook_of_eight_bytes_goes_in(self):
        self.assertEqual(self.apply(change(ROM, size=8)), OK)
        self.assertEqual(self.camera.word_at(ROM + 4), SECOND.new)

    def test_before_the_second_core_is_up_nobody_asks_it(self):
        self.set("is_cpu1_ready", 0)
        self.assertEqual(self.apply(FIRST, WORD_IN_RAM), OK)
        self.assertEqual(self.get("requests"), 0)

    def test_a_late_second_core_costs_no_patch(self):
        for late, c in ((LONG_US * 3 // 4, FIRST), (LONG_US * 3 // 4, WORD_IN_RAM)):
            with self.subTest(address=hex(c.address)):
                self.cpu1_comes(late)
                self.assertEqual(self.apply(c), OK)
        self.assertEqual(self.timeouts(), 0)

    def test_without_the_second_core_it_ends_and_changes_nothing(self):
        for c in (FIRST, WORD_IN_RAM):
            with self.subTest(address=hex(c.address)):
                self.cpu1_comes(NEVER)
                start = self.time()
                self.assertEqual(self.apply(c), CPU1)
                self.assertLess(self.time() - start, 2 * LONG_US)
                self.assertEqual(self.camera.number_of_patches(), 0)
                self.assertIn(b"CPU1_SUSPEND_FAIL", self.get("console", ctypes.c_char * 100))
        self.assertEqual(self.timeouts(), 2)

    def test_without_the_second_core_a_batch_waits_only_once(self):
        """Also with pages that are not remapped yet: each of them would wait as long again."""
        new_pages = [change(THIRD_PAGE + 4 * i) for i in range(3)]
        for batch in (new_pages, [FIRST, SECOND, FAR]):
            with self.subTest(address=hex(batch[0].address)):
                self.cpu1_comes(NEVER)
                start, timeouts = self.time(), self.timeouts()
                self.assertEqual(self.apply(*batch), CPU1)
                self.assertLess(self.time() - start, 1.1 * LONG_US)
                self.assertEqual(self.timeouts() - timeouts, 1)
                self.assertEqual(self.camera.number_of_patches(), 0)
                self.assertIn(b"CPU1_SUSPEND_FAIL", self.get("console", ctypes.c_char * 100))

    def test_when_the_second_core_is_back_the_next_try_works(self):
        for c in (FIRST, WORD_IN_RAM):
            with self.subTest(address=hex(c.address)):
                self.cpu1_comes(NEVER)
                self.assertEqual(self.apply(c), CPU1)
                self.cpu1_comes(0)
                self.assertEqual(self.apply(c), OK)
                self.expect_free()

    def test_a_request_that_dryos_drops_is_sent_again(self):
        self.set("dryos_drops", 3)
        self.assertEqual(self.apply(FIRST), OK)
        self.assertEqual(self.get("requests"), 4)
        self.assertEqual(self.get("stops"), 1)
        self.expect_free()

    def test_a_second_core_that_answers_once_is_there_for_the_whole_batch(self):
        """It cannot be lost in the middle: nobody asks it a second time."""
        self.set("cpu1_serves", 1)
        self.assertEqual(self.apply(FIRST, SECOND, FAR, WORD_IN_RAM), OK)
        self.assertEqual(self.timeouts(), 0)

    def test_the_second_core_sees_no_half_of_a_batch(self):
        self.assertEqual(self.apply(FIRST, SECOND), OK)
        self.camera.let_pass(100)
        self.assertEqual(self.get("half_seen"), 0)

    def test_a_removed_patch_can_go_in_again(self):
        self.assertEqual(self.apply(FIRST), OK)
        self.assertEqual(self.camera.unpatch_memory(ROM), OK)
        self.assertEqual(self.word(FIRST), FIRST.old)
        self.assertEqual(self.apply(FIRST), OK)


class TakingBack(TwoCores):
    """A batch of apply_patches() that is refused at a later patch: what it has put in goes, and nothing else."""

    REFUSED = change(ROM + 8, wrong=1)

    def test_the_patch_of_another_feature_stays(self):
        for serves, error in ((-1, ALREADY), (0, CPU1)):
            with self.subTest(error=hex(error)):
                self.set("cpu1_serves", -1)
                self.assertEqual(self.apply(FAR), OK)
                self.set("cpu1_serves", serves)
                last = Change(FAR.address, FAR.new, FAR.new + 1, 4) if error == ALREADY else WORD_IN_RAM
                self.assertEqual(self.apply(FIRST, SECOND, last), error)
                self.assertEqual(self.camera.number_of_patches(), 1)
                self.assertEqual(self.camera.unpatch_memory(FAR.address), OK)
                self.assertEqual(self.word(FAR), FAR.old)

    def test_a_bad_patch_refuses_all_before_a_core_stops(self):
        self.assertEqual(self.apply(FIRST, SECOND, FAR, self.REFUSED), OTHER_VALUE)
        self.assertEqual(self.get("requests"), 0)
        self.assertEqual(self.get("half_seen"), 0)

    def test_an_error_while_they_go_in_takes_them_back_before_the_second_core_runs(self):
        """The third page finds no free page: that shows up only when its patch goes in."""
        eight = change(ROM, size=8)
        self.camera.no_page_is_free()
        self.assertNotEqual(self.apply(eight, FAR, change(THIRD_PAGE)), OK)
        self.assertEqual(self.get("stops"), self.get("requests"))
        self.assertEqual(self.get("half_seen_back"), 0)
        self.assertEqual(self.camera.number_of_patches(), 0)
        self.assertEqual(self.word(SECOND), SECOND.old)
        self.assertEqual(self.get("blocks"), 0)
        self.expect_free()

    def test_nobody_stops_when_nothing_went_in(self):
        self.assertEqual(self.apply(self.REFUSED, FIRST), OTHER_VALUE)
        self.assertEqual(self.get("requests"), 0)

    def test_the_wrong_core_is_sent_away_at_once(self):
        self.set("core", 1)
        for together in (False, True):
            self.assertEqual(self.camera.apply((Change * 1)(FIRST), 1, together), WRONG_CORE)
        self.set("core", 0)
        self.assertEqual(self.get("requests"), 0)
        self.assertEqual(self.camera.number_of_patches(), 0)

    def test_when_the_mmu_setup_failed_a_patch_in_rom_is_refused_before_a_core_stops(self):
        """The second core would load tables that were never set up. A patch in RAM needs none."""
        self.camera.mmu_setup_has_failed()
        self.assertEqual(self.apply(FIRST, WORD_IN_RAM), NOT_INIT)
        self.assertEqual(self.get("requests"), 0)
        self.assertEqual(self.camera.number_of_patches(), 0)
        self.assertEqual(self.get("blocks"), 0)
        self.assertEqual(self.apply(WORD_IN_RAM), OK)
        self.assertEqual(self.get("tables_taken"), 0)

    def test_a_word_in_ram_that_the_second_core_changes_until_it_stops_is_refused(self):
        self.set("changes_ram", 1)
        error = self.camera.apply((Change * 2)(change(ROM, size=8), WORD_IN_RAM), 2, False)
        self.assertEqual(error, OTHER_VALUE)
        self.assertEqual(self.get("stops"), 1)
        self.assertEqual(self.word(WORD_IN_RAM), 0xBAD)
        self.assertEqual([self.word(FIRST), self.word(SECOND)], [FIRST.old, SECOND.old])
        self.assertEqual(self.get("half_seen"), 0)
        self.assertEqual(self.get("blocks"), 0)
        self.expect_free()

    def test_the_same_word_twice_is_refused_before_a_core_stops(self):
        for together in (False, True):
            self.assertEqual(self.apply(FIRST, FIRST, together=together), ALREADY)
        self.assertEqual(self.get("requests"), 0)

    def test_patches_of_one_batch_that_overlap_are_refused(self):
        both = change(ROM, size=8)
        for over_it in (SECOND, Change(ROM + 4, both.new + 1, 0x5555, 4)):
            self.assertEqual(self.apply(both, over_it), OTHER_VALUE)
        self.assertEqual(self.get("requests"), 0)
        self.assertEqual(self.get("blocks"), 0)

    def test_no_memory_is_lost(self):
        eight = change(ROM, size=8)
        self.assertEqual(self.apply(eight, FAR, self.REFUSED), OTHER_VALUE)
        self.assertEqual(self.get("blocks"), 0)
        self.cpu1_comes(NEVER)
        self.assertEqual(self.apply(eight), CPU1)
        self.assertEqual(self.get("blocks"), 0)
        self.cpu1_comes(0)
        self.assertEqual(self.apply(eight), OK)
        self.assertEqual(self.get("blocks"), 1)
        self.assertEqual(self.camera.unpatch_memory(ROM), OK)
        self.assertEqual(self.get("blocks"), 0)


class AfterATimeout(TwoCores):
    """The case of the review: a request is given up, and RPC_sem is still taken when the next patch comes."""

    def give_up(self):
        self.assertEqual(self.together(FIRST, SECOND), CPU1)
        self.assertEqual(self.get("semaphore_taken"), 1)

    def test_a_dropped_request_does_not_block_the_next_patch(self):
        self.set("dryos_drops", 1000)
        self.give_up()
        self.set("dryos_drops", 0)
        self.assertEqual(self.apply(FIRST), OK)
        self.expect_free()

    def test_a_request_still_on_its_way_does_not_block_the_next_patch(self):
        self.cpu1_comes(NEVER)
        self.give_up()
        self.cpu1_comes(LONG_US // 2)
        self.assertEqual(self.apply(FIRST), OK)
        self.assertEqual(self.get("stops"), 1)
        self.expect_free()

    def test_the_next_patch_ends_too_when_the_second_core_stays_away(self):
        self.cpu1_comes(NEVER)
        self.give_up()
        self.assertEqual(self.apply(FIRST), CPU1)
        self.assertEqual(self.apply(WORD_IN_RAM), CPU1)
        self.cpu1_comes(0)
        self.assertEqual(self.apply(FIRST, WORD_IN_RAM), OK)
        self.expect_free()

    def test_a_request_that_was_given_up_stops_nobody_later(self):
        self.cpu1_comes(NEVER)
        self.give_up()
        self.cpu1_comes(0)
        self.expect_free()
        self.assertEqual(self.get("stops"), 0)
        self.assertEqual(self.word(FIRST), FIRST.old)


class PatchesTogether(TwoCores):
    """apply_patches_together(): nobody ever runs half of them."""

    def test_all_go_in_with_one_stop(self):
        self.assertEqual(self.together(FIRST, SECOND, FAR, WORD_IN_RAM), OK)
        self.assertEqual(self.get("stops"), 1)
        self.assertEqual(self.camera.number_of_patches(), 4)
        self.expect_free()

    def test_the_second_core_never_sees_half_of_a_hook(self):
        self.assertEqual(self.together(FIRST, SECOND), OK)
        self.camera.let_pass(100)
        self.assertEqual(self.get("half_seen"), 0)

    def test_in_two_calls_it_does_see_half(self):
        """So the test above can fail."""
        self.assertEqual(self.apply(FIRST), OK)
        self.camera.let_pass(100)
        self.assertEqual(self.apply(SECOND), OK)
        self.assertGreater(self.get("half_seen"), 0)

    def test_without_the_second_core_it_gives_up_soon_and_works_later(self):
        self.cpu1_comes(NEVER)
        start = self.time()
        self.assertEqual(self.together(FIRST, SECOND), CPU1)
        self.assertLess(self.time() - start, 2 * SHORT_US)
        self.cpu1_comes(0)
        self.assertEqual(self.together(FIRST, SECOND), OK)
        self.expect_free()

    def test_one_bad_patch_anywhere_refuses_all_before_a_core_stops(self):
        self.assertEqual(self.apply(FAR), OK)
        stops = self.get("stops")
        for bad, error in ((change(ROM + 8, wrong=1), OTHER_VALUE), (change(ROM + 8, size=8), MALFORMED),
                           (change(THIRD_PAGE), MALFORMED), (Change(OTHER_PAGE, FAR.new, 1, 4), ALREADY)):
            for at in range(3):
                with self.subTest(error=hex(error), at=at):
                    group = [FIRST, SECOND]
                    group.insert(at, bad)
                    self.assertEqual(self.together(*group), error)
        self.assertEqual(self.together(*(change(ROM + 4 * i) for i in range(self.get("most_patches")))), TOO_MANY)
        self.assertEqual(self.get("stops"), stops)
        self.assertEqual(self.camera.number_of_patches(), 1)


class RoomForPatches(TwoCores):
    """CONFIG_MAX_PATCHES of the camera, and the list in Debug > Memory patches."""

    def fill(self, count):
        """So many patches of other features, each in a call of its own."""
        patches = [change(ROM + 4 * i) for i in range(count)]
        self.assertEqual([self.apply(c) for c in patches], [OK] * count)
        return patches

    def test_three_more_fit_beside_open_gate_and_24p(self):
        """These two use 64 on the R6."""
        self.fill(64)
        three = [change(OTHER_PAGE + 4 * i) for i in range(3)]
        self.assertEqual(self.together(*three), OK)
        self.assertEqual(self.camera.number_of_patches(), 67)

    def test_when_the_table_is_full_one_more_is_refused_and_all_others_stay(self):
        patches = self.fill(self.get("most_patches"))
        for together in (False, True):
            self.assertEqual(self.apply(FAR, together=together), TOO_MANY)
        self.assertEqual([self.word(c) for c in patches], [c.new for c in patches])
        self.assertEqual(self.camera.number_of_patches(), len(patches))

    def test_a_full_table_has_room_again_after_a_patch_is_removed(self):
        self.fill(self.get("most_patches"))
        self.assertEqual(self.camera.unpatch_memory(ROM), OK)
        self.assertEqual(self.apply(FAR), OK)

    def test_each_patch_has_a_row_in_the_menu(self):
        self.assertEqual(self.camera.rows_in_the_menu(), self.get("most_patches"))


class Pages(TwoCores):
    """Remapping a page, and giving it back."""

    def test_both_ways_to_remap_end_and_work_later(self):
        for remap, limit in ((self.camera.mmu_try_remap_rom_page, SHORT_US), (self.camera.mmu_remap_rom_page, LONG_US)):
            with self.subTest(limit=limit):
                self.cpu1_comes(NEVER)
                start = self.time()
                self.assertEqual(remap(ctypes.c_uint32(THIRD_PAGE)), CPU1)
                self.assertLess(self.time() - start, 2 * limit)
                self.assertEqual(self.camera.third_page_is_remapped(), 0)
                self.cpu1_comes(0)
                self.assertEqual(remap(ctypes.c_uint32(THIRD_PAGE)), OK)
                self.assertEqual(self.camera.third_page_is_remapped(), 1)
                self.assertEqual(self.camera.release_third_page(), 1)
                self.expect_free()

    def test_a_page_stays_when_the_second_core_does_not_come(self):
        self.assertEqual(self.camera.mmu_remap_rom_page(ctypes.c_uint32(THIRD_PAGE)), OK)
        self.camera.let_pass(100)
        self.cpu1_comes(NEVER)
        self.assertEqual(self.camera.release_third_page(), 0)
        self.assertEqual(self.camera.third_page_is_remapped(), 1)
        self.cpu1_comes(0)
        self.assertEqual(self.camera.release_third_page(), 1)


class AtBoot(TwoCores):
    """apply_normal_patches(): nobody could switch these on again later."""

    def test_they_go_in_when_the_second_core_comes_after_the_first_try(self):
        self.cpu1_comes(3 * LONG_US)
        self.assertEqual(self.camera.apply_at_boot(ctypes.byref(FIRST)), 0)
        self.assertEqual(self.word(FIRST), FIRST.new)
        self.assertGreater(self.timeouts(), 0)

    def test_the_boot_goes_on_without_them_when_it_never_comes(self):
        on_a_new_page = change(THIRD_PAGE, size=8)
        self.cpu1_comes(NEVER)
        start = self.time()
        self.assertLess(self.camera.apply_at_boot(ctypes.byref(on_a_new_page)), 0)
        self.assertEqual(self.camera.number_of_patches(), 0)
        self.assertEqual(self.get("slept_ms"), 200)
        self.assertLess(self.time() - start, 5.1 * LONG_US + 200_000)
        self.assertEqual(self.get("blocks"), 0)

    def test_another_error_is_not_tried_again(self):
        self.assertLess(self.camera.apply_at_boot(ctypes.byref(change(ROM, wrong=1))), 0)
        self.assertEqual(self.get("slept_ms"), 0)


class InTheLog(TwoCores):
    """The line that src/debug.c writes."""

    def line(self):
        text = ctypes.create_string_buffer(1000)
        self.camera.mmu_state_line(text, len(text))
        return text.value.decode()

    def test_the_line_says_how_often_the_second_core_did_not_come(self):
        self.assertTrue(self.line().endswith("cpu1 timeouts 0"), self.line())
        self.cpu1_comes(NEVER)
        self.together(FIRST, SECOND)
        self.apply(FIRST)
        self.assertTrue(self.line().endswith("cpu1 timeouts 2"), self.line())

    def test_a_long_line_fits_where_the_log_compares_it(self):
        """200 characters in log_changes_step(): what is cut off would never show."""
        for i in range(4):
            (ctypes.c_uint32 * 4).in_dll(self.camera, "mmu_release_stats")[i] = 999_999
        self.set("mmu_cpu1_timeouts", 999_999)
        self.assertLess(len(self.line()), 200)


if __name__ == "__main__":
    unittest.main()
