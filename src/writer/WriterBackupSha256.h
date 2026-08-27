#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

class WriterBackupSha256 final {
 public:
  WriterBackupSha256();

  void update(const void* bytes, size_t length);
  std::array<uint8_t, 32> finish();
  std::string finishHex();

 private:
  void transform(const uint8_t block[64]);

  std::array<uint32_t, 8> state_{};
  std::array<uint8_t, 64> buffer_{};
  uint64_t totalBytes_ = 0;
  size_t buffered_ = 0;
  bool finished_ = false;
  std::array<uint8_t, 32> digest_{};
};
