#ifndef AURORA_GFX_H
#define AURORA_GFX_H

#ifdef __cplusplus
#include <cstdint>

extern "C" {
#else
#include "stdint.h"
#endif

#if !defined(NDEBUG) && !defined(AURORA_GFX_DEBUG_GROUPS)
#define AURORA_GFX_DEBUG_GROUPS
#endif

void push_debug_group(const char* label);
void pop_debug_group();

typedef struct {
  uint32_t queuedPipelines;
  uint32_t createdPipelines;
  uint32_t drawCallCount;
  uint32_t mergedDrawCallCount;
  uint32_t lastVertSize;
  uint32_t lastUniformSize;
  uint32_t lastIndexSize;
  uint32_t lastStorageSize;
  uint32_t lastTextureUploadSize;
} AuroraStats;

const AuroraStats* aurora_get_stats();
float aurora_get_fps();

// Draws skipped so far because their pipeline was not made yet: what pops in. Counted since startup; compare two
// readings.
uint32_t aurora_skipped_draws();
// Pipelines that draws are waiting for right now (not those only being prepared in the background).
uint32_t aurora_pipelines_needed();
// While true, the pipeline thread may use every core's spare time (Switch; elsewhere it changes nothing): for
// when the game is waiting for pipelines anyway.
void aurora_set_pipeline_boost(bool boost);

void aurora_enable_vsync(bool enabled);

#ifdef __cplusplus
}
#endif

#endif
