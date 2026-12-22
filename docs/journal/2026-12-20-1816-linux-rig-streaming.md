# 2026-12-20: PC rig and vehicle geometry streaming

**Done** — GTASA_LIBRW_RIG=1 together with GTASA_LIBRW_SCENE=1 admits validated HAnim and
unsplit Skin records to the CPU librw reader. Keep the static reader ABI as the default. PC plugin
callbacks copy decoded IDs, node lists, weight lanes, bone references and inverse bind matrices
into PC-owned storage. The original collision callback still handles both headered and raw payloads.
This changes decoding, not the intended image or runtime animation and rendering policy.

**Checks** — Both archives (14,865 clumps) matched, including 392 HAnim, 342 skins, 338,324
weighted vertices and 214 collision cursors. These are archive checks, not a count of runtime draws.
Invalid records, palette fallback, reentry, the static path, UI/world textures, LeakSanitizer DSO
shutdown and live/off CTest 7/7 passed. The isolated CPU ASan/LSan probe balanced 623,368 tracked
allocations. The RTX 3060 sandbox logged a 32-bone import and a 46-frame vehicle through shutdown.
The off executable hash was unchanged. No real display or full-session validation.
