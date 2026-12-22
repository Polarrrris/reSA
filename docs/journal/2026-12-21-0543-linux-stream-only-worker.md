# 2026-12-21: Retire the host packet drain on the Vulkan stream worker

**Done** — The fork no longer calls `RenderQueue::Process` between batches. Remove its legacy
hook and the host reset on worker flush. The producer rejects unexpected host packets and the
world check requires zero host bytes on join. The new `rwvkStreamWorkerOpen` symbol prevents
silently calling a different ABI; keep each executable with its own Vulkan DSO. No visible change
intended. The control loop and single-threaded path still support the original queue.

**Learned** — A pre-change consumer probe saw zero host packets alongside 5,700,480 typed
commands in an isolated world run. This alone missed three edge cases. The immediate producer
calculates offsets from raw byte sizes, so the stream must not pad individual arrays. An empty
client Set is not an unbind: use an explicit zero-part record and a stable marker through flush.
The Vulkan vertex-state capability is off: create and apply only discarded arguments, and delete
freed a CPU wrapper. Keep cache invalidation but do not send the wrapper to the graphics thread.

**Checks** — Linux integrated 21/21, disabled 7/7 with unchanged executable and symbols. Stream
and worker ASan/LSan/UBSan and separate TSan passed. Worker repeated 25 times, 64 reopen cycles
per run. Three isolated stream-worker worlds and one host control passed. A separate diagnostic
binary forced vertex-state operations, odd array boundaries and empty views across flush. After
join it exercised 32 synchronous renderer reopens with vertex/index packets. This reuses the
existing device: it is not 32 device recreations or a test of full game reloads.

**Next** — Audit the host dispatch functions behind the typed shader and texture operations,
including failed builds and borrowed data lifetimes. PC plugin offsets and renderer callbacks
remain. No long-session, visual or cross-platform sign-off.
