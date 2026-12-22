# 2026-12-20: CPU reader shutdown and clump lifetime

**Done** — Close the private default object pipelines of the four RW_NULL drivers that allocate
them on startup in librw 18532c2. Their driver-close callbacks do not destroy them; Engine::close
only destroys the dummy. Do not free the shared dummy or PS2's cached defaults. Recheck ownership
when updating librw. No visible change: the fix runs at CPU reader shutdown only.

**Evidence** — Starting and stopping the CPU reader without reading a model reproduced the same
248-byte leak as a complete archive scan. To repeat against a built reader from the source root:

```sh
work=$(mktemp -d)
clang++ -std=c++11 -fsanitize=leak port/linux/tests/librw_shutdown.cpp \
    -L../build/live/librw -lgtasa_librw_ui -o "$work/shutdown"
LD_LIBRARY_PATH="$(realpath ../build/live/librw)" LSAN_OPTIONS=exitcode=23 \
    "$work/shutdown" ../game/models/txd/LOADSCS.txd
```

The same test executable with the saved DSO exited 23 (four allocations, 248 bytes); with the new
DSO it exited 0. An isolated ASan/LSan reader probe exercised success, rejection, truncation and
reentrant rejection for 14,259 models. All 467,008 tracked reader allocations during those loads
were released. Frame::numAllocated is not an ownership oracle: destroyHierarchy frees the frame
without decrementing this counter in this upstream revision. Added a nested lifetime check to
librw_scene.py. UI/world archive, GL3, live/off CTest (7/7 each), RTX 3060 hierarchy and controls
passed. No recurrence of the earlier exit 139 in the control run; no causal link established.

**Decision** — The active large-file transition in streaming.cpp is for TXDs only. The tree defines
StartLoadClumpFile but has no caller. FinishLoadingLargeFile's model branch accounts for vehicles.
Do not enable that scheduling path as a side effect of fixing reader ownership. No split DFF
support was added. GPU resources and long sessions were not covered by the CPU allocation test.
