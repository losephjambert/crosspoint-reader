#pragma once

#include <atomic>

class WriterInputActivity final {
 public:
  void signal() { pending.store(true); }
  bool consume() { return pending.exchange(false); }

 private:
  std::atomic<bool> pending{false};
};
