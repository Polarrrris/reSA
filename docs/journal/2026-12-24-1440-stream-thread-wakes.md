# 2026-12-24: the stream thread wakes when it's asked for something

The user's request: the opening hitches, when its cutscene loads and when it's skipped.

**Learned.** PC's stream thread sleeps 100 ms after every pass (AEStreamThread.cpp). A track asked for or stopped waited
until the thread looked, a stop for two passes, and the game's thread spins for both: in LOAD_CUTSCENE
(PreloadCutsceneTrack) and when a cutscene is skipped or ends (StopCutsceneTrack).

**Done.** The sleep is a wait on a semaphore that PlayTrack, StopTrack and Stop release. While a stream is stopping the
next pass follows after 5 ms, so its fade's end is seen soon. With nothing asked for, the thread's period is PC's. The
loops that wait for the thread sleep 1 ms a turn instead of spinning.

**Checked** on x86-64, headless, the opening:

| | before | after |
|---|---|---|
| the frame that loads the cutscene | 64 ms | 32 ms |
| the frame that skips it | 113 ms | 23 ms |

The opening's sound was recorded with both and compared: the same but for small differences in timing. The user played
it on the R36S and found nothing wrong.

**Not checked:** the missions' cutscenes (they load through the same code), Windows and macOS.
