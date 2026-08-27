#include "GitHubBase64.h"

namespace GitHubBase64 {
size_t encodedLength(const size_t bytes) { return ((bytes + 2) / 3) * 4; }

bool appendEncoded(std::string& destination, const uint8_t* bytes, const size_t length) {
  static constexpr char TABLE[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  if (!bytes && length != 0) return false;
  size_t index = 0;
  while (index + 3 <= length) {
    const uint32_t value =
        (static_cast<uint32_t>(bytes[index]) << 16) | (static_cast<uint32_t>(bytes[index + 1]) << 8) | bytes[index + 2];
    destination.push_back(TABLE[(value >> 18) & 63]);
    destination.push_back(TABLE[(value >> 12) & 63]);
    destination.push_back(TABLE[(value >> 6) & 63]);
    destination.push_back(TABLE[value & 63]);
    index += 3;
  }
  if (index < length) {
    const uint32_t value = static_cast<uint32_t>(bytes[index]) << 16 |
                           (index + 1 < length ? static_cast<uint32_t>(bytes[index + 1]) << 8 : 0);
    destination.push_back(TABLE[(value >> 18) & 63]);
    destination.push_back(TABLE[(value >> 12) & 63]);
    destination.push_back(index + 1 < length ? TABLE[(value >> 6) & 63] : '=');
    destination.push_back('=');
  }
  return true;
}

std::string encode(const uint8_t* bytes, const size_t length) {
  std::string result;
  result.reserve(encodedLength(length));
  if (!appendEncoded(result, bytes, length)) return {};
  return result;
}
}  // namespace GitHubBase64
