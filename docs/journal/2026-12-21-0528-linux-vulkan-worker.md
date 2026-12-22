# 2026-12-21: Move threaded Vulkan drain and barriers to the fork

**Done** — On `vk-full` the fork drives the typed FIFO and schedules legacy packet drains on the
host's graphics thread. Coalesce notifications. Acknowledge only barriers observed before the
batch started. Finish preserves client views; flush saves bound data and resets the stream before
acknowledgement. Stop drains and joins before the host takes its context back. No visual change
intended. Use `GTASA_LIBRW_WORKER=0` to retain the host loop. Rate tracing keeps that loop too.

**Learned** — The Linux port closes from `PortRendererClose`, not just `RenderQueue::Kill`.
The producer must publish complete records before waking either loop. A notification while the
consumer finishes an earlier batch cannot stand in for a barrier on the next batch. The platform
still owns thread creation and context binding. Fenced host packets and single-thread teardown
remain supported. This is not removal of RWMBR.

**Checks** — Linux CTest 21/21 integrated and 7/7 disabled. Worker FIFO, failure wakeup, borrowed
views and stop: 50,000 records per run, 25 repeated CTests, separate TSan and ASan/UBSan passed.
Four isolated RTX 3060 world runs joined the new worker and passed object and GPU checks. Host
worker control passed. Not a whole-game race, long-session, visual or other-platform sign-off.

**Next** — Audit actual host packets and backend callback dependencies before retiring the legacy
queue. Keep the controls until resize, repeated close/reopen and sustained gameplay are verified.
