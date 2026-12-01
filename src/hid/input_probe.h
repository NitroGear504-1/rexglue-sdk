#pragma once

#include <chrono>
#include <mutex>

#include <rex/platform/process.h>
#include <rex/types.h>

namespace rex::hid::detail {

struct MouseProbeSample {
  bool valid = false;
  u32 devices = 0;
  i32 keyboard_rx = 0;
  i32 keyboard_ry = 0;
  i32 controller_rx = 0;
  i32 controller_ry = 0;
  i16 merged_rx = 0;
  i16 merged_ry = 0;
  u8 physical_lt = 0, physical_rt = 0, synthetic_lt = 0, synthetic_rt = 0;
  u8 merged_lt = 0, merged_rt = 0;
  bool physical_valid = false;
};

inline bool TriggerProbeEnabled() {
  static const bool enabled = rex::platform::GetEnvironmentValue("IRONMAN_TRIGGER_PROBE_FILE").has_value();
  return enabled;
}

inline bool MouseProbeEnabled() {
  static const bool enabled =
      rex::platform::GetEnvironmentValue("IRONMAN_KEYBOARD_MOUSE_PROBE").value_or("0") == "1";
  return enabled;
}

template <u32 Channel = 0>
class MouseProbeLog {
 public:
  bool ShouldLog() {
    if (!MouseProbeEnabled()) {
      return false;
    }
    std::lock_guard lock(Mutex());
    const auto now = std::chrono::steady_clock::now();
    if (now - Last() < std::chrono::milliseconds(100)) {
      return false;
    }
    Last() = now;
    return ++Lines() <= 500;
  }

 private:
  static std::mutex& Mutex() {
    static std::mutex mutex;
    return mutex;
  }
  static std::chrono::steady_clock::time_point& Last() {
    static std::chrono::steady_clock::time_point last{};
    return last;
  }
  static u32& Lines() {
    static u32 lines = 0;
    return lines;
  }
};

}
