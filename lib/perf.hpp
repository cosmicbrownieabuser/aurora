#pragma once
// Counters behind aurora/perf.h. A few atomic additions a frame, so they are always on.
#include <atomic>
#include <chrono>
#include <cstdint>

namespace aurora::perf {

enum class Counter { GxWait, GxBusy, FrameWait, RenderBusy, CompileBusy, Count };

extern std::atomic<uint64_t> g_counters[static_cast<int>(Counter::Count)];

inline void add(Counter counter, std::chrono::steady_clock::duration elapsed) noexcept {
  const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
  if (ns > 0) {
    g_counters[static_cast<int>(counter)].fetch_add(static_cast<uint64_t>(ns), std::memory_order_relaxed);
  }
}

// Adds the time from its construction to its destruction
class Scope {
public:
  explicit Scope(Counter counter) noexcept : m_counter(counter), m_start(std::chrono::steady_clock::now()) {}
  ~Scope() { add(m_counter, std::chrono::steady_clock::now() - m_start); }
  Scope(const Scope&) = delete;
  Scope& operator=(const Scope&) = delete;

private:
  Counter m_counter;
  std::chrono::steady_clock::time_point m_start;
};

} // namespace aurora::perf
