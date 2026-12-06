// Private, clock-injected gesture state; no public input ABI or timer thread.
#pragma once

#include <chrono>

namespace rex::hid::detail {

class HoverClickGesture {
 public:
  using Clock = std::chrono::steady_clock;

  void Reset(bool held = false) {
    held_ = held;
    first_ = false;
    partial_ = false;
  }

  void Edge(bool down, bool repeat, Clock::time_point now,
            std::chrono::milliseconds interval) {
    if (repeat || down == held_) return;
    held_ = down;
    if (!down) {
      partial_ = false;
      return;
    }
    // First-down to second-down, inclusive. Consume a successful pair so a
    // third rapid click starts a fresh full-pressure press, never a toggle.
    partial_ = first_ && now >= first_down_ && now - first_down_ <= interval;
    first_ = !partial_;
    if (first_) first_down_ = now;
  }

  bool Partial() const { return held_ && partial_; }

 private:
  Clock::time_point first_down_{};
  bool held_ = false;
  bool first_ = false;
  bool partial_ = false;
};

}  // namespace rex::hid::detail
