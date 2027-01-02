# The tests of the module Cine on a PC

They run the sources of the module as they are, with a small camera behind them: its words in memory, the waveform unit, the live view and the parts of Magic Lantern that the module calls. No camera is needed.

    make -C modules/cine/tests                              all tests
    make -C modules/cine/tests TESTS="test_cine_scale"      one of them

They need GoogleTest and GoogleMock: `apt install libgtest-dev libgmock-dev`, or `GTEST=folder` with the sources of GoogleTest.

| Test | What it looks at |
| --- | --- |
| `test_cine.cc` | the row in the menu, its settings, the task |
| `diagrams/test_cine_waveform_task.cc` | from the switch to the waveform and back, all sources of the waveform together: RAW video and other features, settings in the way, refusals, messages, log |
| `diagrams/test_cine_waveform.cc` | may the diagram be over the picture, and the texts that say why not |
| `diagrams/test_cine_waveform_open_driver.cc` | may the unit open with this live view |
| `diagrams/test_cine_waveform_driver.cc` | the calls for the unit, and their order, with each fault |
| `diagrams/test_cine_waveform_layer_driver.cc` | the layer of the display |
| `diagrams/test_cine_waveform_plan.cc` | size, place and colors |
| `diagrams/test_cine_scale.cc` | lines and numbers in Magic Lantern's layer: places, drawing, erasing, others who draw there |
| `diagrams/test_cine_waveform_program.cc` | is Canon's program the known one |
| `test_cine_hooks_driver.cc` | the changes in Canon's program, in and out |
| `test_cine_canon_api.cc` | each of Canon's functions gets its values |
| `test_cine_log.cc`, `test_cine_crc.cc`, `test_cine_pointer.cc` | the small helpers |

A test has one behavior, and its name says which. Each case runs in a process of its own, like a camera that was just switched on. The line `FROM:` at the top of a test names the sources that belong to it. What the real camera could stop from fails a test, whatever it looks at: a call for the closed unit or on the wrong core, a map that is still written, a change in Canon's program while the live view runs.

What they cannot show: whether the camera answers like the small one. That needs a camera.
