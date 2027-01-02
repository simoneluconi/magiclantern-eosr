# How to help

Thank you for wanting to help with this version of **Magic Lantern**. There is something to do for everybody, also if you don't write code, or if your camera isn't supported yet.

## Without writing code

- **Try the [latest version](https://github.com/simoneluconi/magiclantern-eosr/releases/latest)** on your camera and [tell us](https://github.com/simoneluconi/magiclantern-eosr/issues) what works and what doesn't.
- **Found a problem?** Add your camera, its firmware, your ML version, what you did, step by step, and the files in `ML/LOGS` on the card.
- **Something unclear in the [guides](../docs/r6/README.md)?** Tell us where you got lost. That helps the next person.

## With code

1. **Talk first.** For anything more than a small fix, open an [issue](https://github.com/simoneluconi/magiclantern-eosr/issues) and say what you'd like to do. It may be in progress already.
2. **Start from `main`**, in your own fork.
3. **One thing for each pull request.** Small ones are read and tested quickly. Big ones will be sent back to be split.
4. **Try it on your camera.** If you couldn't, say so: that's fine, as long as we know.
5. **In the pull request, write** what changes for the user, on which camera and firmware you tested it, and what you didn't test.

Every change is read and tried on a camera before it goes in, so give it some time.

> [!TIP]
> **Good first steps:** a correction in the guides, a menu text that isn't clear, a small bug from the [issues](https://github.com/simoneluconi/magiclantern-eosr/issues).
> Leave open gate, RAW, memory and the camera's start for later: a mistake there can freeze the camera.

### Build it

On Linux, Mac, or Windows with WSL. You need `make`, Python 3 and the Arm compiler (`arm-none-eabi-gcc`).

Each camera with its firmware has a folder in [`platform`](../platform). For example, the EOS R6 with firmware 1.9.0:

```
cd platform/R6.190
make -j8
```

The result is `build/magiclantern.zip` in that folder. Copy it to the card [as in an update by hand](../docs/r6/USAGE.md#updating-ml). If you changed a module, run `make clean` in `modules` first.

How it all works: [developer guide](../developer_guide/04_00_building_ML.md) and [R6 notes](../docs/r6/README.md#research-and-developer-notes).

## Using AI

It's welcome: this version was written with the help of AI too. Three things matter:

- **Say it** in the pull request.
- **Read the code before you send it.** You should be able to answer questions about it.
- **Don't trust "it should work".** AI can invent addresses and results. Write only what you really tried.

## Please don't

- **Don't send Canon's code or files:** firmware, memory dumps, keys, pieces of decompiled code.
- **Don't write to the camera's permanent memory.** Everything ML changes must be gone after a restart. If you think you need it, ask first.
- **Don't copy code without saying where it's from.** Its licence must fit with the [GPL v2](../COPYING), the licence of this project.

## Another camera, or another firmware

It's welcome. Today the releases are for the EOS R6 with firmware 1.9.0, and there is room for more.

- **Open an issue first**, with the camera and the firmware: somebody may be on it already.
- **You need that camera**, to try every step on it.
- **Keep what belongs to one camera in its own place:** its folder in `platform`, or its own file in a module. The rest of the code stays the same for all.
- **Don't break the others:** the cameras that are there already must still build and work as before.
- **The install tool** can learn a new camera too: [how to add it](../tools/installer/README.md#another-camera-or-another-firmware).

Older cameras live in the [official Magic Lantern project](https://github.com/reticulatedpines/magiclantern_simplified).
