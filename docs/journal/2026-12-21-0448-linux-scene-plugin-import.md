# 2026-12-21: Consume librw frame names and atomic pipeline IDs on Linux

**Done** — The CPU NodeName and PipelineID plugins now supply decoded payloads to the PC stream
callbacks during scene import. Match stream, cursor, length, storage capacity and atomic index;
require every projected record to be consumed. Other streams keep the native reader. No visible
change intended.

**Learned** — The previous projection checked CPU storage but discarded both values at upload.
Represent absent plugins separately from empty names and zero IDs. A new reader symbol guards the
extended callback layout without changing the stride of frame or atomic records. The PC registry
still owns the live objects, offsets, clone callbacks and subsequent edits.

**Checks** — Linux x86-64 CTest 17/17 integrated, 7/7 disabled; disabled executable and symbols
byte-identical. The host fixture covered nested success, failure, incomplete consumption and
recovery under ASan/LSan/UBSan. Both archives matched 14,865 models, 35,095 names and 310 IDs;
the static reader retained its fallback. Four isolated RTX 3060 world runs exercised both imports
and balanced buffer/image counts. Not a gameplay, visual or cross-platform sign-off.

**Next** — Compare runtime frame-name and pipeline-ID edits across PC hierarchy and atomic clones
before transferring object ownership. Include the longest legal name and the visibility plugins.
