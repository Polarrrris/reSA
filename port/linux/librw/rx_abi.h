#pragma once
#include <rwcore.h>

/* Single-threaded game-ABI reader pipelines, not native rw:: pipelines.
 * All calls require the reader owner's external serialization. Definitions
 * and their names must outlive every pipeline and remain immutable while in
 * use, except InputPipesCnt, which is owned by this API. No callback may retain
 * node/private-data pointers after termination. Callback mutation/reentry is
 * rejected; read-only find calls are allowed. No packet, dispatch or heap API
 * is supported. Only one terminal, zero-cluster node is admitted per pipe. */
#define RX_ABI __attribute__((visibility("default")))
