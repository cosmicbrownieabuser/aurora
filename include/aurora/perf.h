#pragma once
// Where a frame's time goes, for performance work on slow devices (Suitcase's Switch build logs it).
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Nanoseconds summed since the last aurora_perf_take, which resets them.
typedef struct {
  // A thread (in practice the game's) waiting in a GX drain for the FIFO thread to catch up
  uint64_t gxWaitNs;
  // The FIFO thread processing GX commands
  uint64_t gxBusyNs;
  // Waiting for a free frame slot or staging buffer: the render thread or the GPU is behind
  uint64_t frameWaitNs;
  // The render thread running its queued work (encoding, submitting, presenting)
  uint64_t renderBusyNs;
  // The pipeline thread making pipelines (compiling them, or loading them from Dawn's cache)
  uint64_t compileBusyNs;
} AuroraPerfCounters;

void aurora_perf_take(AuroraPerfCounters* out);

// The pipeline thread's native handle (Horizon's, on Switch), for a sampling profiler; 0 until it runs, and
// elsewhere.
uint32_t aurora_perf_pipeline_thread(void);

#ifdef __cplusplus
}
#endif
