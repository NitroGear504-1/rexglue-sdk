#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <string>
#include <string_view>

#include <rex/logging/log_category.h>
#include <rex/platform/process.h>

namespace rex::gpu::diagnostic {
enum class Stage : size_t {
  kPrimary, kPacketWait, kDraw, kSubmit, kFence,
  kResolveReadback, kMemexportFull, kMemexportFast,
  kPipelineConfigure, kPipelineCreate, kPipelineDrain,
  kShaderTranslate, kPipelineCreateProcessor, kPipelineCreateWorker,
  kAsyncSkippedDraw, kAsyncHeldFrame, kShaderTranslateProcessor, kShaderTranslateWorker, kCount
};
struct Counter {
  std::atomic<uint64_t> nanoseconds{0};
  std::atomic<uint64_t> calls{0};
};
inline std::array<Counter, static_cast<size_t>(Stage::kCount)> counters{};
inline bool Enabled() {
  static const bool enabled = [] {
    return rex::platform::GetEnvironmentValue("IRONMAN_GPU_PROFILE").value_or("") == "1";
  }();
  return enabled;
}
// Inclusive wall-clock scopes, not GPU timestamp queries or additive frame budgets.
class Scope {
 public:
  explicit Scope(Stage stage) : stage_(stage), enabled_(Enabled()) {
    if (enabled_) start_ = std::chrono::steady_clock::now();
  }
  ~Scope() {
    if (!enabled_) return;
    auto& counter = counters[static_cast<size_t>(stage_)];
    counter.nanoseconds.fetch_add(static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - start_).count()), std::memory_order_relaxed);
    counter.calls.fetch_add(1, std::memory_order_relaxed);
  }
 private:
  Stage stage_;
  bool enabled_;
  std::chrono::steady_clock::time_point start_;
};
inline void Report() {
  if (!Enabled()) return;
  static auto last = std::chrono::steady_clock::now();
  const auto now = std::chrono::steady_clock::now();
  const double seconds = std::chrono::duration<double>(now - last).count();
  if (seconds < 1.0) return;
  last = now;
  constexpr std::array names{"primary", "packet_wait", "draw", "submit", "fence",
      "resolve_readback", "memexport_full", "memexport_fast", "pipeline_configure",
      "pipeline_create", "pipeline_drain", "shader_translate", "pipeline_create_processor",
      "pipeline_create_worker", "async_skipped_draw", "async_held_frame",
      "shader_translate_processor", "shader_translate_worker"};
  for (size_t i = 0; i < counters.size(); ++i) {
    const auto calls = counters[i].calls.exchange(0, std::memory_order_relaxed);
    const double ms = counters[i].nanoseconds.exchange(0, std::memory_order_relaxed) / 1e6;
    REXGPU_INFO("IRONMAN_PROFILE stage={} calls={} wall_ms={:.3f} interval_s={:.3f}",
                names[i], calls, ms, seconds);
  }
}
}  // namespace rex::gpu::diagnostic
