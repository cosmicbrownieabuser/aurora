#include "perf.hpp"

#include <aurora/perf.h>

namespace aurora::perf {
std::atomic<uint64_t> g_counters[static_cast<int>(Counter::Count)]{};
} // namespace aurora::perf

void aurora_perf_take(AuroraPerfCounters* out) {
  using aurora::perf::Counter;
  using aurora::perf::g_counters;
  const auto take = [](Counter counter) {
    return g_counters[static_cast<int>(counter)].exchange(0, std::memory_order_relaxed);
  };
  const AuroraPerfCounters counters{
      .gxWaitNs = take(Counter::GxWait),
      .gxBusyNs = take(Counter::GxBusy),
      .frameWaitNs = take(Counter::FrameWait),
      .renderBusyNs = take(Counter::RenderBusy),
      .compileBusyNs = take(Counter::CompileBusy),
  };
  if (out != nullptr) {
    *out = counters;
  }
}
